// Sentinel Glance: the saved screen layout (sources and screens), kept in LittleFS as /layout.json.
// Included once by main.cpp, after part_history.h (needs fsOk) and before part_web.h / part_net.h.
// Until a layout has been saved the original home screen is drawn, so nothing changes by itself.
#pragma once
#include "layout.h"
#include "layout_eval.h"

static const char* LAYOUT_FILE = "/layout.json";
static const char* LAYOUT_TMP = "/layout.tmp";

layout::Layout lay;                  // the active layout, guarded by mtx
volatile bool layoutActive = false;  // false: the original home screen is drawn
volatile uint32_t layVersion = 0;    // bumped on every change, so the UI copies lay only when needed

struct SrcState { bool valid = false; double raw = 0; uint32_t at = 0; };
SrcState srcState[layout::MAX_SOURCES];   // latest raw value of each source, guarded by mtx

// "d1" .. "d6" -> 0 .. 5, anything else -> -1
static int devIndexFromId(const char* id) {
  if (!id || id[0] != 'd' || !id[1]) return -1;
  char* end = nullptr;
  long n = strtol(id + 1, &end, 10);
  if (*end || n < 1 || n > MAX_DEVICES) return -1;
  return (int)n - 1;
}

// The layout an existing owner already sees: the four original tiles. Used as the editor's starting point.
static void layoutFromTiles(layout::Layout& out) {
  layout::LegacyTile t[NUM_TILES];
  {
    Lock l;
    for (int i = 0; i < NUM_TILES; i++) {
      const TileCfg& c = cfg.tile[i];
      TileSpec s = tileSpec(c);
      layout::LegacyTile& o = t[i];
      memset(&o, 0, sizeof o);
      strlcpy(o.label, c.label, sizeof o.label);
      o.device = c.device;
      o.isPump = isPumpPreset(c.preset);
      o.reg = o.isPump ? c.reg : s.reg;
      o.scale = s.divisor;
      o.decimals = s.decimals;
      strlcpy(o.unit, s.unit, sizeof o.unit);
      o.capacityML = c.capacityML;
      o.alarmMask = c.alarmMask;
      o.hasLow = c.useLimits;
      o.hasHigh = c.useLimits && !o.isPump;   // a pump tile only has a low alarm; its stored high of 0 means none
      o.low = c.low; o.high = c.high;
      o.color = c.color;
    }
  }
  layout::migrateLegacy(out, t, NUM_TILES);
}

// Makes `n` the active layout (caller owns n).
static void layoutActivate(const layout::Layout& n) {
  Lock l;
  lay = n;
  for (int i = 0; i < layout::MAX_SOURCES; i++) srcState[i] = SrcState();
  layoutActive = true;
  layVersion++;
}

// Called once from the network task after the file system is up.
static void layoutBegin() {
  if (!fsOk || !LittleFS.exists(LAYOUT_FILE)) return;
  File f = LittleFS.open(LAYOUT_FILE, FILE_READ);
  if (!f) return;
  JsonDocument d;
  DeserializationError e = deserializeJson(d, f);
  f.close();
  if (e) return;
  layout::Layout* n = new layout::Layout();   // heap: it is far bigger than the network task's stack allows
  char err[64];
  if (layout::fromJson(*n, d.as<JsonVariantConst>(), err, sizeof err)) layoutActivate(*n);
  delete n;
}

// Checks and saves a layout posted from the editor. On failure `err` says what is wrong and nothing changes.
static bool layoutSet(JsonVariantConst doc, char* err, size_t errN) {
  layout::Layout* n = new layout::Layout();
  bool ok = layout::fromJson(*n, doc, err, errN);
  if (ok && !fsOk) { snprintf(err, errN, "storage not available"); ok = false; }
  if (ok) {
    JsonDocument out;
    layout::toJson(*n, out);   // store the normalized form, not what was posted
    File f = LittleFS.open(LAYOUT_TMP, FILE_WRITE);
    if (!f) { snprintf(err, errN, "could not write the layout"); ok = false; }
    else {
      size_t w = serializeJson(out, f);
      f.close();
      if (!w) { snprintf(err, errN, "could not write the layout"); ok = false; }
      else { LittleFS.remove(LAYOUT_FILE); LittleFS.rename(LAYOUT_TMP, LAYOUT_FILE); }
    }
  }
  if (ok) layoutActivate(*n);
  delete n;
  return ok;
}

// Back to the original home screen.
static void layoutReset() {
  if (fsOk) { LittleFS.remove(LAYOUT_FILE); LittleFS.remove(LAYOUT_TMP); }
  Lock l;
  layoutActive = false;
  layVersion++;
}
