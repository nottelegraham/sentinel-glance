// Finds one number in a Neptune Apex status document or an Aquarino KH data.json reply.
// Pure code on top of ArduinoJson, so it is tested on a PC. Point names follow the Sentinel Alarm and
// Sentinel KH projects, so the same names work in all three.
//
//   Apex      input:<did>                  probe value, e.g. input:base_Temp
//             output:<did>                 outlet state, 1 = on (AON, ON), 0 = off (AOF, OFF)
//             output:<did>:watt | :amp     outlet power, where the module reports it
//             dose:<did>:remaining | :capacity    DOS / DQD container, mL
//             module:<abaddr>:waste | :reagent_a | :reagent_b | :reagent_c    Trident, mL
//   Aquarino  <object>:<dotted.path>       e.g. home:VAL.Alkalinity.VL, ph:VL, target:VL, auto:PRG.pct
#pragma once
#include <ArduinoJson.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <strings.h>

namespace pointlookup {

// A finite number, either a JSON number or text that holds only a number.
inline bool number(JsonVariantConst v, double& out) {
  if (v.isNull() || v.is<bool>()) return false;
  if (v.is<const char*>()) {
    const char* s = v.as<const char*>();
    if (!s) return false;
    char* end = nullptr;
    double d = strtod(s, &end);
    if (end == s) return false;
    while (*end == ' ') end++;
    if (*end || !std::isfinite(d)) return false;
    out = d; return true;
  }
  if (v.is<double>()) { double d = v.as<double>(); if (!std::isfinite(d)) return false; out = d; return true; }
  return false;
}

// ---------------------------------------------------------------- Apex
namespace apex {

inline bool knownSub(const char* s) {
  static const char* k[] = {"watt", "amp", "remaining", "capacity", "waste", "reagent_a", "reagent_b", "reagent_c"};
  for (const char* x : k) if (!strcmp(s, x)) return true;
  return false;
}

// "output:3_1:watt" -> kind "output", did "3_1", sub "watt". Sub is empty when there is none.
inline bool split(const char* id, char* kind, size_t kn, char* did, size_t dn, char* sub, size_t sn) {
  if (!id) return false;
  const char* c = strchr(id, ':');
  if (!c || c == id || (size_t)(c - id) >= kn) return false;
  memcpy(kind, id, c - id); kind[c - id] = 0;
  const char* rest = c + 1;
  const char* last = strrchr(rest, ':');
  sub[0] = 0;
  size_t didLen = strlen(rest);
  if (last && knownSub(last + 1)) {
    if (strlen(last + 1) >= sn) return false;
    strcpy(sub, last + 1);
    didLen = (size_t)(last - rest);
  }
  if (!didLen || didLen >= dn) return false;
  memcpy(did, rest, didLen); did[didLen] = 0;
  return true;
}

inline bool same(JsonVariantConst v, const char* want) {
  const char* s = v.as<const char*>();
  return s && !strcmp(s, want);
}

inline bool lookup(JsonObjectConst root, const char* id, double& out) {
  JsonObjectConst b = root["istat"].is<JsonObjectConst>() ? root["istat"].as<JsonObjectConst>() : root;
  char kind[12], did[32], sub[12];
  if (!split(id, kind, sizeof kind, did, sizeof did, sub, sizeof sub)) return false;

  if (!strcmp(kind, "input") && !sub[0]) {
    for (JsonObjectConst o : b["inputs"].as<JsonArrayConst>()) if (same(o["did"], did)) return number(o["value"], out);
    return false;
  }
  if (!strcmp(kind, "output")) {
    for (JsonObjectConst o : b["outputs"].as<JsonArrayConst>()) {
      if (!same(o["did"], did)) continue;
      if (!strcmp(sub, "watt")) return number(o["watt"], out);
      if (!strcmp(sub, "amp")) return number(o["amp"], out);
      if (sub[0]) return false;
      const char* st = o["status"][0].as<const char*>();
      if (!st) return false;
      if (!strcmp(st, "AON") || !strcmp(st, "ON")) { out = 1; return true; }
      if (!strcmp(st, "AOF") || !strcmp(st, "OFF")) { out = 0; return true; }
      return false;   // TBL and profiles: the state is not simply on or off
    }
    return false;
  }
  if (!strcmp(kind, "dose")) {
    int idx = !strcmp(sub, "remaining") ? 4 : (!strcmp(sub, "capacity") ? 3 : -1);
    if (idx < 0) return false;
    for (JsonObjectConst o : b["outputs"].as<JsonArrayConst>()) {
      if (!same(o["did"], did)) continue;
      const char* t = o["type"] | "";
      if (strcasecmp(t, "dos") && strcasecmp(t, "dqd")) return false;
      if (!number(o["status"][idx], out)) return false;
      return out >= 0;
    }
    return false;
  }
  if (!strcmp(kind, "module")) {
    int n = !strcmp(sub, "waste") ? 0 : !strcmp(sub, "reagent_c") ? 1 : !strcmp(sub, "reagent_b") ? 2 : !strcmp(sub, "reagent_a") ? 3 : -1;
    if (n < 0) return false;
    for (JsonObjectConst m : b["modules"].as<JsonArrayConst>()) {
      if (m["abaddr"].isNull()) continue;
      char addr[12]; snprintf(addr, sizeof addr, "%ld", m["abaddr"].as<long>());
      if (strcmp(addr, did)) continue;
      const char* hw = m["hwtype"] | "";
      if (strcmp(hw, "TRI") && strcmp(hw, "TNP")) return false;
      JsonArrayConst lv = m["extra"]["levels"];
      if (lv.size() != 4 && lv.size() != 5) return false;
      size_t pos = n == 0 ? 0 : (size_t)n + (lv.size() == 5 ? 1 : 0);
      if (!number(lv[pos], out)) return false;
      return out >= 0;
    }
    return false;
  }
  return false;
}

// ArduinoJson copies a String (Arduino) or std::string into the document; a bare const char* it would only point at.
#ifdef ARDUINO
typedef String Owned;
#else
typedef std::string Owned;
#endif

// Every point a person can pick, for the editor's browse list: id, name, type and a short current value.
inline void list(JsonObjectConst root, JsonArray out) {
  JsonObjectConst b = root["istat"].is<JsonObjectConst>() ? root["istat"].as<JsonObjectConst>() : root;
  auto add = [&](const char* id, const char* name, const char* type, double v, bool hasV) {
    if (out.size() >= 160) return;
    JsonObject o = out.add<JsonObject>();
    // ids are built in a stack buffer and names live in the transient status document, so copy all three
    o["id"] = Owned(id);
    o["name"] = Owned(name ? name : "");
    o["type"] = Owned(type ? type : "");
    if (hasV) o["value"] = v; else o["value"] = nullptr;
  };
  char id[48];
  for (JsonObjectConst o : b["inputs"].as<JsonArrayConst>()) {
    const char* did = o["did"] | "";
    if (!*did || strlen(did) > 30) continue;
    snprintf(id, sizeof id, "input:%s", did);
    double v = 0; bool h = number(o["value"], v);
    add(id, o["name"] | "", o["type"] | "", v, h);
  }
  for (JsonObjectConst o : b["outputs"].as<JsonArrayConst>()) {
    const char* did = o["did"] | "";
    if (!*did || strlen(did) > 30) continue;
    const char* type = o["type"] | "";
    snprintf(id, sizeof id, "output:%s", did);
    double v = 0; bool h = lookup(root, id, v);
    add(id, o["name"] | "", type, v, h);
    if (!strcasecmp(type, "dos") || !strcasecmp(type, "dqd")) {
      snprintf(id, sizeof id, "dose:%s:remaining", did);
      v = 0; h = lookup(root, id, v);
      add(id, o["name"] | "", "dose mL left", v, h);
    }
    if (!o["watt"].isNull()) { snprintf(id, sizeof id, "output:%s:watt", did); v = 0; h = lookup(root, id, v); add(id, o["name"] | "", "watts", v, h); }
  }
  static const char* subs[] = {"waste", "reagent_a", "reagent_b", "reagent_c"};
  for (JsonObjectConst m : b["modules"].as<JsonArrayConst>()) {
    if (m["abaddr"].isNull()) continue;
    const char* hw = m["hwtype"] | "";
    if (strcmp(hw, "TRI") && strcmp(hw, "TNP")) continue;
    for (const char* sub : subs) {
      snprintf(id, sizeof id, "module:%ld:%s", m["abaddr"].as<long>(), sub);
      double v = 0; bool h = lookup(root, id, v);
      if (h) add(id, m["name"] | "Trident", sub, v, true);
    }
  }
}

}  // namespace apex

// ---------------------------------------------------------------- Aquarino KH
namespace aquarino {

// Only these objects are ever requested. No Graph, Log or any command.
inline bool allowedObject(const char* o) {
  static const char* k[] = {"header", "home", "auto", "status", "ph", "reference", "target", "Out"};
  for (const char* x : k) if (!strcmp(o, x)) return true;
  return false;
}

// "home:VAL.Alkalinity.VL" -> obj "home", key "VAL.Alkalinity.VL". False for anything not allowed.
inline bool split(const char* path, char* obj, size_t on, const char** key) {
  if (!path) return false;
  const char* c = strchr(path, ':');
  if (!c || c == path || (size_t)(c - path) >= on || !c[1]) return false;
  memcpy(obj, path, c - path); obj[c - path] = 0;
  if (!allowedObject(obj)) return false;
  *key = c + 1;
  return true;
}

// Walks "A.B.C" through objects (and array positions written as numbers). Names may contain spaces.
inline bool lookup(JsonVariantConst root, const char* key, double& out) {
  JsonVariantConst cur = root;
  const char* p = key;
  while (true) {
    const char* dot = strchr(p, '.');
    size_t n = dot ? (size_t)(dot - p) : strlen(p);
    if (!n || n > 40) return false;
    char seg[48]; memcpy(seg, p, n); seg[n] = 0;
    if (cur.is<JsonArrayConst>()) {
      char* end = nullptr; long i = strtol(seg, &end, 10);
      if (*end || i < 0) return false;
      cur = cur.as<JsonArrayConst>()[(size_t)i];
    } else if (cur.is<JsonObjectConst>()) {
      cur = cur.as<JsonObjectConst>()[(const char*)seg];
    } else return false;
    if (!dot) break;
    p = dot + 1;
  }
  return number(cur, out);
}

}  // namespace aquarino
}  // namespace pointlookup
