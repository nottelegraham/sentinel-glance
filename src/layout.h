// Layout schema v2: sources (values to read) and screens (where to show them).
// Pure data and JSON; no display, network or flash access, so it also builds on a PC for tests.
// See docs/DESIGN-layouts-and-targets.md, sections 5 to 7.
#pragma once
#include <ArduinoJson.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdarg>
#include "ghl_api.h"

namespace layout {

constexpr int MAX_SOURCES = 16;
constexpr int MAX_SCREENS = 6;
constexpr int MAX_WIDGETS = 12;   // per screen, per display profile
constexpr int PROFILES = 3;
constexpr int CELL_PX = 40;

enum Profile : uint8_t { CORE2 = 0, AITRIP28 = 1, CROWPANEL42 = 2 };
struct ProfileInfo { const char* name; int cols, rows; };
inline const ProfileInfo& profileInfo(int p) {
  static const ProfileInfo t[PROFILES] = {{"core2", 8, 6}, {"aitrip28", 6, 8}, {"crowpanel42", 10, 7}};
  return t[p];
}

enum Kind : uint8_t { K_API = 0, K_REG, K_PUMP, K_APEX, K_AQUARINO };
inline const char* kindName(int k) {
  static const char* n[] = {"api", "reg", "pump", "apex", "aquarino"};
  return (k >= 0 && k <= K_AQUARINO) ? n[k] : "?";
}
inline int kindFromName(const char* s) {
  for (int k = 0; k <= K_AQUARINO; k++) if (!strcmp(s, kindName(k))) return k;
  return -1;
}

enum WType : uint8_t { W_NUMBER = 0, W_DOT, W_BAR, W_SPARK, W_ALARMS, W_CLOCK, W_TEXT, W_RINGS };
inline const char* widgetName(int w) {
  static const char* n[] = {"number", "dot", "bar", "spark", "alarms", "clock", "text", "rings"};
  return (w >= 0 && w <= W_RINGS) ? n[w] : "?";
}
inline int widgetFromName(const char* s) {
  for (int w = 0; w <= W_RINGS; w++) if (!strcmp(s, widgetName(w))) return w;
  return -1;
}
inline bool widgetNeedsSource(int w) { return w == W_NUMBER || w == W_DOT || w == W_BAR || w == W_SPARK || w == W_RINGS; }

struct Source {
  char id[8];          // "s1"; letters, digits, _ and -
  uint8_t kind;        // Kind
  char device[8];      // device id, e.g. "d1"; resolved against the device list by the firmware
  char label[16];
  char unit[8];
  uint8_t decimals;
  float scale;         // raw / scale = shown value
  uint16_t reg;        // K_REG: register
  uint8_t pump;        // K_PUMP: pump 1..6
  uint32_t capacityML; // K_PUMP: container size, for percent full (0 = unknown)
  char path[40];       // K_API: allow-listed GET path; K_APEX / K_AQUARINO: point name
  uint32_t alarmMask;  // K_REG: tile alarms when (controller sensor alarm mask & this) != 0
  bool hasLow, hasHigh;
  float low, high;     // local limits on top of the controller's own alarms
  bool hasTarget;      // the value this one should sit at: drawn at 12 o'clock on a Rings tile
  float target, span;  // span = how far from the target fills half of a ring (0 = pick one from the target)
};

struct Widget {
  uint8_t type;        // WType
  int8_t src;          // index into Layout::src, -1 for widgets that need none
  uint8_t x, y, w, h;  // cells
  uint32_t color;      // accent, 0xRRGGBB; 0 = default
  uint8_t src2;        // W_SPARK: a second value on the right-hand scale; W_RINGS: the middle ring. Source index + 1 (0 = none)
  uint8_t src3;        // W_RINGS: the inner ring, source index + 1 (0 = none)
  char text[16];       // W_TEXT
};

struct Screen {
  char id[8];
  char title[16];
  uint8_t n[PROFILES];
  Widget w[PROFILES][MAX_WIDGETS];
};

struct Layout {
  uint8_t nSources;
  uint8_t nScreens;
  uint8_t rotateSec;   // 0 = stay on the first screen
  Source src[MAX_SOURCES];
  Screen scr[MAX_SCREENS];
};

inline int findSource(const Layout& l, const char* id) {
  for (int i = 0; i < l.nSources; i++) if (!strcmp(l.src[i].id, id)) return i;
  return -1;
}

// One empty screen, no sources.
inline void defaults(Layout& l) {
  memset(&l, 0, sizeof l);
  l.nScreens = 1;
  strcpy(l.scr[0].id, "home");
  strcpy(l.scr[0].title, "Home");
  l.rotateSec = 10;
}

namespace detail {

inline bool idOk(const char* s) {
  size_t n = strlen(s);
  if (n < 1 || n > 7) return false;
  for (size_t i = 0; i < n; i++) {
    char c = s[i];
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '-')) return false;
  }
  return true;
}

// Text shown on a display: printable ASCII only, and it has to fit.
inline bool textOk(const char* s, size_t cap) {
  size_t n = strlen(s);
  if (n >= cap) return false;
  for (size_t i = 0; i < n; i++) if ((unsigned char)s[i] < 0x20 || (unsigned char)s[i] > 0x7E) return false;
  return true;
}

// printf-style: pass exactly the arguments the format uses, in order.
#if defined(__GNUC__)
__attribute__((format(printf, 3, 4)))
#endif
inline bool fail(char* err, size_t errN, const char* fmt, ...) {
  if (err && errN) { va_list ap; va_start(ap, fmt); vsnprintf(err, errN, fmt, ap); va_end(ap); }
  return false;
}

inline bool getStr(JsonVariantConst v, char* dst, size_t cap, bool required, bool& bad) {
  if (v.isNull()) { dst[0] = 0; if (required) bad = true; return !required; }
  if (!v.is<const char*>()) { bad = true; return false; }
  const char* s = v.as<const char*>();
  if (!textOk(s, cap)) { bad = true; return false; }
  strcpy(dst, s);
  return true;
}

inline uint32_t parseColor(JsonVariantConst v, bool& bad) {
  if (v.isNull()) return 0;
  if (!v.is<const char*>()) { bad = true; return 0; }
  const char* h = v.as<const char*>();
  if (*h != '#' || strlen(h) != 7) { bad = true; return 0; }
  char* end = nullptr;
  unsigned long c = strtoul(h + 1, &end, 16);
  if (*end) { bad = true; return 0; }
  return (uint32_t)c;
}

}  // namespace detail

// Reads and checks a layout. `out` is overwritten even when this fails: parse into scratch space and
// only replace the live layout when it returns true. `err` gets a short reason.
inline bool fromJson(Layout& out, JsonVariantConst doc, char* err = nullptr, size_t errN = 0) {
  using namespace detail;
  defaults(out);
  out.nScreens = 0;
  if (!doc.is<JsonObjectConst>()) return fail(err, errN, "layout is not an object");
  if (doc["version"].as<int>() != 2) return fail(err, errN, "unsupported layout version");

  JsonArrayConst srcs = doc["sources"];
  if (!doc["sources"].isNull() && !doc["sources"].is<JsonArrayConst>()) return fail(err, errN, "sources is not a list");
  if (srcs.size() > (size_t)MAX_SOURCES) return fail(err, errN, "too many sources (max %d)", MAX_SOURCES);
  for (JsonObjectConst o : srcs) {
    int i = out.nSources;
    Source& s = out.src[i];
    bool bad = false;
    getStr(o["id"], s.id, sizeof s.id, true, bad);
    if (bad || !idOk(s.id)) return fail(err, errN, "source %d: bad id", i + 1);
    if (findSource(out, s.id) >= 0) return fail(err, errN, "source %d: id used twice", i + 1);
    const char* kn = o["kind"].as<const char*>();
    int k = kn ? kindFromName(kn) : -1;
    if (k < 0) return fail(err, errN, "source %d: unknown kind", i + 1);
    s.kind = (uint8_t)k;
    getStr(o["device"], s.device, sizeof s.device, true, bad);
    if (bad || !idOk(s.device)) return fail(err, errN, "source %d: bad device id", i + 1);
    getStr(o["label"], s.label, sizeof s.label, false, bad);
    getStr(o["unit"], s.unit, sizeof s.unit, false, bad);
    if (bad) return fail(err, errN, "source %d: label or unit too long or not plain text", i + 1);
    int dec = o["decimals"].isNull() ? 0 : o["decimals"].as<int>();
    if (dec < 0 || dec > 3) return fail(err, errN, "source %d: decimals must be 0 to 3", i + 1);
    s.decimals = (uint8_t)dec;
    float sc = o["scale"].isNull() ? 1.0f : o["scale"].as<float>();
    if (!(sc > 0) || !std::isfinite(sc)) return fail(err, errN, "source %d: scale must be above 0", i + 1);
    s.scale = sc;
    s.hasTarget = false; s.target = 0; s.span = 0;
    if (!o["target"].isNull()) {
      float tg = o["target"].as<float>(), sp = o["span"].isNull() ? 0.0f : o["span"].as<float>();
      if (!std::isfinite(tg) || !std::isfinite(sp) || sp < 0) return fail(err, errN, "source %d: target must be a number and its range 0 or more", i + 1);
      s.hasTarget = true; s.target = tg; s.span = sp;
    }
    if (k == K_REG) {
      long r = o["reg"].isNull() ? -1 : o["reg"].as<long>();
      if (r < 0 || r > 65535) return fail(err, errN, "source %d: register must be 0 to 65535", i + 1);
      s.reg = (uint16_t)r;
      s.alarmMask = o["alarmMask"].isNull() ? 0 : o["alarmMask"].as<uint32_t>();
    } else if (k == K_PUMP) {
      int p = o["pump"].isNull() ? 0 : o["pump"].as<int>();
      if (p < 1 || p > 6) return fail(err, errN, "source %d: pump must be 1 to 6", i + 1);
      s.pump = (uint8_t)p;
      long cap = o["capacityML"].isNull() ? 0 : o["capacityML"].as<long>();
      if (cap < 0 || cap > 3000000L) return fail(err, errN, "source %d: bad container size", i + 1);
      s.capacityML = (uint32_t)cap;
    } else if (k == K_API) {
      const char* p = o["path"].as<const char*>();
      if (!p || !ghlapi::normalize(p, s.path, sizeof s.path)) return fail(err, errN, "source %d: path is not a readable GHL API value", i + 1);
    } else {   // Apex and Aquarino point names
      getStr(o["path"], s.path, sizeof s.path, true, bad);
      if (bad || !s.path[0]) return fail(err, errN, "source %d: missing or bad point name", i + 1);
    }
    out.nSources++;
  }

  // thresholds: { "<source id>": { "low": n, "high": n } }
  if (!doc["thresholds"].isNull()) {
    if (!doc["thresholds"].is<JsonObjectConst>()) return fail(err, errN, "thresholds is not an object");
    for (JsonPairConst kv : doc["thresholds"].as<JsonObjectConst>()) {
      int i = findSource(out, kv.key().c_str());
      if (i < 0) return fail(err, errN, "limits for unknown source %s", kv.key().c_str());
      Source& s = out.src[i];
      if (!kv.value()["low"].isNull()) { s.hasLow = true; s.low = kv.value()["low"].as<float>(); }
      if (!kv.value()["high"].isNull()) { s.hasHigh = true; s.high = kv.value()["high"].as<float>(); }
      if (!std::isfinite(s.low) || !std::isfinite(s.high)) return fail(err, errN, "limits for %s are not numbers", s.id);
      if (s.hasLow && s.hasHigh && s.low >= s.high) return fail(err, errN, "limits for %s: low must be below high", s.id);
    }
  }

  JsonArrayConst scrs = doc["screens"];
  if (!doc["screens"].is<JsonArrayConst>() || scrs.size() < 1) return fail(err, errN, "needs at least one screen");
  if (scrs.size() > (size_t)MAX_SCREENS) return fail(err, errN, "too many screens (max %d)", MAX_SCREENS);
  for (JsonObjectConst so : scrs) {
    int si = out.nScreens;
    Screen& sc = out.scr[si];
    bool bad = false;
    getStr(so["id"], sc.id, sizeof sc.id, true, bad);
    if (bad || !idOk(sc.id)) return fail(err, errN, "screen %d: bad id", si + 1);
    for (int j = 0; j < si; j++) if (!strcmp(out.scr[j].id, sc.id)) return fail(err, errN, "screen %d: id used twice", si + 1);
    getStr(so["title"], sc.title, sizeof sc.title, false, bad);
    if (bad) return fail(err, errN, "screen %d: title too long or not plain text", si + 1);
    JsonObjectConst profs = so["profiles"];
    for (int p = 0; p < PROFILES; p++) {
      JsonArrayConst ws = profs[profileInfo(p).name];
      if (!profs[profileInfo(p).name].isNull() && !profs[profileInfo(p).name].is<JsonArrayConst>())
        return fail(err, errN, "screen %d: layout for a display is not a list", si + 1);
      if (ws.size() > (size_t)MAX_WIDGETS) return fail(err, errN, "screen %d: too many tiles (max %d)", si + 1, MAX_WIDGETS);
      const ProfileInfo& pi = profileInfo(p);
      static_assert(MAX_WIDGETS <= 255, "count fits a byte");
      for (JsonObjectConst wo : ws) {
        int wi = sc.n[p];
        Widget& w = sc.w[p][wi];
        const char* wn = wo["w"].as<const char*>();
        int wt = wn ? widgetFromName(wn) : -1;
        if (wt < 0) return fail(err, errN, "screen %d tile %d: unknown widget", si + 1, wi + 1);
        w.type = (uint8_t)wt;
        w.src = -1;
        if (widgetNeedsSource(wt)) {
          const char* sid = wo["src"].as<const char*>();
          int idx = sid ? findSource(out, sid) : -1;
          if (idx < 0) return fail(err, errN, "screen %d tile %d: needs a source that exists", si + 1, wi + 1);
          w.src = (int8_t)idx;
        }
        w.src2 = 0;
        if ((wt == W_SPARK || wt == W_RINGS) && !wo["src2"].isNull()) {
          const char* sid2 = wo["src2"].as<const char*>();
          int idx2 = sid2 ? findSource(out, sid2) : -1;
          if (idx2 < 0) return fail(err, errN, "screen %d tile %d: the second value does not exist", si + 1, wi + 1);
          w.src2 = (uint8_t)(idx2 + 1);
        }
        w.src3 = 0;
        if (wt == W_RINGS && !wo["src3"].isNull()) {
          const char* sid3 = wo["src3"].as<const char*>();
          int idx3 = sid3 ? findSource(out, sid3) : -1;
          if (idx3 < 0) return fail(err, errN, "screen %d tile %d: the third value does not exist", si + 1, wi + 1);
          w.src3 = (uint8_t)(idx3 + 1);
        }
        long x = wo["x"].isNull() ? -1 : wo["x"].as<long>(), y = wo["y"].isNull() ? -1 : wo["y"].as<long>();
        long cw = wo["cw"].isNull() ? 0 : wo["cw"].as<long>(), ch = wo["ch"].isNull() ? 0 : wo["ch"].as<long>();
        if (x < 0 || y < 0 || cw < 1 || ch < 1 || x + cw > pi.cols || y + ch > pi.rows)
          return fail(err, errN, "screen %d tile %d: outside the grid", si + 1, wi + 1);
        w.x = (uint8_t)x; w.y = (uint8_t)y; w.w = (uint8_t)cw; w.h = (uint8_t)ch;
        bool cbad = false;
        w.color = parseColor(wo["color"], cbad);
        if (cbad) return fail(err, errN, "screen %d tile %d: color must look like #RRGGBB", si + 1, wi + 1);
        if (wt == W_TEXT) {
          getStr(wo["text"], w.text, sizeof w.text, true, bad);
          if (bad) return fail(err, errN, "screen %d tile %d: text missing, too long or not plain text", si + 1, wi + 1);
        }
        for (int j = 0; j < wi; j++) {
          const Widget& o = sc.w[p][j];
          if (w.x < o.x + o.w && o.x < w.x + w.w && w.y < o.y + o.h && o.y < w.y + w.h)
            return fail(err, errN, "screen %d tile %d: overlaps another tile", si + 1, wi + 1);
        }
        sc.n[p]++;
      }
    }
    out.nScreens++;
  }
  int rs = doc["rotateSec"].isNull() ? 10 : doc["rotateSec"].as<int>();
  if (rs < 0 || rs > 120) return fail(err, errN, "rotate time must be 0 to 120 seconds");
  out.rotateSec = (uint8_t)rs;
  return true;
}

inline void toJson(const Layout& l, JsonDocument& d) {
  d["version"] = 2;
  JsonArray srcs = d["sources"].to<JsonArray>();
  JsonObject th;
  for (int i = 0; i < l.nSources; i++) {
    const Source& s = l.src[i];
    JsonObject o = srcs.add<JsonObject>();
    o["id"] = s.id; o["device"] = s.device; o["kind"] = kindName(s.kind);
    o["label"] = s.label; o["unit"] = s.unit; o["decimals"] = s.decimals; o["scale"] = s.scale;
    if (s.kind == K_REG) { o["reg"] = s.reg; if (s.alarmMask) o["alarmMask"] = s.alarmMask; }
    if (s.kind == K_PUMP) { o["pump"] = s.pump; o["capacityML"] = s.capacityML; }
    if (s.kind == K_API || s.kind == K_APEX || s.kind == K_AQUARINO) o["path"] = s.path;
    if (s.hasTarget) { o["target"] = s.target; if (s.span > 0) o["span"] = s.span; }
    if (s.hasLow || s.hasHigh) {
      if (th.isNull()) th = d["thresholds"].to<JsonObject>();
      JsonObject t = th[s.id].to<JsonObject>();
      if (s.hasLow) t["low"] = s.low;
      if (s.hasHigh) t["high"] = s.high;
    }
  }
  JsonArray scrs = d["screens"].to<JsonArray>();
  for (int i = 0; i < l.nScreens; i++) {
    const Screen& sc = l.scr[i];
    JsonObject so = scrs.add<JsonObject>();
    so["id"] = sc.id; so["title"] = sc.title;
    JsonObject profs = so["profiles"].to<JsonObject>();
    for (int p = 0; p < PROFILES; p++) {
      JsonArray ws = profs[profileInfo(p).name].to<JsonArray>();
      for (int j = 0; j < sc.n[p]; j++) {
        const Widget& w = sc.w[p][j];
        JsonObject wo = ws.add<JsonObject>();
        wo["w"] = widgetName(w.type);
        if (w.src >= 0) wo["src"] = l.src[w.src].id;
        if (w.src2 && w.src2 <= l.nSources) wo["src2"] = l.src[w.src2 - 1].id;
        if (w.src3 && w.src3 <= l.nSources) wo["src3"] = l.src[w.src3 - 1].id;
        wo["x"] = w.x; wo["y"] = w.y; wo["cw"] = w.w; wo["ch"] = w.h;
        if (w.color) { char hex[8]; snprintf(hex, sizeof hex, "#%06lX", (unsigned long)(w.color & 0xFFFFFF)); wo["color"] = hex; }
        if (w.type == W_TEXT) wo["text"] = w.text;
      }
    }
  }
  d["rotateSec"] = l.rotateSec;
}

// ---- Migration from the original four fixed tiles -------------------------------------------------

struct LegacyTile {
  char label[16];
  uint8_t device;      // index into the device list
  bool isPump;
  uint16_t reg;        // register (reg tiles) or pump 1..6 (pump tiles)
  float scale;
  uint8_t decimals;
  char unit[8];
  uint32_t capacityML; // pump tiles
  uint32_t alarmMask;
  bool hasLow, hasHigh;
  float low, high;
  uint32_t color;
};

// Builds the layout an existing Core2 owner already sees: one "home" screen with the four tiles in a
// 2 x 2 arrangement on every display profile, so nothing changes until they edit it.
inline void migrateLegacy(Layout& l, const LegacyTile* t, int n) {
  defaults(l);
  if (n > 4) n = 4;
  if (n > MAX_SOURCES) n = MAX_SOURCES;
  Screen& sc = l.scr[0];
  for (int i = 0; i < n; i++) {
    Source& s = l.src[i];
    snprintf(s.id, sizeof s.id, "s%d", (i + 1) % 100);
    snprintf(s.device, sizeof s.device, "d%d", t[i].device + 1);
    s.kind = t[i].isPump ? K_PUMP : K_REG;
    strncpy(s.label, t[i].label, sizeof s.label - 1);
    strncpy(s.unit, t[i].unit, sizeof s.unit - 1);
    s.decimals = t[i].decimals > 3 ? 3 : t[i].decimals;
    s.scale = t[i].scale > 0 ? t[i].scale : 1.0f;
    if (t[i].isPump) { s.pump = (uint8_t)(t[i].reg >= 1 && t[i].reg <= 6 ? t[i].reg : 1); s.capacityML = t[i].capacityML; }
    else { s.reg = t[i].reg; s.alarmMask = t[i].alarmMask; }
    s.hasLow = t[i].hasLow; s.hasHigh = t[i].hasHigh; s.low = t[i].low; s.high = t[i].high;
    l.nSources++;
  }
  // Cell size and origin of each tile, per profile.
  static const uint8_t cw[PROFILES] = {4, 3, 5}, ch[PROFILES] = {3, 4, 3};
  for (int p = 0; p < PROFILES; p++) {
    for (int i = 0; i < n; i++) {
      Widget& w = sc.w[p][i];
      w.type = W_NUMBER; w.src = (int8_t)i;
      w.w = cw[p]; w.h = ch[p];
      w.x = (uint8_t)((i % 2) * cw[p]); w.y = (uint8_t)((i / 2) * ch[p]);
      w.color = t[i].color;
    }
    sc.n[p] = (uint8_t)n;
  }
}

}  // namespace layout
