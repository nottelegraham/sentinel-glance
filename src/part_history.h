// Sentinel Glance: 7-day and 90-day history (ring buffers, flash logs).
// Included once by main.cpp. Verbatim move out of main.cpp, no code change: the first step toward separate
// modules and per-display targets (see docs/DESIGN-layouts-and-targets.md).
#pragma once
#include "layout.h"
#include "layout_eval.h"
// ==========================================================================================

// ==========================================================================================
// History: 7 days at 1-minute resolution + 90 days of 15-minute averages, per tile.
// Rings live in PSRAM and are indexed by absolute time (epoch minute / quarter hour), so a
// power cut shows up as a gap. Records are appended to LittleFS logs (one small write every
// 10 minutes for the minute data, one per quarter hour for the averages) and replayed at boot.
// Nothing is recorded until the clock is set from the network.
// ==========================================================================================
#ifdef BOARD_EINK   // no PSRAM and no graphs on this board: keep the rings tiny
constexpr int FINE_LEN = 60;
constexpr int COARSE_LEN = 8;
#elif defined(BOARD_E32R35T)   // no PSRAM: 1 hour of minutes and 24 hours of 15-minute averages
constexpr int FINE_LEN = 60;
constexpr int COARSE_LEN = 96;
#else
constexpr int FINE_LEN = 7 * 1440;      // minutes
constexpr int COARSE_LEN = 90 * 96;     // quarter hours
#endif
#ifdef BOARD_E32R35T
constexpr int NRANGE = 3;               // 1 h, 6 h, 24 h
#else
constexpr int NRANGE = 5;
#endif
const int RANGE_MIN[] = {60, 360, 1440, 10080, 129600};   // 1 h, 6 h, 24 h, 7 d, 90 d
const char* RANGE_TXT[] = {"1h", "6h", "24h", "7d", "90d"};
const char* FINE_LOG = "/hist_1m.log";
const char* COARSE_LOG = "/hist_15m.log";
constexpr uint32_t LOG_MAGIC = 0x31484C47;   // "GLH1"

// One history slot per saved value (up to layout::MAX_SOURCES). Without a saved layout, slots 0..3 are the four tiles.
layout::Layout lay;                  // the active layout, guarded by mtx
volatile bool layoutActive = false;  // false: the original home screen is drawn
volatile uint32_t layVersion = 0;    // bumped on every change, so the UI copies lay only when needed

struct SrcState { bool valid = false; double raw = 0; uint32_t at = 0; };
SrcState srcState[layout::MAX_SOURCES];   // latest raw value of each source, guarded by mtx
constexpr int NH = layout::MAX_SOURCES;
float* fineH[NH];
float* coarseH[NH];
int32_t fineLast = -1, coarseLast = -1;     // newest slot written (-1 = empty)
float qSum[NH]; uint16_t qCnt[NH]; int32_t qCur = -1;
float* gbuf = nullptr;                      // shared scratch for drawing (the longer ring)
volatile bool histDeleteReq = false;
bool fsOk = false;

struct HRec { int32_t when; float v[NH]; };
volatile bool histRewriteReq = false;   // set when slots were cleared: the flash logs are rewritten from the rings
HRec finePending[16]; int finePendingN = 0;

static int32_t nowMinute() { return (int32_t)(time(nullptr) / 60); }

// caller holds the lock
static void ringPut(float** ring, int len, int32_t& last, int32_t when, const float* v) {
  if (last >= 0 && when <= last) {                       // replayed or out of order
    if (when > last - len) for (int t = 0; t < NH; t++) ring[t][when % len] = v[t];
    return;
  }
  if (last >= 0) {
    int32_t gap = when - last - 1;
    if (gap >= len) { for (int t = 0; t < NH; t++) for (int k = 0; k < len; k++) ring[t][k] = NAN; }
    else for (int32_t m = last + 1; m < when; m++) for (int t = 0; t < NH; t++) ring[t][m % len] = NAN;
  }
  for (int t = 0; t < NH; t++) ring[t][when % len] = v[t];
  last = when;
}

static float ringGet(float** ring, int len, int32_t last, int t, int32_t when) {
  if (last < 0 || when > last || when <= last - len || when < 0) return NAN;
  return ring[t][when % len];
}

static void clearTileHistory(int t) {   // caller holds the lock
  for (int k = 0; k < FINE_LEN; k++) fineH[t][k] = NAN;
  for (int k = 0; k < COARSE_LEN; k++) coarseH[t][k] = NAN;
  qSum[t] = 0; qCnt[t] = 0;
}

// Fills buf with the whole window for range r (oldest → newest, NaN = no data). Returns its length.
static int gatherRange(int t, int r, float* buf) {
  Lock l;
  if (RANGE_MIN[r] <= FINE_LEN) {
    int n = RANGE_MIN[r];
    int32_t end = timeValid() ? nowMinute() : fineLast;
    for (int k = 0; k < n; k++) buf[k] = ringGet(fineH, FINE_LEN, fineLast, t, end - n + 1 + k);
    return n;
  }
  int n = min(RANGE_MIN[r] / 15, COARSE_LEN);
  int32_t end = timeValid() ? nowMinute() / 15 : coarseLast;
  for (int k = 0; k < n; k++) buf[k] = ringGet(coarseH, COARSE_LEN, coarseLast, t, end - n + 1 + k);
  return n;
}

// ---------- flash logs ----------
static void appendRecs(const char* path, const HRec* r, int n) {
  if (!fsOk || n <= 0) return;
  File f = LittleFS.open(path, FILE_APPEND);
  if (!f) return;
  if (f.size() == 0) { uint32_t m = LOG_MAGIC; uint8_t nt = NH; f.write((uint8_t*)&m, 4); f.write(&nt, 1); }
  f.write((const uint8_t*)r, sizeof(HRec) * n);
  f.close();
}

static void loadLog(const char* path, float** ring, int len, int32_t& last) {
  File f = LittleFS.open(path, FILE_READ);
  if (!f) return;
  uint32_t m = 0; uint8_t nt = 0;
  if (f.read((uint8_t*)&m, 4) != 4 || f.read(&nt, 1) != 1 || m != LOG_MAGIC || nt != NH) { f.close(); LittleFS.remove(path); return; }
  HRec r;
  while (f.read((uint8_t*)&r, sizeof r) == sizeof r) { Lock l; ringPut(ring, len, last, r.when, r.v); }
  f.close();
}

// Rewrites a log from its ring when it has grown past keepSlots * 1.15, so it never fills the flash.
static void compactLog(const char* path, float** ring, int len, int32_t last, bool force = false) {
  if (!fsOk || last < 0) return;
  File f = LittleFS.open(path, FILE_READ);
  if (!f) return;
  size_t sz = f.size(); f.close();
  if (!force && sz < (size_t)(len * 1.15) * sizeof(HRec)) return;
  String tmp = String(path) + ".tmp";
  File o = LittleFS.open(tmp, FILE_WRITE);
  if (!o) return;
  uint32_t m = LOG_MAGIC; uint8_t nt = NH; o.write((uint8_t*)&m, 4); o.write(&nt, 1);
  for (int32_t w = last - len + 1; w <= last; w++) {
    HRec r; r.when = w; bool any = false;
    { Lock l; for (int t = 0; t < NH; t++) { r.v[t] = ringGet(ring, len, last, t, w); any |= !isnan(r.v[t]); } }
    if (any) o.write((uint8_t*)&r, sizeof r);
  }
  o.close();
  LittleFS.remove(path);
  LittleFS.rename(tmp, path);
}

static void flushFine() { appendRecs(FINE_LOG, finePending, finePendingN); finePendingN = 0; }

static void historyBegin() {
  fsOk = LittleFS.begin(true);   // formats the empty storage partition on first use
  if (!fsOk) return;
  loadLog(FINE_LOG, fineH, FINE_LEN, fineLast);
  loadLog(COARSE_LOG, coarseH, COARSE_LEN, coarseLast);
  compactLog(FINE_LOG, fineH, FINE_LEN, fineLast);
  compactLog(COARSE_LOG, coarseH, COARSE_LEN, coarseLast);
}

// Called from the network task every loop: one point per minute once the clock is set.
static void historyTick() {
  static int32_t lastRec = -1;
  static uint32_t lastCompact = 0;
  if (histDeleteReq) {
    histDeleteReq = false;
    { Lock l; for (int t = 0; t < NH; t++) clearTileHistory(t); fineLast = coarseLast = -1; qCur = -1; finePendingN = 0; }
    if (fsOk) { LittleFS.remove(FINE_LOG); LittleFS.remove(COARSE_LOG); }
    lastRec = -1;
  }
  if (histRewriteReq) {
    histRewriteReq = false;
    flushFine();
    compactLog(FINE_LOG, fineH, FINE_LEN, fineLast, true);
    compactLog(COARSE_LOG, coarseH, COARSE_LEN, coarseLast, true);
  }
  if (!timeValid()) return;
  int32_t m = nowMinute();
  if (m == lastRec) return;
  lastRec = m;
  HRec rec; rec.when = m;
  HRec q; bool qDone = false;
  {
    Lock l;
    for (int t = 0; t < NH; t++) {
      rec.v[t] = NAN;
      if (layoutActive) {            // a saved layout: slot k is its value k
        if (t < lay.nSources && srcState[t].valid && millis() - srcState[t].at < staleMs) rec.v[t] = (float)layout::shownValue(lay.src[t], srcState[t].raw);
      } else if (t < NUM_TILES && tileState[t].valid && millis() - tileState[t].at < staleMs) {
        rec.v[t] = tileState[t].value;
      }
    }
    ringPut(fineH, FINE_LEN, fineLast, m, rec.v);
    int32_t qq = m / 15;
    if (qCur >= 0 && qq != qCur) {                     // close the finished quarter hour
      q.when = qCur;
      for (int t = 0; t < NH; t++) { q.v[t] = qCnt[t] ? qSum[t] / qCnt[t] : NAN; qSum[t] = 0; qCnt[t] = 0; }
      ringPut(coarseH, COARSE_LEN, coarseLast, qCur, q.v);
      qDone = true;
    }
    qCur = qq;
    for (int t = 0; t < NH; t++) if (!isnan(rec.v[t])) { qSum[t] += rec.v[t]; qCnt[t]++; }
  }
  finePending[finePendingN++] = rec;
  if (finePendingN >= 10) flushFine();
  if (qDone) appendRecs(COARSE_LOG, &q, 1);
  if (millis() - lastCompact > 3600000UL) {            // hourly size check
    lastCompact = millis();
    compactLog(FINE_LOG, fineH, FINE_LEN, fineLast);
    compactLog(COARSE_LOG, coarseH, COARSE_LEN, coarseLast);
  }
}

