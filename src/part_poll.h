// Sentinel Glance: Neptune Apex and Aquarino KH readers. Included once by main.cpp, after part_layout.h.
// Both are read-only HTTP GETs on the local network. The only POST is the Apex's own sign-in, which the
// newer Apex firmware requires; the login and password stay on this device and go only to that Apex.
// Protocols follow the sentinel-alarm (Apex) and sentinel-kh-aquarino (Aquarino) projects.
#pragma once
#include "point_lookup.h"

// ---------- Neptune Apex ----------
enum ApexMode : uint8_t { AX_UNKNOWN = 0, AX_OPEN, AX_BASIC, AX_REST };
struct ApexRun {
  ApexMode mode = AX_UNKNOWN;
  String sid;                 // REST session cookie, "connect.sid=..."
  uint32_t nextAt = 0;
};
ApexRun apexRun[MAX_DEVICES];
constexpr uint32_t APEX_CYCLE_MS = 30000, AQUARINO_CYCLE_MS = 60000;

// Keeps only the fields the lookup reads, so a big Apex fits in the ESP32's memory.
static void apexFilter(JsonDocument& f) {
  for (int w = 0; w < 2; w++) {
    JsonObject b = w ? f["istat"].to<JsonObject>() : f.to<JsonObject>();
    JsonObject in = b["inputs"][0].to<JsonObject>();
    for (const char* k : {"did", "id", "name", "type", "value"}) in[k] = true;
    JsonObject out = b["outputs"][0].to<JsonObject>();
    for (const char* k : {"did", "id", "name", "type", "status", "watt", "amp"}) out[k] = true;
    JsonObject mod = b["modules"][0].to<JsonObject>();
    for (const char* k : {"abaddr", "hwtype", "name", "present"}) mod[k] = true;
    mod["extra"]["levels"] = true;
  }
}

// One request. Returns the HTTP status (negative = no connection); fills `out` when it was 200 and parsed.
static int apexRequest(const char* host, const char* path, ApexMode mode, const char* user, const char* pass,
                       const String& sid, JsonDocument& out, bool& parsed, bool& tooBig) {
  parsed = false; tooBig = false;
  HTTPClient http;
  http.useHTTP10(true);
  http.setConnectTimeout(4000);
  http.setTimeout(9000);
  if (!http.begin(String("http://") + host + path)) return -1;
  if (mode == AX_BASIC && user[0]) http.setAuthorization(user, pass);
  if (mode == AX_REST && sid.length()) http.addHeader("Cookie", sid);
  int code = http.GET();
  if (code == 200) {
    JsonDocument filter; apexFilter(filter);
    DeserializationError e = deserializeJson(out, http.getStream(), DeserializationOption::Filter(filter));
    parsed = !e;
    tooBig = e == DeserializationError::NoMemory;
  }
  http.end();
  return code;
}

// REST sign-in. Returns the HTTP status; on 200 `sid` holds the session cookie.
static int apexLogin(const char* host, const char* user, const char* pass, String& sid) {
  HTTPClient http;
  http.setConnectTimeout(4000);
  http.setTimeout(6000);
  const char* keys[] = {"Set-Cookie"};
  http.collectHeaders(keys, 1);
  if (!http.begin(String("http://") + host + "/rest/login")) return -1;
  http.addHeader("Content-Type", "application/json");
  JsonDocument b; b["login"] = user; b["password"] = pass; b["remember_me"] = false;
  String body; serializeJson(b, body);
  int code = http.POST(body);
  body = "";
  if (code == 200) {
    String c = http.header("Set-Cookie");
    int semi = c.indexOf(';');
    if (semi > 0) c = c.substring(0, semi);
    sid = c;
    if (!sid.length()) code = -2;
  }
  http.end();
  return code;
}

// Fetches the Apex's status into `out`, sorting out which firmware flavour it is. Sets `why` on failure.
static bool apexFetch(ApexRun& r, const char* host, const char* user, const char* pass, JsonDocument& out, char* why, size_t wn) {
  bool parsed, big;
  auto fail = [&](const char* m) { strlcpy(why, m, wn); return false; };
  for (int round = 0; round < 3; round++) {
    switch (r.mode) {
      case AX_UNKNOWN: {
        int c = apexRequest(host, "/cgi-bin/status.json", AX_OPEN, user, pass, r.sid, out, parsed, big);
        if (c == 200 && parsed) { r.mode = AX_OPEN; return true; }
        if (c == 200) return fail(big ? "Apex too big for memory" : "unexpected reply");
        if (!user[0]) return fail(c == 401 || c == 403 ? "login needed" : c < 0 ? "no answer" : "status HTTP error");
        int lc = apexLogin(host, user, pass, r.sid);
        if (lc == 200) { r.mode = AX_REST; break; }
        if (lc == 401 || lc == 403) return fail("login refused");
        if (lc == 404) { r.mode = AX_BASIC; break; }     // older firmware: HTTP Basic on status.json
        return fail(lc < 0 ? "no answer" : "login failed");
      }
      case AX_OPEN:
      case AX_BASIC: {
        int c = apexRequest(host, "/cgi-bin/status.json", r.mode, user, pass, r.sid, out, parsed, big);
        if (c == 200 && parsed) return true;
        if (c == 200) return fail(big ? "Apex too big for memory" : "unexpected reply");
        if (c == 401 || c == 403) { r.mode = AX_UNKNOWN; return fail(user[0] ? "login refused" : "login needed"); }
        if (c < 0) return fail("no answer");
        r.mode = AX_UNKNOWN; return fail("status HTTP error");
      }
      case AX_REST: {
        if (!r.sid.length()) {
          int lc = apexLogin(host, user, pass, r.sid);
          if (lc != 200) { r.mode = AX_UNKNOWN; return fail(lc == 401 || lc == 403 ? "login refused" : lc < 0 ? "no answer" : "login failed"); }
        }
        int c = apexRequest(host, "/rest/status", AX_REST, user, pass, r.sid, out, parsed, big);
        if (c == 200 && parsed) return true;
        if (c == 200) return fail(big ? "Apex too big for memory" : "unexpected reply");
        if (c == 401 || c == 403) { r.sid = ""; continue; }       // session expired: sign in again
        if (c == 404) { r.mode = AX_BASIC; continue; }
        if (c < 0) return fail("no answer");
        return fail("status HTTP error");
      }
    }
  }
  return fail("no answer");
}

// Reads every layout source of kind apex on controller i. The network work happens outside the lock.
static void apexDevice(int i) {
  ApexRun& r = apexRun[i];
  char host[40], user[24], pass[32]; bool want;
  { Lock l; strlcpy(host, cfg.dev[i].host, 40); strlcpy(user, cfg.dev[i].user, 24); strlcpy(pass, cfg.dev[i].pass, 32);
    want = devUsed(cfg.dev[i]) && cfg.dev[i].type == DEV_APEX; }
  if (!want) { if (r.nextAt || r.mode != AX_UNKNOWN) r = ApexRun(); return; }
  uint32_t now = millis();
  if (r.nextAt && (int32_t)(now - r.nextAt) < 0) return;
  r.nextAt = now + APEX_CYCLE_MS; if (!r.nextAt) r.nextAt = 1;

  int idx[layout::MAX_SOURCES]; char path[layout::MAX_SOURCES][40]; int n = 0;
  {
    Lock l;
    if (layoutActive)
      for (int k = 0; k < lay.nSources; k++)
        if (lay.src[k].kind == layout::K_APEX && devIndexFromId(lay.src[k].device) == i) { idx[n] = k; strlcpy(path[n], lay.src[k].path, 40); n++; }
  }
  if (!n) { Lock l; strlcpy(dev[i].status, "no values chosen", 40); return; }

  JsonDocument* doc = new JsonDocument();
  char why[32] = "";
  bool ok = apexFetch(r, host, user, pass, *doc, why, sizeof why);
  uint32_t t = millis();
  Lock l;
  if (!ok) {
    strlcpy(dev[i].status, why, 40);
    for (int q = 0; q < n; q++) if (idx[q] < lay.nSources) srcState[idx[q]].valid = false;
    delete doc; return;
  }
  JsonObjectConst root = doc->as<JsonObjectConst>();
  int got = 0;
  for (int q = 0; q < n; q++) {
    if (idx[q] >= lay.nSources) continue;
    double v;
    if (pointlookup::apex::lookup(root, path[q], v)) { srcState[idx[q]].raw = v; srcState[idx[q]].valid = true; srcState[idx[q]].at = t; got++; }
    else srcState[idx[q]].valid = false;
  }
  dev[i].lastReply = t; dev[i].everReplied = true;
  strlcpy(dev[i].status, got ? "ok" : "no matching values", 40);
  delete doc;
}

// For the editor's browse list: reads the Apex now and returns its pickable points as a JSON array.
// Blocks a few seconds. Uses its own sign-in state so the polling loop's session is left alone.
static bool apexBrowse(int i, String& json, char* why, size_t wn) {
  char host[40], user[24], pass[32]; bool ok;
  { Lock l; strlcpy(host, cfg.dev[i].host, 40); strlcpy(user, cfg.dev[i].user, 24); strlcpy(pass, cfg.dev[i].pass, 32);
    ok = devUsed(cfg.dev[i]) && cfg.dev[i].type == DEV_APEX; }
  if (!ok) { strlcpy(why, "not an Apex controller", wn); return false; }
  JsonDocument* doc = new JsonDocument();
  ApexRun scratch;
  bool got = apexFetch(scratch, host, user, pass, *doc, why, wn);
  if (got) {
    JsonDocument* list = new JsonDocument();
    JsonArray a = list->to<JsonArray>();
    pointlookup::apex::list(doc->as<JsonObjectConst>(), a);
    serializeJson(*list, json);
    delete list;
  }
  delete doc;
  return got;
}

// ---------- Aquarino KH ----------
// The Aquarino serves one request at a time and answers 503 when busy. Requests go out one by one with a gap.
static bool aquarinoGet(const char* host, const char* obj, JsonDocument& out) {
  for (int attempt = 0; attempt < 3; attempt++) {
    HTTPClient http;
    http.useHTTP10(true);
    http.setConnectTimeout(3000);
    http.setTimeout(5000);
    char url[96]; snprintf(url, sizeof url, "http://%s/data.json?obj=%s", host, obj);
    if (!http.begin(url)) return false;
    int code = http.GET();
    bool ok = false;
    if (code == 200) ok = deserializeJson(out, http.getStream()) == DeserializationError::Ok;
    http.end();
    if (ok) return true;
    if (code != 503) return false;
    delay(1000);
  }
  return false;
}

static void aquarinoDevice(int i) {
  static uint32_t nextAt[MAX_DEVICES];
  char host[40]; bool want;
  { Lock l; strlcpy(host, cfg.dev[i].host, 40); want = devUsed(cfg.dev[i]) && cfg.dev[i].type == DEV_AQUARINO; }
  if (!want) { nextAt[i] = 0; return; }
  uint32_t now = millis();
  if (nextAt[i] && (int32_t)(now - nextAt[i]) < 0) return;
  nextAt[i] = now + AQUARINO_CYCLE_MS; if (!nextAt[i]) nextAt[i] = 1;

  int idx[layout::MAX_SOURCES]; char path[layout::MAX_SOURCES][40]; int n = 0;
  {
    Lock l;
    if (layoutActive)
      for (int k = 0; k < lay.nSources; k++)
        if (lay.src[k].kind == layout::K_AQUARINO && devIndexFromId(lay.src[k].device) == i) { idx[n] = k; strlcpy(path[n], lay.src[k].path, 40); n++; }
  }
  if (!n) { Lock l; strlcpy(dev[i].status, "no values chosen", 40); return; }

  // Each source is "object:key". Fetch every distinct object once.
  char objs[layout::MAX_SOURCES][16]; int no = 0;
  int objOf[layout::MAX_SOURCES]; const char* key[layout::MAX_SOURCES];
  for (int q = 0; q < n; q++) {
    char o[16]; objOf[q] = -1; key[q] = nullptr;
    if (!pointlookup::aquarino::split(path[q], o, sizeof o, &key[q])) continue;
    for (int u = 0; u < no; u++) if (!strcmp(objs[u], o)) { objOf[q] = u; break; }
    if (objOf[q] < 0) { strlcpy(objs[no], o, 16); objOf[q] = no++; }
  }
  JsonDocument* docs = new JsonDocument[no ? no : 1];
  bool have[layout::MAX_SOURCES] = {false};
  int answered = 0;
  for (int u = 0; u < no; u++) {
    if (u) delay(400);
    have[u] = aquarinoGet(host, objs[u], docs[u]);
    answered += have[u];
  }
  uint32_t t = millis();
  Lock l;
  int got = 0;
  for (int q = 0; q < n; q++) {
    if (idx[q] >= lay.nSources) continue;
    double v;
    if (objOf[q] >= 0 && have[objOf[q]] && pointlookup::aquarino::lookup(docs[objOf[q]].as<JsonVariantConst>(), key[q], v)) {
      srcState[idx[q]].raw = v; srcState[idx[q]].valid = true; srcState[idx[q]].at = t; got++;
    } else srcState[idx[q]].valid = false;
  }
  if (answered) { dev[i].lastReply = t; dev[i].everReplied = true; strlcpy(dev[i].status, got ? "ok" : "no matching values", 40); }
  else strlcpy(dev[i].status, "no answer", 40);
  delete[] docs;
}
