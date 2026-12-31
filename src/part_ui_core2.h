// Sentinel Glance: Core2 display: drawing, screens, touch input, alarm glow.
// Included once by main.cpp. Verbatim move out of main.cpp, no code change: the first step toward separate
// modules and per-display targets (see docs/DESIGN-layouts-and-targets.md).
#pragma once
// ==========================================================================================
// UI
// ==========================================================================================

#ifdef BOARD_EINK
M5Canvas cv;
#else
M5Canvas cv(&M5.Display);
#endif

constexpr uint32_t COL_BG = 0xEEF1F5, COL_CARD = 0xFFFFFF, COL_INK = 0x1D2433, COL_MUTE = 0x6B7385,
                   COL_LINE = 0xD5DAE2, COL_RED = 0xD93025, COL_AMBER = 0xE8A317, COL_ACC = 0x2F6FED;

enum Screen { HOME, DETAIL, MENU, ALARMS, SETTINGS, SETTINGS2, NETWORK, ABOUT, SETUP };
Screen screen = HOME, alarmsFrom = HOME;
int detailTile = 0, detailRange = 2;   // index into RANGE_MIN

struct AlarmItem { char text[48]; bool offline; };
AlarmItem alarms[12]; int alarmCount = 0, offlineCount = 0, prevAlarmCount = 0;
bool tileAlarm[NUM_TILES], devOffline[MAX_DEVICES];

// snapshot taken once per frame
Config sc;
DevState sd[MAX_DEVICES];
TileState st[NUM_TILES];
PumpState sp[MAX_DEVICES][NUM_PUMPS];
bool pumpLow[MAX_DEVICES][NUM_PUMPS];
int doserCount = 0;  // enabled dosers; the Doser page lists their shown pumps
int homePage = 0;    // 0 = tiles, 1 = doser
uint32_t pageAt = 0, touchAt = 0;

// saved layout: the UI's own copy, refreshed only when the layout changes
layout::Layout uiLay;
uint32_t uiLayVer = 0;
bool uiLayActive = false;
SrcState ss[layout::MAX_SOURCES];
layout::Status layStat[layout::MAX_SOURCES];
int layScreen = 0;
uint32_t layScreenAt = 0;

static void takeSnapshot() {
  Lock l;
  sc = cfg;
  for (int i = 0; i < MAX_DEVICES; i++) sd[i] = dev[i];
  for (int i = 0; i < NUM_TILES; i++) st[i] = tileState[i];
  memcpy(sp, pumpState, sizeof sp);
  uiLayActive = layoutActive;
  if (layVersion != uiLayVer) { uiLay = lay; uiLayVer = layVersion; }
  memcpy(ss, srcState, sizeof ss);
}

static void addAlarm(bool offline, const char* fmt, ...) {
  if (alarmCount + offlineCount >= 12) return;
  AlarmItem& a = alarms[alarmCount + offlineCount];
  va_list ap; va_start(ap, fmt); vsnprintf(a.text, sizeof a.text, fmt, ap); va_end(ap);
  a.offline = offline;
  if (offline) offlineCount++; else alarmCount++;
}

static void evaluateAlarms() {
  alarmCount = offlineCount = 0;
  uint32_t now = millis();
  for (int i = 0; i < MAX_DEVICES; i++) {
    const DevState& d = sd[i];
    devOffline[i] = false;
    if (!devUsed(sc.dev[i])) continue;
    bool online = d.everReplied && now - d.lastReply < staleMs;
    if (!online) {
      if (now > staleMs) { devOffline[i] = true; addAlarm(true, "%s not responding", sc.dev[i].name); }
      continue;
    }
    if (sc.dev[i].type == DEV_DOSER) continue;
    // sensor alarm mask: name each set bit after the tile that shows that sensor, if there is one
    for (int b = 0; b < 32; b++) {
      if (!((uint32_t)d.alarm & (1u << b))) continue;
      const char* label = nullptr;
      for (int t = 0; t < NUM_TILES && !label; t++)
        if (sc.tile[t].device == i && (sc.tile[t].alarmMask & (1u << b))) label = sc.tile[t].label;
      if (label) addAlarm(false, "%s: %s alarm", sc.dev[i].name, label);
      else addAlarm(false, "%s: sensor %d alarm", sc.dev[i].name, b + 1);
    }
    if (d.leak) addAlarm(false, "%s: LEAK / level alarm", sc.dev[i].name);
  }
  // doser pumps below their low percent (single source for pump alarms, page and tiles)
  doserCount = 0;
  for (int i = 0; i < MAX_DEVICES; i++) {
    bool isDoser = devUsed(sc.dev[i]) && sc.dev[i].type == DEV_DOSER;
    doserCount += isDoser;
    for (int p = 0; p < NUM_PUMPS; p++) {
      const PumpCfg& pc = sc.dev[i].pump[p];
      const PumpState& ps = sp[i][p];
      bool fresh = ps.valid && now - ps.at < staleMs;
      pumpLow[i][p] = isDoser && fresh && pc.capML && pc.lowPct && ps.ml * 100LL < (int64_t)pc.lowPct * pc.capML;
      if (pumpLow[i][p]) addAlarm(false, "%s low: %d%%", pc.name, (int)(ps.ml * 100LL / pc.capML));
    }
  }
  for (int t = 0; t < NUM_TILES; t++) {
    if (uiLayActive) { tileAlarm[t] = false; continue; }   // a saved layout decides its own alarms, below
    const TileCfg& c = sc.tile[t];
    const DevState& d = sd[c.device];
    bool fresh = st[t].valid && now - st[t].at < staleMs;
    bool ctl = fresh && c.alarmMask && ((uint32_t)d.alarm & c.alarmMask);
    bool pump = isPumpPreset(c.preset);   // doser tiles follow their pump's low % setting
    bool lim = !pump && fresh && c.useLimits && (st[t].value < c.low || st[t].value > c.high);
    bool low = pump && c.reg >= 1 && c.reg <= NUM_PUMPS && pumpLow[c.device][c.reg - 1];
    tileAlarm[t] = ctl || lim || low;
    if (lim) {
      TileSpec s = tileSpec(c);
      addAlarm(false, "%s out of range: %.*f", c.label, s.decimals, st[t].value);
    }
  }
  if (uiLayActive) {
    for (int i = 0; i < uiLay.nSources; i++) {
      const layout::Source& ls = uiLay.src[i];
      int di = devIndexFromId(ls.device);
      bool have = ss[i].valid;
      uint32_t age = have ? (now - ss[i].at) / 1000 : 0;
      uint32_t mask = di >= 0 ? (uint32_t)sd[di].alarm : 0;
      layStat[i] = layout::statusFor(ls, have, ss[i].raw, mask, age);
      if (layout::isAlarm(layStat[i]))
        addAlarm(false, "%s: %s", ls.label, layStat[i] == layout::ST_LOW ? "low" : (layStat[i] == layout::ST_HIGH ? "high" : "alarm"));
    }
  }
  // keep alarms ahead of offline notices in the list
  for (int a = 0, b = 0; b < alarmCount + offlineCount; b++)
    if (!alarms[b].offline) { AlarmItem tmp = alarms[a]; alarms[a] = alarms[b]; alarms[b] = tmp; a++; }
}

// ---------- drawing primitives ----------
// While one of these exists, x offsets around cx keep the proportions of a circle there. Only the 3.5" board needs it: its
// screen is wider than the layout (strip_canvas.h).
#ifdef BOARD_E32R35T
struct RoundAt { explicit RoundAt(int cx) { cv.anchor(cx); } ~RoundAt() { cv.anchorOff(); } };
#else
struct RoundAt { explicit RoundAt(int) {} ~RoundAt() {} };
#endif

static void text(const char* s, int x, int y, const lgfx::IFont* f, uint32_t col, lgfx::textdatum_t datum) {
  cv.setFont(f); cv.setTextColor(C(col)); cv.setTextDatum(datum); cv.drawString(s, x, y);
}

static void drawHamburger(int x, int y, uint32_t col) {
  for (int k = 0; k < 3; k++) cv.fillRoundRect(x, y + k * 7, 22, 3, 1, C(col));
}

static void drawBell(int cx, int cy, uint32_t col) {
  RoundAt r(cx);
  cv.fillCircle(cx, cy - 3, 7, C(col));
  cv.fillRect(cx - 7, cy - 3, 15, 8, C(col));
  cv.fillRoundRect(cx - 10, cy + 4, 21, 3, 1, C(col));
  cv.fillCircle(cx, cy + 9, 2, C(col));
}

static void drawBack(int x, int y, uint32_t col) {
  cv.drawWideLine(x + 10, y, x, y + 10, 1.6f, C(col));
  cv.drawWideLine(x, y + 10, x + 10, y + 20, 1.6f, C(col));
}

// value + unit centred on cx; "F"/"C" get a drawn degree sign (GFX fonts are ASCII only)
static void drawValue(const char* val, const char* unit, int cx, int cy, const lgfx::IFont* vf, const lgfx::IFont* uf, uint32_t col) {
  cv.setFont(vf); int vw = cv.textWidth(val);
  bool deg = (strcmp(unit, "F") == 0 || strcmp(unit, "C") == 0);
  cv.setFont(uf); int uw = unit[0] ? cv.textWidth(unit) + (deg ? 9 : 0) + 4 : 0;
  int x0 = cx - (vw + uw) / 2;
  text(val, x0, cy, vf, col, middle_left);
  if (unit[0]) {
    int ux = x0 + vw + 4;
    cv.setFont(vf); int top = cy - cv.fontHeight() / 2 + 8;
    if (deg) { cv.drawCircle(ux + 3, top + 3, 3, C(col)); cv.drawCircle(ux + 3, top + 3, 2, C(col)); ux += 9; }
    text(unit, ux, top, uf, col, top_left);
  }
}

static void fmtValue(char* out, size_t n, int t) {
  TileSpec s = tileSpec(sc.tile[t]);
  bool fresh = st[t].valid && millis() - st[t].at < staleMs;
  if (!fresh) strlcpy(out, "--", n);
  else snprintf(out, n, "%.*f", s.decimals, st[t].value);
}

static void fmtAge(char* out, size_t n, uint32_t ms) {
  uint32_t s = ms / 1000;
  if (s < 60) snprintf(out, n, "%lus", (unsigned long)s);
  else if (s < 3600) snprintf(out, n, "%lum", (unsigned long)(s / 60));
  else snprintf(out, n, "%luh", (unsigned long)(s / 3600));
}

static void drawClock(int x, int y, lgfx::textdatum_t datum, const lgfx::IFont* f, uint32_t col) {
  char buf[16] = "--:--";
  if (timeValid()) {
    time_t now = time(nullptr); tm lt; localtime_r(&now, &lt);
    if (sc.clock24) strftime(buf, sizeof buf, "%H:%M", &lt);
    else { int h = lt.tm_hour % 12; if (!h) h = 12; snprintf(buf, sizeof buf, "%d:%02d %s", h, lt.tm_min, lt.tm_hour < 12 ? "AM" : "PM"); }
  }
  text(buf, x, y, f, col, datum);
}

static void drawTitleBar(const char* title, bool back) {
  cv.fillRect(0, 0, 320, 38, C(COL_CARD));
  cv.drawFastHLine(0, 38, 320, C(COL_LINE));
  if (back) drawBack(12, 9, COL_INK);
  text(title, back ? 34 : 12, 19, &fonts::FreeSansBold12pt7b, COL_INK, middle_left);
  drawClock(310, 19, middle_right, &fonts::FreeSans9pt7b, COL_MUTE);
}

// ---------- home ----------
const int TILE_X[] = {6, 164, 6, 164}, TILE_Y[] = {44, 44, 142, 142}, TW = 150, TH = 92;

static void drawDoserPage();
static void drawHaDash();
extern int haPage;
static bool haDashActive();

// ---------- page 1 graph: pH (left scale) and temperature (right scale) together ----------
int homeRange = 1;   // index into RANGE_MIN; tap the graph to change

static void drawHomeGraph() {
  const int cx = 6, cy = 142, cw = 308, ch = 94;
  const int gx = 42, gw = 236, gy = cy + 10, gh = ch - 28;
  cv.fillRoundRect(cx, cy, cw, ch, 10, C(COL_CARD));
  for (int k = 0; k <= 2; k++) cv.drawFastHLine(gx, gy + k * gh / 2, gw, C(0xEEF0F3));

  // pH on the left scale, temperature on the right, each in its tile's colour
  int left = sc.tile[1].preset == P_PH ? 1 : (sc.tile[0].preset == P_PH ? 0 : 1);
  int right = 1 - left;
  float* buf = gbuf;
  bool any = false;

  for (int side = 0; side < 2; side++) {
    int t = side == 0 ? left : right;
    TileSpec s = tileSpec(sc.tile[t]);
    int n = gatherRange(t, homeRange, buf), want = n;
    float lo = INFINITY, hi = -INFINITY; int cnt = 0;
    for (int k = 0; k < n; k++) if (!isnan(buf[k])) { lo = min(lo, buf[k]); hi = max(hi, buf[k]); cnt++; }
    uint32_t col = sc.tile[t].color;
    int lx = side == 0 ? gx - 4 : gx + gw + 4;
    lgfx::textdatum_t dt = side == 0 ? middle_right : middle_left;
    if (cnt < 2) { text("--", lx, gy + gh / 2, &fonts::Font0, col, dt); continue; }
    any = true;
    float minSpan = 4.0f * powf(10, -(int)s.decimals);
    if (hi - lo < minSpan) { float m = (hi + lo) / 2; lo = m - minSpan / 2; hi = m + minSpan / 2; }
    float pad = (hi - lo) * 0.12f; lo -= pad; hi += pad;
    for (int k = 0; k <= 2; k++) {
      char lb[12]; snprintf(lb, sizeof lb, "%.*f", s.decimals, hi - (hi - lo) * k / 2);
      text(lb, lx, gy + k * gh / 2, &fonts::Font0, col, dt);
    }
    auto Y = [&](float v) { return gy + gh - (v - lo) / (hi - lo) * gh; };
    int offset = want - n;
    float px0 = NAN, py0 = NAN;
    uint16_t lc = C(col);
    for (int c = 0; c < gw; c++) {
      int a = c * want / gw - offset, b = (c + 1) * want / gw - offset;
      if (b <= 0) continue;
      a = max(a, 0); b = min(max(b, a + 1), n);
      float acc = 0; int m = 0;
      for (int k = a; k < b; k++) if (!isnan(buf[k])) { acc += buf[k]; m++; }
      if (!m) { px0 = NAN; continue; }
      float px = gx + c, py = Y(acc / m);
      if (!isnan(px0)) cv.drawWideLine(px0, py0, px, py, 1.3f, lc); else cv.fillCircle(px, py, 1, lc);
      px0 = px; py0 = py;
    }
  }
  if (!any) text("Collecting history", cx + cw / 2, gy + gh / 2, &fonts::FreeSans9pt7b, COL_MUTE, middle_center);
  int by = cy + ch - 9;
  char rl[8]; snprintf(rl, sizeof rl, "-%s", RANGE_TXT[homeRange]);
  text(rl, gx, by, &fonts::Font0, COL_MUTE, middle_left);
  text("tap to change range", cx + cw / 2, by, &fonts::Font0, COL_MUTE, middle_center);
  text("now", gx + gw, by, &fonts::Font0, COL_MUTE, middle_right);
}

// ---------- a Graph tile: one or two values over time, each with its own scale (like the original home graph) ----------
// Left scale = the tile's value, right scale = its optional second value. Tap the tile to change the time range.
static void drawLayGraph(int x, int y, int wd, int ht, const layout::Widget& w) {
  uint32_t accent = w.color ? w.color : COL_ACC;
  int slot[2] = {w.src, (w.src2 && w.src2 <= uiLay.nSources) ? w.src2 - 1 : -1};
  uint32_t col[2] = {accent, accent == 0xE8833A ? 0x2F9E6E : 0xE8833A};
  bool two = slot[1] >= 0;
  cv.fillRoundRect(x, y, wd, ht, 8, C(COL_CARD));
  bool head = ht >= 70, foot = ht >= 52, wide = wd >= 150;
  int mL = wide ? 36 : 6, mR = (two && wide) ? 36 : 6;
  int gx = x + mL, gw = wd - mL - mR;
  int gy = y + (head ? 22 : 8), gh = ht - (head ? 22 : 8) - (foot ? 16 : 8);
  if (gh < 12 || gw < 30) return;
  for (int k = 0; k <= 2; k++) cv.drawFastHLine(gx, gy + k * gh / 2, gw, C(0xEEF0F3));

  bool any = false;
  for (int side = 0; side < (two ? 2 : 1); side++) {
    int si = slot[side];
    if (si < 0 || si >= uiLay.nSources) continue;
    const layout::Source& ls = uiLay.src[si];
    if (head) {   // name and current value, in the line's colour
      char val[16]; layout::formatValue(ls, ss[si].valid, ss[si].raw, val, sizeof val);
      char hd[40]; snprintf(hd, sizeof hd, "%s %s%s", ls.label, val, ls.unit);
      text(hd, side == 0 ? x + 8 : x + wd - 8, y + 12, &fonts::Font2, col[side], side == 0 ? middle_left : middle_right);
    }
    float* buf = gbuf;
    int n = gatherRange(si, homeRange, buf), want = n;
    float lo = INFINITY, hi = -INFINITY; int cnt = 0;
    for (int k = 0; k < n; k++) if (!isnan(buf[k])) { lo = min(lo, buf[k]); hi = max(hi, buf[k]); cnt++; }
    int lx = side == 0 ? gx - 4 : gx + gw + 4;
    lgfx::textdatum_t dt = side == 0 ? middle_right : middle_left;
    if (cnt < 2) { if (wide) text("--", lx, gy + gh / 2, &fonts::Font0, col[side], dt); continue; }
    any = true;
    float minSpan = 4.0f * powf(10, -(int)ls.decimals);
    if (hi - lo < minSpan) { float m = (hi + lo) / 2; lo = m - minSpan / 2; hi = m + minSpan / 2; }
    float pad = (hi - lo) * 0.12f; lo -= pad; hi += pad;
    if (wide) for (int k = 0; k <= 2; k++) {
      char lb[12]; snprintf(lb, sizeof lb, "%.*f", ls.decimals, hi - (hi - lo) * k / 2);
      text(lb, lx, gy + k * gh / 2, &fonts::Font0, col[side], dt);
    }
    int offset = want - n;
    float px0 = NAN, py0 = NAN;
    uint16_t lc = C(col[side]);
    for (int c = 0; c < gw; c++) {
      int a = c * want / gw - offset, b = (c + 1) * want / gw - offset;
      if (b <= 0) continue;
      a = max(a, 0); b = min(max(b, a + 1), n);
      float acc = 0; int m = 0;
      for (int k = a; k < b; k++) if (!isnan(buf[k])) { acc += buf[k]; m++; }
      if (!m) { px0 = NAN; continue; }
      float px = gx + c, py = gy + gh - (acc / m - lo) / (hi - lo) * gh;
      if (!isnan(px0)) cv.drawWideLine(px0, py0, px, py, 1.6f, lc); else cv.fillCircle(px, py, 1, lc);
      px0 = px; py0 = py;
    }
  }
  if (!any) text("Collecting history", x + wd / 2, gy + gh / 2, &fonts::FreeSans9pt7b, COL_MUTE, middle_center);
  if (foot) {
    int by = y + ht - 8;
    char rl[8]; snprintf(rl, sizeof rl, "-%s", RANGE_TXT[homeRange]);
    text(rl, gx, by, &fonts::Font0, COL_MUTE, middle_left);
    if (wd >= 200) text("tap to change range", x + wd / 2, by, &fonts::Font0, COL_MUTE, middle_center);
    text("now", gx + gw, by, &fonts::Font0, COL_MUTE, middle_right);
  }
}

// ---------- Rings: up to three values as concentric rings; each value's target sits at 12 o'clock ----------
// A ring fills from 12 o'clock towards the value: clockwise when above the target, anticlockwise when below.
// Half a ring (150 degrees each way) is the value's "range" (editor: Range). Past that the ring turns amber.
static void ringArc(int cx, int cy, int r0, int r1, float a0, float a1, uint32_t color) {
  a0 = fmodf(a0, 360.0f); if (a0 < 0) a0 += 360;
  a1 = fmodf(a1, 360.0f); if (a1 < 0) a1 += 360;
  uint16_t c = C(color);
  if (a0 <= a1) cv.fillArc(cx, cy, r0, r1, a0, a1, c);
  else { cv.fillArc(cx, cy, r0, r1, a0, 360, c); cv.fillArc(cx, cy, r0, r1, 0, a1, c); }
}

static void drawLayRings(int x, int y, int wd, int ht, const layout::Widget& w) {
  static const uint32_t RC[3] = {0x6DBE5A, 0x9B7BD6, 0x2F9ED6};
  int want[3] = {w.src, w.src2 ? w.src2 - 1 : -1, w.src3 ? w.src3 - 1 : -1};
  int pick[3], n = 0;
  for (int k = 0; k < 3; k++) if (want[k] >= 0 && want[k] < uiLay.nSources) pick[n++] = want[k];
  cv.fillRoundRect(x, y, wd, ht, 8, C(COL_CARD));
  if (!n) return;
  bool side = wd >= ht + 60;
  int D = side ? ht - 12 : min(wd - 12, ht * 6 / 10);
  int cx = side ? x + 6 + D / 2 : x + wd / 2, cy = side ? y + ht / 2 : y + 6 + D / 2;
  int R0 = D / 2, hole = R0 * 30 / 100, pitch = (R0 - hole) / n, th = pitch - 3;
  if (th < 3) return;
  for (int i = 0; i < n; i++) {
    int si = pick[i], ro = R0 - i * pitch, ri = ro - th;
    const layout::Source& ls = uiLay.src[si];
    layout::Status stt = layStat[si];
    bool fresh = ss[si].valid && stt != layout::ST_STALE && stt != layout::ST_NODATA;
    cv.fillArc(cx, cy, ri, ro, 0, 360, C(COL_LINE));
    if (!fresh || !ls.hasTarget) continue;
    float v = layout::shownValue(ls, ss[si].raw);
    float span = ls.span > 0 ? ls.span : max(0.05f * fabsf(ls.target), 4.0f * powf(10, -(int)ls.decimals));
    float dev = (v - ls.target) / span;
    bool over = fabsf(dev) > 1.0f;
    float sweep = constrain(dev, -1.0f, 1.0f) * 150.0f;
    uint32_t ac = layout::isAlarm(stt) ? COL_RED : (over ? COL_AMBER : RC[i]);
    if (fabsf(sweep) >= 1) ringArc(cx, cy, ri, ro, sweep >= 0 ? 270 : 270 + sweep, sweep >= 0 ? 270 + sweep : 270, ac);
    float ang = (270 + sweep) * 0.0174533f;
    float rm = (ri + ro) / 2.0f;
    int px = cx + (int)lroundf(rm * cosf(ang)), py = cy + (int)lroundf(rm * sinf(ang));
    RoundAt r(cx);
    cv.fillCircle(px, py, th / 2 + 1, C(0xFFFFFF));
    cv.fillCircle(px, py, max(th / 2 - 1, 1), C(ac));
  }
  cv.fillRect(cx - 1, cy - R0 - 3, 3, R0 - hole + 3, C(COL_INK));   // the target, top dead centre

  int lx = side ? cx + R0 + 14 : x + 10;
  int ly = side ? y + 4 : cy + R0 + 6;
  int rh = ((side ? y + ht - 4 : y + ht - 2) - ly) / n;
  if (rh < 14) return;
  for (int i = 0; i < n; i++) {
    int si = pick[i], ry = ly + i * rh;
    const layout::Source& ls = uiLay.src[si];
    layout::Status stt = layStat[si];
    bool bad = layout::isAlarm(stt), dim = stt == layout::ST_STALE || stt == layout::ST_NODATA;
    uint32_t ink = bad ? COL_RED : (dim ? COL_MUTE : COL_INK);
    char val[16], vu[28];
    layout::formatValue(ls, ss[si].valid, ss[si].raw, val, sizeof val);
    snprintf(vu, sizeof vu, "%s%s%s", val, ls.unit[0] && ls.unit[0] != '%' ? " " : "", ls.unit);
    cv.fillCircle(lx + 4, ry + rh / 2, 4, C(RC[i]));
    if (rh >= 46) {
      text(ls.label, lx + 14, ry + rh * 28 / 100, &fonts::FreeSans9pt7b, COL_MUTE, middle_left);
      text(vu, lx + 14, ry + rh * 68 / 100, &fonts::FreeSansBold12pt7b, ink, middle_left);
      if (ls.hasTarget) { char tg[24]; snprintf(tg, sizeof tg, "target %.*f", ls.decimals, ls.target); text(tg, x + wd - 8, ry + rh * 28 / 100, &fonts::Font0, COL_MUTE, middle_right); }
    } else {
      text(ls.label, lx + 14, ry + rh / 2, &fonts::FreeSans9pt7b, COL_MUTE, middle_left);
      text(vu, x + wd - 8, ry + rh / 2, &fonts::FreeSansBold9pt7b, ink, middle_right);
    }
  }
}

// ---------- saved layout: drawn from the grid, one cell is 40 px wide and 33 px tall (6 rows under the header) ----------
static void drawLayoutHome() {
  const int top = 40;
  const int n = uiLay.nScreens;
  uint32_t nowMs = millis();
  if (layScreen >= n) layScreen = 0;
  if (n > 1 && uiLay.rotateSec && screen == HOME && nowMs - touchAt > 60000 && nowMs - layScreenAt >= uiLay.rotateSec * 1000UL) {
    layScreen = (layScreen + 1) % n; layScreenAt = nowMs;
  }
  if (n > 1) for (int k = 0; k < n && k < layout::MAX_SCREENS; k++) cv.fillCircle(160 - (n - 1) * 8 + k * 16, 33, 3, C(k == layScreen ? COL_ACC : COL_LINE));

  const layout::Screen& scr = uiLay.scr[layScreen];
  constexpr int P = layout::CORE2;
  for (int k = 0; k < scr.n[P]; k++) {
    const layout::Widget& w = scr.w[P][k];
    int x = w.x * layout::CELL_PX + 2, y = top + w.y * 200 / 6 + 2;
    int wd = w.w * layout::CELL_PX - 4, ht = top + (w.y + w.h) * 200 / 6 - y - 2;
    int cx = x + wd / 2, cy = y + ht / 2;
    uint32_t accent = w.color ? w.color : COL_ACC;
    bool hasSrc = layout::widgetNeedsSource(w.type) && w.src >= 0 && w.src < uiLay.nSources;
    const layout::Source* ls = hasSrc ? &uiLay.src[w.src] : nullptr;
    layout::Status stt = hasSrc ? layStat[w.src] : layout::ST_OK;
    bool bad = layout::isAlarm(stt);
    bool dim = stt == layout::ST_STALE || stt == layout::ST_NODATA;
    uint32_t ink = bad ? 0xFFFFFF : (dim ? COL_MUTE : COL_INK);
    uint32_t sub = bad ? 0xFFE3E0 : COL_MUTE;

    if (w.type == layout::W_RINGS) { drawLayRings(x, y, wd, ht, w); continue; }
    if (w.type == layout::W_SPARK && ls) { drawLayGraph(x, y, wd, ht, w); continue; }
    if (w.type == layout::W_NUMBER || w.type == layout::W_SPARK) {
      cv.fillRoundRect(x, y, wd, ht, 8, C(bad ? COL_RED : (dim ? COL_LINE : accent)));
      cv.fillRoundRect(x, y + 4, wd, ht - 4, 8, C(bad ? COL_RED : COL_CARD));
      cv.fillRect(x, y + 4, wd, 8, C(bad ? COL_RED : COL_CARD));
      if (!ls) continue;
      bool big = ht >= 80 && wd >= 120, mid = !big && ht >= 52 && wd >= 90;
      if (ht >= 52) text(ls->label, x + 8, y + 10, &fonts::FreeSans9pt7b, sub, top_left);
      char val[16];
      layout::formatValue(*ls, ss[w.src].valid, ss[w.src].raw, val, sizeof val);
      if (w.type == layout::W_SPARK) { if (ht >= 52) text("graph: coming soon", cx, y + ht - 8, &fonts::Font0, sub, bottom_center); }
      const lgfx::IFont* vf = big ? (const lgfx::IFont*)&fonts::FreeSansBold24pt7b : (mid ? (const lgfx::IFont*)&fonts::FreeSansBold18pt7b : (const lgfx::IFont*)&fonts::FreeSansBold12pt7b);
      drawValue(val, ls->unit, cx, ht >= 52 ? y + ht * 11 / 20 : cy, vf, &fonts::FreeSansBold9pt7b, ink);
      if (ht >= 70) {
        const char* foot = stt == layout::ST_LOW ? "LOW" : (stt == layout::ST_HIGH ? "HIGH" : (stt == layout::ST_ALARM ? "ALARM" : (stt == layout::ST_STALE ? "old reading" : (stt == layout::ST_NODATA ? "no data" : ""))));
        if (foot[0] && w.type != layout::W_SPARK) text(foot, x + 8, y + ht - 6, &fonts::Font2, sub, bottom_left);
      }
    } else if (w.type == layout::W_DOT) {
      cv.fillRoundRect(x, y, wd, ht, 8, C(COL_CARD));
      uint32_t dc = bad ? COL_RED : (dim ? COL_MUTE : 0x1E9E57);
      int r = min(wd, ht) / 3;
      if (wd >= 2 * layout::CELL_PX && ls) { cv.fillCircle(x + 6 + r, cy, r, C(dc)); text(ls->label, x + 12 + 2 * r, cy, &fonts::FreeSans9pt7b, COL_INK, middle_left); }
      else cv.fillCircle(cx, cy, r, C(dc));
    } else if (w.type == layout::W_BAR) {
      cv.fillRoundRect(x, y, wd, ht, 8, C(bad ? COL_RED : COL_CARD));
      if (!ls) continue;
      float f = layout::barFraction(*ls, ss[w.src].valid, ss[w.src].raw);
      if (wd >= 180) {   // wide: a row, name on the left, bar in the middle, value on the right (the container-volume page)
        uint32_t ik = bad ? 0xFFFFFF : (dim ? COL_MUTE : COL_INK);
        text(ls->label, x + 10, cy, &fonts::FreeSansBold9pt7b, ik, middle_left);
        char v[16], vu[28];
        layout::formatValue(*ls, ss[w.src].valid, ss[w.src].raw, v, sizeof v);
        snprintf(vu, sizeof vu, "%s%s%s", v, ls->unit[0] && ls->unit[0] != '%' ? " " : "", ls->unit);
        text(vu, x + wd - 10, cy, ht >= 40 ? (const lgfx::IFont*)&fonts::FreeSansBold18pt7b : (const lgfx::IFont*)&fonts::FreeSansBold12pt7b, ik, middle_right);
        int rbh = min(14, ht / 3), rbx = x + 110, rbw = wd - 200;
        if (rbw >= 30) {
          cv.fillRoundRect(rbx, cy - rbh / 2, rbw, rbh, rbh / 2, C(bad ? 0xF4A9A3 : COL_LINE));
          int rfw = (int)(f * rbw);
          if (rfw > 0 && ss[w.src].valid) cv.fillRoundRect(rbx, cy - rbh / 2, max(rfw, rbh), rbh, rbh / 2, C(bad ? 0xFFFFFF : (f < 0.25f ? COL_AMBER : accent)));
        }
        continue;
      }
      int bh = min(14, ht / 3), bw = wd - 16, by = y + ht - bh - 8;
      if (ht >= 40) text(ls->label, x + 8, y + 6, &fonts::FreeSans9pt7b, sub, top_left);
      else { bh = min(12, ht - 8); by = cy - bh / 2; bw = wd - 16; }
      cv.fillRoundRect(x + 8, by, bw, bh, bh / 2, C(bad ? 0xF4A9A3 : COL_LINE));
      int fw = (int)(f * bw);
      if (fw > 0) cv.fillRoundRect(x + 8, by, max(fw, bh), bh, bh / 2, C(bad ? 0xFFFFFF : (f < 0.25f ? COL_AMBER : accent)));
    } else if (w.type == layout::W_ALARMS) {
      bool any = alarmCount > 0;
      cv.fillRoundRect(x, y, wd, ht, 8, C(any ? COL_RED : COL_CARD));
      char b[24];
      if (any) snprintf(b, sizeof b, "%d alarm%s", alarmCount, alarmCount == 1 ? "" : "s"); else snprintf(b, sizeof b, offlineCount ? "%d offline" : "All OK", offlineCount);
      text(b, cx, cy, &fonts::FreeSansBold12pt7b, any ? 0xFFFFFF : (offlineCount ? COL_AMBER : 0x1E9E57), middle_center);
    } else if (w.type == layout::W_CLOCK) {
      cv.fillRoundRect(x, y, wd, ht, 8, C(COL_CARD));
      drawClock(cx, cy, middle_center, ht >= 60 ? &fonts::FreeSansBold18pt7b : &fonts::FreeSansBold12pt7b, COL_INK);
    } else if (w.type == layout::W_TEXT) {
      cv.fillRoundRect(x, y, wd, ht, 8, C(COL_CARD));
      text(w.text, cx, cy, &fonts::FreeSansBold9pt7b, COL_INK, middle_center);
    }
  }
  if (!scr.n[P]) text("Empty screen. Add tiles at http://<glance-ip>/editor", 160, 140, &fonts::FreeSans9pt7b, COL_MUTE, middle_center);
}

static void drawHome() {
  if (haDashActive()) { drawHaDash(); return; }   // Home Assistant dashboard replaces the home screen
  cv.fillRect(0, 0, 320, 38, C(COL_CARD));
  cv.drawFastHLine(0, 38, 320, C(COL_LINE));
  drawHamburger(12, 12, COL_INK);
  drawBell(62, 18, alarmCount ? COL_RED : COL_INK);
  if (alarmCount || offlineCount) {
    int n = alarmCount ? alarmCount : offlineCount;
    char b[4]; snprintf(b, sizeof b, "%d", min(n, 9));
    cv.fillCircle(73, 9, 8, C(alarmCount ? COL_RED : COL_AMBER));
    text(b, 73, 9, &fonts::Font2, 0xFFFFFF, middle_center);
  }
  if (!staUp) text(apActive ? "Setup hotspot on" : "No Wi-Fi", 160, 19, &fonts::FreeSansBold9pt7b, COL_RED, middle_center);
  drawClock(310, 19, middle_right, &fonts::FreeSansBold12pt7b, COL_INK);
  if (uiLayActive && uiLay.nScreens) { drawLayoutHome(); return; }
  if (doserCount) {                                   // page dots
    for (int k = 0; k < 2; k++) cv.fillCircle(152 + k * 16, 33, 3, C(k == homePage ? COL_ACC : COL_LINE));
  }
  if (homePage == 1 && doserCount) { drawDoserPage(); return; }

  uint32_t now = millis();
  for (int t = 0; t < 2; t++) {                      // page 1: temperature and pH tiles on top
    const TileCfg& c = sc.tile[t];
    int x = TILE_X[t], y = TILE_Y[t];
    bool alarm = tileAlarm[t];
    bool offline = devOffline[c.device];
    uint32_t bg = alarm ? COL_RED : COL_CARD;
    uint32_t ink = alarm ? 0xFFFFFF : (offline ? COL_MUTE : COL_INK);
    uint32_t sub = alarm ? 0xFFE3E0 : COL_MUTE;

    cv.fillRoundRect(x, y, TW, TH, 10, C(alarm ? COL_RED : (offline ? COL_LINE : c.color)));
    cv.fillRoundRect(x, y + 5, TW, TH - 5, 10, C(bg));
    cv.fillRect(x, y + 5, TW, 10, C(bg));

    text(c.label, x + 10, y + 11, &fonts::FreeSans9pt7b, sub, top_left);
    char val[16]; fmtValue(val, sizeof val, t);
    drawValue(val, tileSpec(c).unit, x + TW / 2, y + 52, &fonts::FreeSansBold24pt7b, &fonts::FreeSansBold9pt7b, ink);

    char foot[32];
    const DevState& d = sd[c.device];
    if (!devUsed(sc.dev[c.device])) strlcpy(foot, sc.dev[c.device].host[0] ? "controller disabled" : "set up on the setup page", sizeof foot);
    else if (offline) strlcpy(foot, "offline", sizeof foot);
    else if (!st[t].valid) strlcpy(foot, d.status, sizeof foot);
    else if (alarm && c.alarmMask && ((uint32_t)d.alarm & c.alarmMask)) strlcpy(foot, "CONTROLLER ALARM", sizeof foot);
    else if (alarm) strlcpy(foot, isPumpPreset(c.preset) ? "LOW" : "OUT OF RANGE", sizeof foot);
    else foot[0] = 0;
    if (foot[0]) text(foot, x + 10, y + TH - 7, &fonts::Font2, sub, bottom_left);
  }
  (void)now;
  drawHomeGraph();
}

// ---------- doser page: every shown pump, percent full ----------
// Lists the shown pumps of every enabled doser, up to six rows.
static void drawDoserPage() {
  constexpr int MAXROWS = 6;
  int rowDev[MAXROWS], rowPump[MAXROWS], n = 0;
  for (int i = 0; i < MAX_DEVICES && n < MAXROWS; i++) {
    if (!devUsed(sc.dev[i]) || sc.dev[i].type != DEV_DOSER) continue;
    for (int p = 0; p < NUM_PUMPS && n < MAXROWS; p++) if (sc.dev[i].pump[p].show) { rowDev[n] = i; rowPump[n] = p; n++; }
  }
  uint32_t now = millis();
  if (!n) { text("No pumps selected on the setup page", 160, 140, &fonts::FreeSans9pt7b, COL_MUTE, middle_center); return; }
  int h = min(64, 192 / n), y0 = 44;
  for (int k = 0; k < n; k++) {
    int i = rowDev[k], p = rowPump[k], y = y0 + k * h;
    const PumpCfg& pc = sc.dev[i].pump[p];
    const PumpState& ps = sp[i][p];
    bool offline = devOffline[i];
    bool fresh = ps.valid && now - ps.at < staleMs;
    bool low = pumpLow[i][p];
    cv.fillRoundRect(6, y, 308, h - 4, 8, C(low ? COL_RED : COL_CARD));
    uint32_t ink = low ? 0xFFFFFF : (offline || !fresh ? COL_MUTE : COL_INK);
    int cy = y + (h - 4) / 2;
    text(pc.name, 16, cy, &fonts::FreeSansBold9pt7b, ink, middle_left);
    char v[16];
    if (!fresh) strlcpy(v, "--", sizeof v);
    else if (pc.capML) snprintf(v, sizeof v, "%d%%", (int)(ps.ml * 100LL / pc.capML));
    else if (ps.ml >= 10000) snprintf(v, sizeof v, "%.1f L", ps.ml / 1000.0f);
    else snprintf(v, sizeof v, "%d mL", (int)ps.ml);
    text(v, 304, cy, h >= 40 ? &fonts::FreeSansBold18pt7b : &fonts::FreeSansBold12pt7b, ink, middle_right);
    // bar
    if (pc.capML) {
      int bx = 130, bw = 100, bh = min(14, h / 3);
      cv.fillRoundRect(bx, cy - bh / 2, bw, bh, bh / 2, C(low ? 0xF4A9A3 : COL_LINE));
      if (fresh) {
        int f = constrain((int)(ps.ml * (int64_t)bw / pc.capML), 0, bw);
        if (f > 0) cv.fillRoundRect(bx, cy - bh / 2, max(f, bh), bh, bh / 2, C(low ? 0xFFFFFF : (f * 100 / bw < 25 ? COL_AMBER : COL_ACC)));
      }
    }
  }
}

// ---------- detail ----------
static void drawDetail() {
  int t = detailTile;
  const TileCfg& c = sc.tile[t];
  TileSpec s = tileSpec(c);
  cv.fillRect(0, 0, 320, 38, C(COL_CARD));
  cv.drawFastHLine(0, 38, 320, C(COL_LINE));
  drawBack(12, 9, COL_INK);
  text(c.label, 34, 19, &fonts::FreeSansBold12pt7b, COL_INK, middle_left);
  char val[16]; fmtValue(val, sizeof val, t);
  drawValue(val, s.unit, 262, 19, &fonts::FreeSansBold12pt7b, &fonts::FreeSans9pt7b, tileAlarm[t] ? COL_RED : COL_INK);

  // range chips
  for (int r = 0; r < NRANGE; r++) {
    int x = 8 + r * 50;
    bool sel = r == detailRange;
    cv.fillRoundRect(x, 46, 44, 24, 12, C(sel ? COL_ACC : COL_CARD));
    if (!sel) cv.drawRoundRect(x, 46, 44, 24, 12, C(COL_LINE));
    text(RANGE_TXT[r], x + 22, 58, &fonts::FreeSansBold9pt7b, sel ? 0xFFFFFF : COL_INK, middle_center);
  }

  // gather the whole window (oldest → newest)
  float* buf = gbuf;
  int n = gatherRange(t, detailRange, buf), want = n;
  float lo = INFINITY, hi = -INFINITY, sum = 0; int cnt = 0;
  for (int k = 0; k < n; k++) if (!isnan(buf[k])) { lo = min(lo, buf[k]); hi = max(hi, buf[k]); sum += buf[k]; cnt++; }

  const int gx = 44, gy = 92, gw = 268, gh = 124;
  cv.fillRoundRect(4, 74, 312, 162, 8, C(COL_CARD));
  if (cnt) {
    char st1[48];
    snprintf(st1, sizeof st1, "lo %.*f   hi %.*f   avg %.*f", s.decimals, lo, s.decimals, hi, s.decimals, sum / cnt);
    text(st1, 308, 82, &fonts::Font2, COL_MUTE, middle_right);
  }
  if (cnt < 2) {
    text("Collecting history", 160, 140, &fonts::FreeSansBold9pt7b, COL_MUTE, middle_center);
    text("One point a minute, saved through power cuts.", 160, 164, &fonts::Font2, COL_MUTE, middle_center);
    return;
  }

  float ylo = lo, yhi = hi;
  bool pumpTile = isPumpPreset(c.preset);
  if (c.useLimits) { ylo = min(ylo, c.low); if (!pumpTile) yhi = max(yhi, c.high); }
  float minSpan = 5.0f * powf(10, -(int)s.decimals);
  if (yhi - ylo < minSpan) { float m = (yhi + ylo) / 2; ylo = m - minSpan / 2; yhi = m + minSpan / 2; }
  float pad = (yhi - ylo) * 0.1f; ylo -= pad; yhi += pad;
  auto Y = [&](float v) { return gy + gh - (v - ylo) / (yhi - ylo) * gh; };

  for (int k = 0; k <= 4; k++) {
    int yy = gy + k * gh / 4;
    cv.drawFastHLine(gx, yy, gw, C(0xEEF0F3));
    char lbl[12]; snprintf(lbl, sizeof lbl, "%.*f", s.decimals, yhi - (yhi - ylo) * k / 4);
    text(lbl, gx - 4, yy, &fonts::Font0, COL_MUTE, middle_right);
  }
  char sl[12]; snprintf(sl, sizeof sl, "-%s", RANGE_TXT[detailRange]);
  text(sl, gx, gy + gh + 4, &fonts::Font0, COL_MUTE, top_left);
  text("now", gx + gw, gy + gh + 4, &fonts::Font0, COL_MUTE, top_right);

  if (c.useLimits) {
    for (float lim : {c.low, c.high}) {
      if (pumpTile && lim == c.high) continue;
      int yy = (int)Y(lim);
      for (int x = gx; x < gx + gw; x += 8) cv.drawFastHLine(x, yy, 4, C(COL_RED));
    }
  }

  // average samples into columns across the full range width; data fills from the right
  float prevX = NAN, prevY = NAN;
  uint16_t lineCol = C(tileAlarm[t] ? COL_RED : c.color);
  int offset = 0;
  for (int col = 0; col < gw; col++) {
    int a = col * want / gw - offset, b = (col + 1) * want / gw - offset;
    if (b <= 0) continue;
    a = max(a, 0); b = min(max(b, a + 1), n);
    float acc = 0; int m = 0;
    for (int k = a; k < b; k++) if (!isnan(buf[k])) { acc += buf[k]; m++; }
    if (!m) { prevX = NAN; continue; }
    float px = gx + col, py = Y(acc / m);
    if (!isnan(prevX)) cv.drawWideLine(prevX, prevY, px, py, 1.2f, lineCol);
    else cv.fillCircle(px, py, 1, lineCol);
    prevX = px; prevY = py;
  }
}

// ---------- menu / lists ----------
const char* MENU_ITEMS[] = {"Alarms", "Display settings", "Alarm settings", "Network & setup", "About"};
constexpr int MENU_N = 5, MENU_H = 38;

static void drawRow(int y, const char* left, const char* right, uint32_t rightCol = COL_MUTE, int h = 32) {
  cv.drawFastHLine(12, y + h - 1, 296, C(COL_LINE));
  text(left, 14, y + h / 2, &fonts::FreeSans9pt7b, COL_INK, middle_left);
  if (right) text(right, 306, y + h / 2, &fonts::FreeSansBold9pt7b, rightCol, middle_right);
}

static void drawMenu() {
  drawTitleBar("Menu", true);
  for (int k = 0; k < MENU_N; k++) {
    int y = 44 + k * MENU_H, cy = y + (MENU_H - 4) / 2;
    cv.fillRoundRect(8, y, 304, MENU_H - 4, 8, C(COL_CARD));
    text(MENU_ITEMS[k], 22, cy, &fonts::FreeSansBold12pt7b, COL_INK, middle_left);
    if (k == 0 && (alarmCount || offlineCount)) {
      char b[8]; snprintf(b, sizeof b, "%d", alarmCount + offlineCount);
      cv.fillCircle(280, cy, 11, C(alarmCount ? COL_RED : COL_AMBER));
      text(b, 280, cy, &fonts::FreeSansBold9pt7b, 0xFFFFFF, middle_center);
    } else {
      cv.drawWideLine(282, cy - 7, 289, cy, 1.4f, C(COL_MUTE));
      cv.drawWideLine(289, cy, 282, cy + 7, 1.4f, C(COL_MUTE));
    }
  }
}

static void drawAlarms() {
  drawTitleBar("Alarms", true);
  cv.fillRoundRect(8, 44, 304, 190, 8, C(COL_CARD));
  if (!alarmCount && !offlineCount) {
    text("No active alarms", 160, 130, &fonts::FreeSansBold12pt7b, COL_MUTE, middle_center);
    return;
  }
  for (int k = 0; k < alarmCount + offlineCount && k < 6; k++) {
    int y = 50 + k * 30;
    cv.fillCircle(24, y + 14, 6, C(alarms[k].offline ? COL_AMBER : COL_RED));
    text(alarms[k].text, 40, y + 14, &fonts::FreeSans9pt7b, COL_INK, middle_left);
  }
  text("Alarms clear when the controller clears them.", 160, 226, &fonts::Font2, COL_MUTE, bottom_center);
}

const char* BRIGHT_TXT[] = {"25%", "50%", "75%", "100%"};
#ifdef BOARD_E32R35T
constexpr bool GLOW_HAS_LEVEL = false, HAS_BEEP = false;   // its LED is only on or off, and the speaker is not used
#else
constexpr bool GLOW_HAS_LEVEL = true, HAS_BEEP = true;
#endif
const char* GLOW_TXT[] = {"Low", "Medium", "High"};

constexpr int SET_ROW_H = 32, SET_ROWS = 6, SET2_ROW_H = 32, SET2_ROWS = 4;
static const uint8_t ROTATE_STEPS[] = {0, 5, 10, 15, 30, 60};   // tap cycles: Off, 5, 10, 15, 30, 60 s

static const char* NIGHT_TXT[] = {"Off", "Dim", "Screen off"};
static const uint8_t NIGHT_HOURS[][2] = {{21, 6}, {21, 7}, {22, 6}, {22, 7}, {23, 6}, {23, 7}, {0, 7}};   // tap cycles these

static uint32_t delArmedUntil = 0, deletedAt = 0;   // two-tap confirm for Delete history

static void drawSettings() {
  drawTitleBar("Display", true);
  cv.fillRoundRect(8, 42, 304, 196, 8, C(COL_CARD));
  const int H = SET_ROW_H;
  char rot[12];
  if (sc.rotateSec) snprintf(rot, sizeof rot, "Every %ds", sc.rotateSec); else strlcpy(rot, "Off", sizeof rot);
  char hrs[16]; snprintf(hrs, sizeof hrs, "%02d:00-%02d:00", sc.nightStart, sc.nightEnd);
  drawRow(44 + 0 * H, "Screen brightness", BRIGHT_TXT[sc.brightness], COL_ACC, H);
  drawRow(44 + 1 * H, "Page change", rot, COL_ACC, H);
  drawRow(44 + 2 * H, "Clock", sc.clock24 ? "24-hour" : "12-hour", COL_ACC, H);
  drawRow(44 + 3 * H, "Night mode", NIGHT_TXT[sc.nightMode], COL_ACC, H);
  drawRow(44 + 4 * H, "Night hours", hrs, COL_ACC, H);
  bool armed = (int32_t)(delArmedUntil - millis()) > 0;
  bool done = deletedAt && millis() - deletedAt < 3000;
  drawRow(44 + 5 * H, "Delete history", done ? "Deleted" : armed ? "Tap again to delete" : "Tap twice", armed ? COL_RED : COL_ACC, H);
}

static void drawSettings2() {
  drawTitleBar("Alarm settings", true);
  cv.fillRoundRect(8, 42, 304, 4 * SET2_ROW_H + 4, 8, C(COL_CARD));
  const int H = SET2_ROW_H;
  drawRow(44 + 0 * H, "Red glow on alarm", sc.glowAlarm ? "On" : "Off", COL_ACC, H);
  drawRow(44 + 1 * H, "Amber glow when offline", sc.glowOffline ? "On" : "Off", COL_ACC, H);
  drawRow(44 + 2 * H, "Glow brightness", GLOW_HAS_LEVEL ? GLOW_TXT[sc.glowLevel] : "Not on this board", GLOW_HAS_LEVEL ? COL_ACC : COL_MUTE, H);
  drawRow(44 + 3 * H, "Beep on new alarm", HAS_BEEP ? (sc.beep ? "On" : "Off") : "Not on this board", HAS_BEEP ? COL_ACC : COL_MUTE, H);
  text("Pump sizes and low % are on the setup page.", 160, 222, &fonts::Font2, COL_MUTE, middle_center);
}

static void drawNetwork() {
  drawTitleBar("Network & setup", true);
  cv.fillRoundRect(8, 42, 304, 150, 8, C(COL_CARD));
  char b[48];
  if (staUp) snprintf(b, sizeof b, "%s  (%d dBm)", sc.ssid, staRssi); else strlcpy(b, sc.ssid[0] ? "not connected" : "not set", sizeof b);
  drawRow(44, "Wi-Fi", b, staUp ? COL_INK : COL_RED);
  snprintf(b, sizeof b, "http://%s/", staUp ? ipText : "-");
  drawRow(76, "Setup page", b, COL_ACC);
  // controllers: rows shrink to fit up to six in the space above the hotspot button
  int idx[MAX_DEVICES], n = 0;
  for (int i = 0; i < MAX_DEVICES; i++) if (sc.dev[i].host[0]) idx[n++] = i;
  if (!n) text("No controllers yet: add them on the setup page", 160, 150, &fonts::Font2, COL_MUTE, middle_center);
  int h = n <= 2 ? 32 : (n <= 4 ? 22 : 15);
  const lgfx::IFont* f = h >= 32 ? (const lgfx::IFont*)&fonts::FreeSans9pt7b : (const lgfx::IFont*)&fonts::Font2;
  if (h < 22) f = &fonts::Font0;
  for (int k = 0; k < n; k++) {
    int i = idx[k], y = 108 + k * h;
    const DevState& d = sd[i];
    bool online = d.everReplied && millis() - d.lastReply < staleMs;
    if (!sc.dev[i].enabled) snprintf(b, sizeof b, "%s  disabled", sc.dev[i].host);
    else if (online && sc.dev[i].type == DEV_DOSER) snprintf(b, sizeof b, "%s  doser ok", sc.dev[i].host);
    else if (online) snprintf(b, sizeof b, "%s  fw %d.%02d", sc.dev[i].host, d.firmware / 100, d.firmware % 100);
    else snprintf(b, sizeof b, "%s  %s", sc.dev[i].host, d.status);
    cv.drawFastHLine(12, y + h - 1, 296, C(COL_LINE));
    text(sc.dev[i].name, 14, y + h / 2, f, COL_INK, middle_left);
    text(b, 306, y + h / 2, f, online || !sc.dev[i].enabled ? COL_INK : COL_AMBER, middle_right);
  }
  bool on = apActive;
  cv.fillRoundRect(8, 198, 304, 36, 8, C(on ? COL_CARD : COL_ACC));
  if (on) { snprintf(b, sizeof b, "Hotspot %s  192.168.8.1", apName); text(b, 160, 216, &fonts::FreeSansBold9pt7b, COL_ACC, middle_center); }
  else text("Start setup hotspot", 160, 216, &fonts::FreeSansBold9pt7b, 0xFFFFFF, middle_center);
}

static void drawAbout() {
  drawTitleBar("About", true);
  cv.fillRoundRect(8, 44, 304, 190, 8, C(COL_CARD));
  char b[64]; snprintf(b, sizeof b, "Sentinel Glance v%s", FW_VERSION);
  text(b, 20, 56, &fonts::FreeSansBold12pt7b, COL_INK, top_left);
  text("Reads GHL ProfiLux controllers and", 20, 90, &fonts::FreeSans9pt7b, COL_INK, top_left);
  text("dosers over Wi-Fi. Read-only: it never", 20, 112, &fonts::FreeSans9pt7b, COL_INK, top_left);
  text("writes settings to a controller.", 20, 134, &fonts::FreeSans9pt7b, COL_INK, top_left);
  { Lock l;
    if (otaProgress >= 0) snprintf(b, sizeof b, "Updating: %d%%", otaProgress);
    else if (otaLatest[0] && versionNewer(otaLatest, FW_VERSION)) snprintf(b, sizeof b, "Update %s available on the setup page", otaLatest);
    else strlcpy(b, otaStatus, sizeof b); }
  if (b[0]) text(b, 20, 160, &fonts::Font2, COL_ACC, top_left);
  text("TelegrahamTested", 20, 180, &fonts::FreeSansBold9pt7b, COL_ACC, top_left);
#if !defined(BOARD_AITRIP) && !defined(BOARD_EINK) && !defined(BOARD_E32R35T)   // these modules have no battery gauge
  snprintf(b, sizeof b, "Battery %d%%  %s", M5.Power.getBatteryLevel(), M5.Power.isCharging() ? "charging" : "");
  text(b, 20, 204, &fonts::Font2, COL_MUTE, top_left);
#endif
}

static void drawSetup() {
  cv.fillScreen(C(COL_BG));
  text("Sentinel Glance setup", 160, 30, &fonts::FreeSansBold12pt7b, COL_INK, middle_center);
  cv.fillRoundRect(12, 54, 296, 150, 10, C(COL_CARD));
  text("1. On your phone or Mac, join Wi-Fi", 24, 70, &fonts::FreeSans9pt7b, COL_INK, top_left);
  text(apName, 160, 102, &fonts::FreeSansBold12pt7b, COL_ACC, middle_center);
  text("2. Open this address in a browser", 24, 124, &fonts::FreeSans9pt7b, COL_INK, top_left);
  text("192.168.8.1", 160, 158, &fonts::FreeSansBold12pt7b, COL_ACC, middle_center);
  text("3. Pick your network and save", 24, 178, &fonts::FreeSans9pt7b, COL_INK, top_left);
}

#ifdef BOARD_E32R35T
// Resistive touch: four taps the first time, and again after holding a finger still for 5 seconds.
static void drawTouchSetup() {
  bool again = M5.Touch.calRetry && M5.Touch.calStep == 0;
  text("Touch setup", 160, 62, &fonts::FreeSansBold12pt7b, COL_INK, middle_center);
  text(again ? "That didn't line up. Try again." : "Tap the center of each target.", 160, 88, &fonts::FreeSans9pt7b, again ? COL_RED : COL_MUTE, middle_center);
  char b[12]; snprintf(b, sizeof b, "%d of 4", M5.Touch.calStep + 1);
  text(b, 160, 158, &fonts::FreeSans9pt7b, COL_MUTE, middle_center);
  int x = E35Touch::TARGET_X[M5.Touch.calStep & 3], y = E35Touch::TARGET_Y[M5.Touch.calStep & 3];
  RoundAt r(x);
  cv.fillCircle(x, y, 14, C(COL_ACC));
  cv.fillCircle(x, y, 11, C(COL_CARD));
  cv.fillCircle(x, y, 3, C(COL_RED));
}
static void drawTouchHint() {
  cv.fillRect(0, 214, 320, 26, C(COL_ACC));
  text("Tap anywhere to set up touch", 160, 227, &fonts::FreeSansBold9pt7b, 0xFFFFFF, middle_center);
}
#endif

// ---------- input ----------
static void applySetting2(int row) {
  Lock l;
  switch (row) {
    case 0: cfg.glowAlarm = !cfg.glowAlarm; break;
    case 1: cfg.glowOffline = !cfg.glowOffline; break;
    case 2: cfg.glowLevel = (cfg.glowLevel + 1) % 3; break;
    case 3: cfg.beep = !cfg.beep; break;
  }
  saveConfig(cfg);
}

static void applySetting(int row) {
  Lock l;
  switch (row) {
    case 0: cfg.brightness = (cfg.brightness + 1) % 4; break;
    case 1: {
      int k = 0, n = sizeof ROTATE_STEPS;
      while (k < n && ROTATE_STEPS[k] <= cfg.rotateSec) k++;   // next step above the current value
      cfg.rotateSec = ROTATE_STEPS[k % n];
      pageAt = millis();
    } break;
    case 2: cfg.clock24 = !cfg.clock24; break;
    case 3: cfg.nightMode = (cfg.nightMode + 1) % 3; break;
    case 5:
      if ((int32_t)(delArmedUntil - millis()) > 0) { histDeleteReq = true; delArmedUntil = 0; deletedAt = millis(); }
      else delArmedUntil = millis() + 4000;
      return;   // nothing to save
    case 4: {
      int n = sizeof NIGHT_HOURS / sizeof NIGHT_HOURS[0], k = 0;
      while (k < n && !(NIGHT_HOURS[k][0] == cfg.nightStart && NIGHT_HOURS[k][1] == cfg.nightEnd)) k++;
      k = (k + 1) % n;   // a custom pair from the setup page restarts the list
      cfg.nightStart = NIGHT_HOURS[k][0]; cfg.nightEnd = NIGHT_HOURS[k][1];
    } break;
  }
  saveConfig(cfg);
}

static void tap(int x, int y) {
  if (y >= 240) return;   // the Core2's touch-button strip is handled as BtnA/B/C
  bool backHit = x < 40 && y < 38;
  switch (screen) {
    case HOME:
#ifdef BOARD_E32R35T
      if (haDashActive()) { if (y < 38) screen = MENU; else haPage ^= 1; break; }   // no buttons: tap the top bar for the menu, anywhere else for the other page
#else
      if (haDashActive()) break;   // the dashboard is driven by the three buttons and swipes
#endif
      if (uiLayActive && uiLay.nScreens) {
        if (y < 38 && x < 44) screen = MENU;
        else if (y < 38 && x < 96) { alarmsFrom = HOME; screen = ALARMS; }
        else {
          bool onGraph = false;   // a tap on a Graph tile changes its time range; anywhere else moves to the next screen
          const layout::Screen& scr = uiLay.scr[layScreen < uiLay.nScreens ? layScreen : 0];
          for (int k = 0; k < scr.n[layout::CORE2]; k++) {
            const layout::Widget& w = scr.w[layout::CORE2][k];
            int wx = w.x * layout::CELL_PX, wy = 40 + w.y * 200 / 6, ww = w.w * layout::CELL_PX, wh = 40 + (w.y + w.h) * 200 / 6 - wy;
            if (w.type == layout::W_SPARK && x >= wx && x < wx + ww && y >= wy && y < wy + wh) { homeRange = (homeRange + 1) % NRANGE; onGraph = true; break; }
          }
          if (!onGraph && uiLay.nScreens > 1) { layScreen = (layScreen + 1) % uiLay.nScreens; layScreenAt = millis(); }
        }
        break;
      }
      if (y < 38 && x < 44) screen = MENU;
      else if (y < 38 && x < 96) { alarmsFrom = HOME; screen = ALARMS; }
      else if (y < 38 && x > 130 && x < 190 && doserCount) { homePage ^= 1; pageAt = millis(); }   // page dots
      else if (homePage == 1) { homePage = 0; pageAt = millis(); }                                    // tap the doser page → tiles
      else if (y >= 142) homeRange = (homeRange + 1) % NRANGE;                                       // graph: 1 h / 6 h / 24 h
      else for (int t = 0; t < 2; t++)
        if (x >= TILE_X[t] && x < TILE_X[t] + TW && y >= TILE_Y[t] && y < TILE_Y[t] + TH) { detailTile = t; screen = DETAIL; }
      break;
    case DETAIL:
      if (backHit) screen = HOME;
      else if (y >= 42 && y < 74) detailRange = constrain((x - 8) / 50, 0, NRANGE - 1);
      break;
    case MENU:
      if (backHit) screen = HOME;
      else if (y >= 44 && y < 44 + MENU_N * MENU_H) { const Screen to[] = {ALARMS, SETTINGS, SETTINGS2, NETWORK, ABOUT}; screen = to[(y - 44) / MENU_H]; alarmsFrom = MENU; }
      break;
    case SETTINGS:
      if (backHit) screen = MENU;
      else if (y >= 44 && y < 44 + SET_ROWS * SET_ROW_H) applySetting((y - 44) / SET_ROW_H);
      break;
    case NETWORK:
      if (backHit) screen = MENU;
      else if (y >= 198 && !apActive) apRequest = true;
      break;
    case SETTINGS2:
      if (backHit) screen = MENU;
      else if (y >= 44 && y < 44 + SET2_ROWS * SET2_ROW_H) applySetting2((y - 44) / SET2_ROW_H);
      break;
    case ALARMS: case ABOUT:
      if (backHit) screen = (screen == ALARMS ? alarmsFrom : MENU);
      break;
    case SETUP: break;
  }
}

// ---------- glow ----------
#ifdef BOARD_E32R35T   // the LED on the board: blinks red on an alarm, amber when a controller stops answering
static void updateGlow() {
  if (alarmCount && sc.glowAlarm) M5.led((millis() / 800) % 2 == 0, false);
  else M5.led(offlineCount && sc.glowOffline, offlineCount && sc.glowOffline);
}
#else
static void updateGlow() {
  static uint32_t lastColor = 0xFFFFFFFF;
  int pin = glowGpio(sc.glowPort), count = sc.glowCount;
  if (pin != glowPinNow || count != glowCountNow) {    // output changed on the setup page
    if (glowPinNow >= 0) { glow.clear(); glow.show(); }
    glow.setPin(pin); glow.updateLength(count); glow.begin();
    glow.clear(); glow.show();
    glowPinNow = pin; glowCountNow = count; lastColor = 0xFFFFFFFF;
  }
  const uint8_t maxB[] = {40, 110, 255};
  uint8_t m = maxB[sc.glowLevel];
  uint32_t c = 0;
  if (alarmCount && sc.glowAlarm) {
    float ph = (sinf(millis() / 1000.0f * 2 * PI / 1.6f) + 1) / 2;   // 1.6 s breathing pulse
    uint8_t r = (uint8_t)(m * (0.2f + 0.8f * ph));
    c = glow.Color(r, 0, 0);
  } else if (offlineCount && sc.glowOffline) {
    c = glow.Color(m * 2 / 3, m / 4, 0);
  }
  if (c == lastColor) return;
  lastColor = c;
  for (int i = 0; i < glowCountNow; i++) glow.setPixelColor(i, c);
  glow.show();
}
#endif
