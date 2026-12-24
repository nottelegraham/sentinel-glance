// Sentinel Glance: E-Ink dashboard for the CrowPanel ESP32-S3 4.2" (400 x 300, black and white).
// Included once by main.cpp for BOARD_EINK. Same two Home Assistant pages as the Core2, drawn natively in black
// and white, plus a settings page. The roller on the side: up = settings, down = page 2, push = home.
// Refresh plan: the screen is redrawn at most once a minute (partial refresh, only when something changed);
// a full clean refresh happens on every page change and at least every 15 minutes.
#pragma once
#include "eink_panel.h"
#include <esp_sleep.h>

constexpr uint32_t EK_BLK = 0x000000, EK_WHT = 0xFFFFFF;
constexpr int EK_W = 400, EK_H = 300;
constexpr int EK_PIN_UP = 6, EK_PIN_DOWN = 4, EK_PIN_PUSH = 5;   // roller: up, down, push (active low)
bool ekSettings = false;
static int ekPg = 0;   // 0 = page 1, 1 = page 2 (doser), 2 = page 3 (Quanta)
volatile bool ekForce = false;
static bool ekFresh = false;   // did the last render have live Home Assistant data

static void ekDots(int n, int cur, int cx, int y) {   // page dots: filled = this page
  int x0 = cx - (n - 1) * 8;
  for (int k = 0; k < n; k++) {
    if (k == cur) cv.fillCircle(x0 + k * 16, y, 4, C(EK_BLK));
    else { cv.fillCircle(x0 + k * 16, y, 4, C(EK_BLK)); cv.fillCircle(x0 + k * 16, y, 2, C(EK_WHT)); }
  }
}

static void ekHeader(const hadash::Values& v, bool fresh) {
  const lgfx::IFont* BF = &fonts::FreeSansBold12pt7b;
  char ck[16] = "--:--", dt[40] = "";
  if (timeValid()) {
    time_t t = time(nullptr); tm lt; localtime_r(&t, &lt);
    if (sc.clock24) strftime(ck, sizeof ck, "%H:%M", &lt);
    else { int h = lt.tm_hour % 12; if (!h) h = 12; snprintf(ck, sizeof ck, "%d:%02d %s", h, lt.tm_min, lt.tm_hour < 12 ? "AM" : "PM"); }
    strftime(dt, sizeof dt, "%a %b %d", &lt);
  }
  text(ck, 8, 20, BF, EK_BLK, middle_left);
  cv.setFont(BF); int wClk = cv.textWidth(ck);
  // status pill on the right
  const char* pill = "Reef normal"; bool solid = false; char pb[16];
  if (alarmCount) { snprintf(pb, sizeof pb, "%d alarm%s", alarmCount, alarmCount == 1 ? "" : "s"); pill = pb; solid = true; }
  else if (!fresh) pill = "HA offline";
  const int PX = 288, PW = 104;
  if (solid) cv.fillRoundRect(PX, 6, PW, 28, 14, C(EK_BLK));
  else { cv.fillRoundRect(PX, 6, PW, 28, 14, C(EK_BLK)); cv.fillRoundRect(PX + 2, 8, PW - 4, 24, 12, C(EK_WHT)); }
  fitText(pill, PX + PW / 2, 20, PW - 12, solid ? EK_WHT : EK_BLK, middle_center, true);
  // date and weather in between
  char w[48]; int x = 8 + wClk + 16, room = PX - 8 - x;
  snprintf(w, sizeof w, "%s", dt);
  if (fresh && !isnan(v.wxTemp)) {
    char wl[16], full[48]; hadash::weatherLabel(v.wx, wl, sizeof wl);
    snprintf(full, sizeof full, "%s   %d F %s", dt, (int)lroundf(v.wxTemp), wl);
    cv.setFont(&fonts::FreeSans9pt7b);
    if (cv.textWidth(full) <= room) snprintf(w, sizeof w, "%s", full);
    else snprintf(w, sizeof w, "%s   %d F", dt, (int)lroundf(v.wxTemp));
  }
  fitText(w, x, 20, room, EK_BLK, middle_left, true);
  cv.drawFastHLine(0, 39, EK_W, C(EK_BLK));
}

static void ekRing(int cx, const char* name, float v, float lo, float hi, float tgt, bool hasTgt,
                   const char* valTxt, const char* rangeTxt, bool fresh) {
  fitText(name, cx, 56, 92, EK_BLK, middle_center, true);
  const int cy = 104, ro = 36, ri = 27;
  ringArc(cx, cy, ro - 2, ro, 135, 45, EK_BLK);                 // thin track, 270 degrees, opening at the bottom
  float f = fresh ? hadash::ringFrac(v, lo, hi) : 0;
  if (f > 0.01f) ringArc(cx, cy, ri, ro, 135, 135 + 270 * f, EK_BLK);   // thick value arc
  if (hasTgt) {                                                 // target: tick outside, white notch through the arc
    float a = (135 + 270 * hadash::ringFrac(tgt, lo, hi)) * 0.0174533f;
    float c = cosf(a), s = sinf(a);
    cv.drawWideLine(cx + c * (ro + 2), cy + s * (ro + 2), cx + c * (ro + 8), cy + s * (ro + 8), 2.0f, C(EK_BLK));
    cv.drawWideLine(cx + c * (ri - 1), cy + s * (ri - 1), cx + c * (ro + 1), cy + s * (ro + 1), 1.5f, C(EK_WHT));
  }
  text(fresh ? valTxt : "--", cx, cy, &fonts::FreeSansBold9pt7b, EK_BLK, middle_center);
  fitText(rangeTxt, cx, 150, 94, EK_BLK, middle_center, true);
}

static void ekTile(int cx, const char* name, const char* big, const char* unit, const char* sub, bool fresh) {
  fitText(name, cx, 180, 124, EK_BLK, middle_center, true);
  if (fresh) drawValue(big, unit, cx, 216, &fonts::FreeSansBold18pt7b, &fonts::FreeSans9pt7b, EK_BLK);
  else text("--", cx, 216, &fonts::FreeSansBold18pt7b, EK_BLK, middle_center);
  fitText(sub, cx, 252, 124, EK_BLK, middle_center, true);
}

static void ekPage1(const hadash::Values& v, bool fresh) {
  ekHeader(v, fresh);
  char val[24], rng[24];
  const int cx[4] = {50, 150, 250, 350};
  snprintf(val, sizeof val, "%.1f", v.tank); ekRing(cx[0], "Temp", v.tank, 74, 80, 77, true, val, "74-80 F", fresh && !isnan(v.tank));
  snprintf(val, sizeof val, "%.2f", v.ph); ekRing(cx[1], "pH", v.ph, 7.8f, 8.6f, 0, false, val, "7.8-8.6", fresh && !isnan(v.ph));
  snprintf(val, sizeof val, "%.2f", v.alk); ekRing(cx[2], "Alk", v.alk, 6, 9, 7.5f, true, val, "6-9 dKH", fresh && !isnan(v.alk));
  snprintf(val, sizeof val, "%d", (int)lroundf(v.stripW));
  snprintf(rng, sizeof rng, v.heater == 1 ? "Plug on" : (v.heater == 0 ? "Plug off" : "Plug ?"));
  ekRing(cx[3], "Heater", v.stripW, 0, 600, 0, false, val, rng, fresh && !isnan(v.stripW));
  for (int k = 1; k < 4; k++) cv.drawFastVLine(k * 100, 48, 112, C(EK_BLK));
  cv.drawFastHLine(0, 166, EK_W, C(EK_BLK));

  char big[16], sub[24];
  snprintf(big, sizeof big, "%.1f", v.roomT);
  if (!isnan(v.roomRh)) snprintf(sub, sizeof sub, "%d%% humidity", (int)lroundf(v.roomRh)); else strlcpy(sub, "humidity --", sizeof sub);
  ekTile(66, "Reef room", big, "F", sub, fresh && !isnan(v.roomT));
  snprintf(big, sizeof big, "%d", (int)lroundf(v.co2));
  ekTile(200, "CO2", big, "ppm", v.fan == 1 ? "Fan running" : (v.fan == 0 ? "Vent armed" : "Fan ?"), fresh && !isnan(v.co2));
  snprintf(big, sizeof big, "%d", (int)lroundf(v.load));
  if (!isnan(v.battery)) snprintf(sub, sizeof sub, "Battery %d%%", (int)lroundf(v.battery)); else strlcpy(sub, "Battery --", sizeof sub);
  ekTile(334, "Power", big, "W", sub, fresh && !isnan(v.load));
  cv.drawFastVLine(133, 172, 90, C(EK_BLK)); cv.drawFastVLine(267, 172, 90, C(EK_BLK));
  ekDots(3, 0, 200, 284);
}

static void ekPage2(const hadash::Values& v, const float* mlDay, bool fresh) {
  text("Doser containers", 8, 20, &fonts::FreeSansBold12pt7b, EK_BLK, middle_left);
  ekDots(3, 1, 358, 20);
  cv.drawFastHLine(0, 39, EK_W, C(EK_BLK));
  for (int i = 0; i < hadash::PUMPS; i++) {
    int cx = 40 + i * 80;
    const hadash::Pump& p = hadash::pump(i);
    char l1[16], l2[16] = ""; strlcpy(l1, p.name, sizeof l1);
    char* sp = strchr(l1, ' ');
    if (sp) { *sp = 0; strlcpy(l2, sp + 1, sizeof l2); }
    if (l2[0]) { fitText(l1, cx, 54, 74, EK_BLK, middle_center, true); fitText(l2, cx, 72, 74, EK_BLK, middle_center, true); }
    else fitText(l1, cx, 63, 74, EK_BLK, middle_center, true);

    float pct = fresh ? v.pct[i] : NAN;
    char pb[12]; if (isnan(pct)) strlcpy(pb, "--", sizeof pb); else snprintf(pb, sizeof pb, "%d%%", (int)lroundf(pct));
    text(pb, cx, 98, &fonts::FreeSansBold12pt7b, EK_BLK, middle_center);

    const int bw = 34, bh = 124, bx = cx - bw / 2, by = 114;
    cv.fillRoundRect(bx, by, bw, bh, 6, C(EK_BLK));
    cv.fillRoundRect(bx + 2, by + 2, bw - 4, bh - 4, 5, C(EK_WHT));
    if (!isnan(pct) && pct > 0) {
      int inner = bh - 8;
      int fh = (int)lroundf(inner * constrain(pct, 0.0f, 100.0f) / 100.0f); if (fh < 3) fh = 3;
      int top = by + 4 + inner - fh;
      if (pct < hadash::LOW_PCT) {   // low: hatched instead of solid
        for (int yy = top; yy < by + 4 + inner; yy += 3) cv.fillRect(bx + 4, yy, bw - 8, 2, C(EK_BLK));
      } else cv.fillRect(bx + 4, top, bw - 8, fh, C(EK_BLK));
    }
    float rate = (i == hadash::PUMP_NAOH) ? hadash::NAOH_ML_PER_DAY : mlDay[i];
    char dl[16]; hadash::formatDays(hadash::daysLeft(pct, p.capML, rate), dl, sizeof dl);
    fitText(dl, cx, 262, 74, EK_BLK, middle_center, true);
  }
}

static void ekSettingsPage() {
  text("Settings", 8, 20, &fonts::FreeSansBold12pt7b, EK_BLK, middle_left);
  cv.drawFastHLine(0, 39, EK_W, C(EK_BLK));
  const lgfx::IFont* F = &fonts::FreeSans9pt7b;
  char b[64]; int y = 62;
  auto row = [&](const char* label, const char* val) {
    text(label, 8, y, &fonts::FreeSansBold9pt7b, EK_BLK, middle_left);
    cv.setFont(F); int maxW = EK_W - 130 - 8;
    fitText(val, EK_W - 8, y, maxW, EK_BLK, middle_right, true);
    cv.drawFastHLine(8, y + 15, EK_W - 16, C(EK_BLK));
    y += 34;
  };
  if (staUp) snprintf(b, sizeof b, "%s (%d dBm)", sc.ssid, staRssi); else strlcpy(b, sc.ssid[0] ? "not connected" : "not set", sizeof b);
  row("Wi-Fi", b);
  snprintf(b, sizeof b, "http://%s/", staUp ? ipText : "-");
  row("Setup page", b);
  { Lock l; strlcpy(b, haStatus, sizeof b); }
  row("Home Assistant", b);
  { Lock l;
    if (otaProgress >= 0) snprintf(b, sizeof b, "updating %d%%", otaProgress);
    else if (otaLatest[0] && versionNewer(otaLatest, FW_VERSION)) snprintf(b, sizeof b, "v%s (update %s ready)", FW_VERSION, otaLatest);
    else snprintf(b, sizeof b, "v%s", FW_VERSION); }
  row("Firmware", b);
    { Lock l; strlcpy(b, qStatus, sizeof b); }
  row("Quanta", b);
  row("Updates", sc.ekSleep ? "every 15 min, sleeps between" : "always on, about every minute");
  if (apActive) { snprintf(b, sizeof b, "%s  192.168.8.1", apName); row("Hotspot", b); }
  text("Roller: up = settings, down = next page, push = home", EK_W / 2, 284, F, EK_BLK, middle_center);
}

static void ekSetupPage() {
  text("Sentinel Glance setup", EK_W / 2, 24, &fonts::FreeSansBold12pt7b, EK_BLK, middle_center);
  cv.drawFastHLine(0, 44, EK_W, C(EK_BLK));
  text("1. On your phone or Mac, join Wi-Fi", 16, 70, &fonts::FreeSans9pt7b, EK_BLK, middle_left);
  text(apName, EK_W / 2, 108, &fonts::FreeSansBold18pt7b, EK_BLK, middle_center);
  text("2. Open this address in a browser", 16, 148, &fonts::FreeSans9pt7b, EK_BLK, middle_left);
  text("192.168.8.1", EK_W / 2, 186, &fonts::FreeSansBold18pt7b, EK_BLK, middle_center);
  text("3. Pick your network and save", 16, 226, &fonts::FreeSans9pt7b, EK_BLK, middle_left);
}

static void ekPageQuanta() {
  const lgfx::IFont* B12 = &fonts::FreeSansBold12pt7b;
  const lgfx::IFont* B18 = &fonts::FreeSansBold18pt7b;
  const lgfx::IFont* B9 = &fonts::FreeSansBold9pt7b;
  const lgfx::IFont* F9 = &fonts::FreeSans9pt7b;
  QData d; { Lock l; d = qd; }
  bool fresh = qIsFresh();
  // header: name, controller name or "offline", page dots, clock
  text("Quanta", 22, 19, B12, EK_BLK, middle_left);
  cv.setFont(B12); int wT = cv.textWidth("Quanta");
  const char* sub = !sc.qHost[0] ? "" : (!fresh ? "offline" : d.tankName);
  fitText(sub, 22 + wT + 10, 19, 112, EK_BLK, middle_left);
  ekDots(3, 2, 262, 19);
  char ck[16] = "--:--";
  if (timeValid()) {
    time_t t = time(nullptr); tm lt; localtime_r(&t, &lt);
    if (sc.clock24) strftime(ck, sizeof ck, "%H:%M", &lt);
    else { int h = lt.tm_hour % 12; if (!h) h = 12; snprintf(ck, sizeof ck, "%d:%02d %s", h, lt.tm_min, lt.tm_hour < 12 ? "AM" : "PM"); }
  }
  text(ck, 378, 19, B12, EK_BLK, middle_right);
  cv.fillRect(22, 33, 356, 2, C(EK_BLK));
  if (!sc.qHost[0]) {
    text("Quanta Controller", EK_W / 2, 110, B12, EK_BLK, middle_center);
    text("Add its address on the setup page", EK_W / 2, 146, F9, EK_BLK, middle_center);
    char u[40]; snprintf(u, sizeof u, "http://%s/", staUp ? ipText : "-");
    text(u, EK_W / 2, 172, F9, EK_BLK, middle_center);
    return;
  }
  if (!d.haveCfg || !d.ng) {
    text("Looking for the controller...", EK_W / 2, 120, B12, EK_BLK, middle_center);
    char b[48]; { Lock l; strlcpy(b, qStatus, sizeof b); }
    fitText(b, EK_W / 2, 156, 340, EK_BLK, middle_center);
    return;
  }
  const int X0 = 22, X1 = 378, Y0 = 50, Y1 = 134;
  auto py = [&](float p) { return Y1 - (Y1 - Y0) * p / 100.0f; };
  auto pct = [&](int g, float m) { return qLvl(d.g[g], m) / 10.0f * d.intensity / 100.0f; };
  auto mAt = [&](int x) { return (x - X0) * 1440.0f / (X1 - X0); };
  float nowMin = -1;
  if (fresh && d.timeOk) nowMin = (float)(((uint32_t)d.sec + (millis() - qdAt) / 1000) % 86400) / 60.0f;
  // grid and time labels
  for (int x = X0; x <= X1; x += 4) cv.drawPixel(x, (int)py(50), C(EK_BLK));
  cv.drawFastHLine(X0, Y1, X1 - X0 + 1, C(EK_BLK));
  const int lm[3] = {360, 720, 1080};
  const char* l12[3] = {"6A", "12P", "6P"}; const char* l24[3] = {"6", "12", "18"};
  for (int k = 0; k < 3; k++) text(sc.clock24 ? l24[k] : l12[k], X0 + (X1 - X0) * lm[k] / 1440, Y1 + 13, F9, EK_BLK, middle_center);
  // hatch under the first group
  for (int x = X0; x <= X1; x++) {
    int yt = (int)lroundf(py(pct(0, mAt(x))));
    for (int y = yt + 2; y < Y1; y++) if (((x + y) & 3) == 0) cv.drawPixel(x, y, C(EK_BLK));
  }
  // dotted acclimation start lines
  if (d.acclOn && d.startPct < 100) {
    for (int g = 0; g < d.ng; g++) {
      int py0 = (int)lroundf(py(pct(g, 0) * d.startPct / 100.0f));
      for (int x = X0 + 1; x <= X1; x++) {
        int y1 = (int)lroundf(py(pct(g, mAt(x)) * d.startPct / 100.0f));
        if (((x / 3) & 1) == 0) cv.drawLine(x - 1, py0, x, y1, C(EK_BLK));
        py0 = y1;
      }
    }
  }
  // solid curves: first group thick line, second group hollow
  for (int g = 0; g < d.ng; g++) {
    for (int pass = 0; pass < (g ? 2 : 1); pass++) {
      float w = g ? (pass ? 2.0f : 5.5f) : 2.5f;
      uint32_t col = (g && pass) ? EK_WHT : EK_BLK;
      int xp = X0, yp = (int)lroundf(py(pct(g, 0)));
      for (int x = X0 + 2; x <= X1; x += 2) {
        int y = (int)lroundf(py(pct(g, mAt(x))));
        cv.drawWideLine(xp, yp, x, y, w, C(col));
        xp = x; yp = y;
      }
    }
  }
  // now marker
  if (nowMin >= 0) {
    int nx = X0 + (int)lroundf((X1 - X0) * nowMin / 1440.0f);
    for (int y = Y0 - 4; y < Y1; y += 5) cv.drawFastVLine(nx, y, 3, C(EK_BLK));
    for (int g = 0; g < d.ng; g++) {
      int yy = (int)lroundf(py(d.live[g] / 10.0f));
      if (!g) { cv.fillCircle(nx, yy, 5, C(EK_WHT)); cv.fillCircle(nx, yy, 4, C(EK_BLK)); }
      else { cv.fillCircle(nx, yy, 5, C(EK_BLK)); cv.fillCircle(nx, yy, 3, C(EK_WHT)); }
    }
  }
  // level bars
  for (int g = 0; g < d.ng; g++) {
    int y = 154 + g * 44;
    char nm[12]; strlcpy(nm, d.g[g].name, sizeof nm);
    for (char* p = nm; *p; p++) *p = toupper((uint8_t)*p);
    if (g) { cv.fillRoundRect(22, y + 4, 16, 6, 3, C(EK_BLK)); cv.fillRoundRect(24, y + 6, 12, 2, 1, C(EK_WHT)); }
    else cv.fillRoundRect(22, y + 5, 16, 4, 2, C(EK_BLK));
    text(nm, 46, y + 7, B9, EK_BLK, middle_left);
    const int bw = 250, bh = 10, by = y + 16;
    int lv = constrain((int)lroundf(d.live[g] / 10.0f), 0, 100);
    cv.fillRoundRect(22, by, bw, bh, 5, C(EK_BLK));
    cv.fillRoundRect(23, by + 1, bw - 2, bh - 2, 4, C(EK_WHT));
    if (fresh && lv > 0) cv.fillRoundRect(22, by, max(bh, bw * lv / 100), bh, 5, C(EK_BLK));
    char pb[8]; if (fresh) snprintf(pb, sizeof pb, "%d%%", lv); else strlcpy(pb, "--", sizeof pb);
    text(pb, 378, y + 20, B18, EK_BLK, middle_right);
  }
  // next event
  char nx[56];
  if (nowMin >= 0 && qNext(d, (int)nowMin, nx, sizeof nx)) {
    cv.drawFastHLine(22, 232, 356, C(EK_BLK));
    text("NEXT", 22, 242, F9, EK_BLK, middle_left);
    fitText(nx, 22, 257, 356, EK_BLK, middle_left, true);
  }
  // footer: intensity and acclimation
  cv.drawFastHLine(22, 270, 356, C(EK_BLK));
  char iv[8]; snprintf(iv, sizeof iv, "%d%%", d.intensity);
  text("Intensity", 22, 284, F9, EK_BLK, middle_left);
  cv.setFont(F9); int wI = cv.textWidth("Intensity");
  text(iv, 22 + wI + 6, 284, B9, EK_BLK, middle_left);
  if (d.acclOn) {
    int left = (int)ceilf(d.days - (float)((int32_t)(d.epoch - d.start)) / 86400.0f);
    char ac[40];
    if (!fresh) ac[0] = 0;
    else if (d.acclF >= 1000 || left <= 0) strlcpy(ac, "Acclimation done", sizeof ac);
    else snprintf(ac, sizeof ac, "Acclimation %d%%, full in %d d", (int)lroundf(d.acclF * d.intensity / 1000.0f), left);
    text(ac, 378, 284, F9, EK_BLK, middle_right);
  }
}

// Draws the current page into the sprite. Returns a page key (0, 1 page, 2 settings, 3 setup) for the refresh plan.
static int einkRender() {
  takeSnapshot();
  evaluateAlarms();
  hadash::Values v; float mlDay[hadash::PUMPS]; uint32_t at;
  { Lock l; v = haVals; at = haValsAt; memcpy(mlDay, haMlDay, sizeof mlDay); }
  bool fresh = at && (uint32_t)(millis() - at) < HA_STALE_MS;
  ekFresh = fresh;
  cv.fillScreen(C(EK_WHT));
  bool setupOnly = apActive && !staUp && !sc.ssid[0];
  int key;
  if (setupOnly) { ekSetupPage(); key = 3; }
  else if (ekSettings) { ekSettingsPage(); key = 2; }
  else if (ekPg == 2) { ekPageQuanta(); ekFresh = qIsFresh(); key = 4; }
  else if (ekPg == 1) { ekPage2(v, mlDay, fresh); key = 1; }
  else { ekPage1(v, fresh); key = 0; }
  return key;
}

constexpr uint32_t EK_SLEEP_MS = 15UL * 60UL * 1000UL;   // wake, refresh, sleep again
constexpr uint32_t EK_AWAKE_MS = 3UL * 60UL * 1000UL;    // stay awake this long after plug-in or a roller click
static uint32_t ekAwakeUntil = 0;
static bool ekShown = false;     // the first picture with live data (or the give-up picture) is on the panel
static int ekWake = 0;           // 0 = power-on, 1 = timer, 2 = roller
static uint32_t ekFallbackMs = 30000;

static bool ekPrev[3];

static void einkUiInit() {
  const int pins[3] = {EK_PIN_UP, EK_PIN_DOWN, EK_PIN_PUSH};
  einkWakePinsRelease();
  for (int k = 0; k < 3; k++) pinMode(pins[k], INPUT_PULLUP);
  uint32_t wakeMask = einkWakeMask();   // bit n = GPIO n woke us
  esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  ekAwakeUntil = millis() + EK_AWAKE_MS;
  if (cause == ESP_SLEEP_WAKEUP_TIMER) {
    ekWake = 1; ekFallbackMs = 40000; ekAwakeUntil = 0;
    ekSettings = (ekRtcPage == 2); ekPg = ekRtcPage == 1 ? 1 : (ekRtcPage == 3 ? 2 : 0);
  } else if (cause == ESP_SLEEP_WAKEUP_GPIO || cause == ESP_SLEEP_WAKEUP_EXT1 || wakeMask) {
    ekWake = 2;
    if (wakeMask & (1u << EK_PIN_UP)) { ekSettings = true; ekPg = 0; }
    else if (wakeMask & (1u << EK_PIN_DOWN)) { ekSettings = false; ekPg = 1; }
    else { ekSettings = false; ekPg = 0; }
  } else {
    ekWake = 0;
  }
  for (int k = 0; k < 3; k++) ekPrev[k] = digitalRead(pins[k]);   // a roller still held from the wake is not a new click
  Serial.printf("[wake %d, mask %lx]\n", ekWake, (unsigned long)wakeMask);
}

static void einkRoller() {
  static uint32_t last = 0;
  const int pins[3] = {EK_PIN_UP, EK_PIN_DOWN, EK_PIN_PUSH};
  for (int k = 0; k < 3; k++) {
    bool lv = digitalRead(pins[k]);
    if (ekPrev[k] && !lv && millis() - last > 150) {   // falling edge = one click of the roller
      last = millis();
      Serial.printf("[roller %s]\n", k == 0 ? "up" : k == 1 ? "down" : "push");
      if (k == 0) { ekSettings = true; }
      else if (k == 1) { if (ekSettings) { ekSettings = false; ekPg = 1; } else ekPg = (ekPg + 1) % 3; }
      else { ekSettings = false; ekPg = 0; }
      ekForce = true;
      ekAwakeUntil = millis() + EK_AWAKE_MS;
    }
    ekPrev[k] = lv;
  }
}

static uint32_t ekHash(const uint8_t* p, size_t n) {
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
  return h;
}

static void einkSleepNow(int key, uint32_t sinceDataMs) {
  ekRtcPage = key == 1 ? 1 : (key == 2 ? 2 : (key == 4 ? 3 : 0));
  uint32_t us = EK_SLEEP_MS > sinceDataMs + 60000 ? (EK_SLEEP_MS - sinceDataMs) : 60000;
  Serial.printf("[sleep %lu s]\n", (unsigned long)(us / 1000));
  Serial.flush();
  WiFi.disconnect(true, false);
  WiFi.mode(WIFI_OFF);
  einkDeepSleep((uint64_t)us * 1000ULL, (1ULL << EK_PIN_UP) | (1ULL << EK_PIN_DOWN) | (1ULL << EK_PIN_PUSH));
}

static void einkLoop() {
  static uint32_t lastRender = 0, lastPanel = 0, lastFull = 0, lastHash = 0, lastDataMs = 0;
  static bool pushedFresh = false;
  static int lastKey = -1;
  einkRoller();
  updateGlow();
  uint32_t now = millis();
  if (!ekShown) {   // wait for live data before the first redraw (the old picture stays on the panel meanwhile)
    if (now - lastRender < 1000) { delay(20); return; }
    lastRender = now;
    int key = einkRender();
    if (ekFresh || now > ekFallbackMs) {
      einkPush((const uint8_t*)cv.getBuffer(), EK_W, EK_H, true);
      lastFull = lastPanel = lastDataMs = millis(); lastHash = ekHash((const uint8_t*)cv.getBuffer(), (size_t)EK_W * EK_H);
      lastKey = key; pushedFresh = ekFresh; ekShown = true; ekForce = false;
    }
    return;
  }
  bool force = ekForce;
  if (!force && now - lastRender < (now < 180000 ? 3000u : 10000u)) { delay(20); return; }
  ekForce = false; lastRender = now;
  int key = einkRender();
  uint32_t h = ekHash((const uint8_t*)cv.getBuffer(), (size_t)EK_W * EK_H);
  if (key != lastKey || force) {
    einkPush((const uint8_t*)cv.getBuffer(), EK_W, EK_H, true);   // new page: full clean refresh
    lastFull = lastPanel = millis(); lastHash = h; lastKey = key; pushedFresh = ekFresh;
    if (ekFresh) lastDataMs = millis();
  } else if (h != lastHash && now - lastPanel >= (ekFresh != pushedFresh || now < 180000 ? 8000u : 60000u)) {
    bool full = now - lastFull >= 15UL * 60000UL;
    einkPush((const uint8_t*)cv.getBuffer(), EK_W, EK_H, full);
    if (full) lastFull = millis();
    lastPanel = millis(); lastHash = h; pushedFresh = ekFresh;
    if (ekFresh) lastDataMs = millis();
  }
  // sleep once the awake window is over: never while the setup hotspot is the only way in, or during an update
  bool setupOnly = apActive && !staUp && !sc.ssid[0];
  bool qWait = ekPg == 2 && !ekSettings && sc.qHost[0] && !qIsFresh() && millis() < ekFallbackMs;   // page 3 still waiting for the controller
  if (sc.ekSleep && !setupOnly && !qWait && otaProgress < 0 && !otaInstallReq && (int32_t)(ekAwakeUntil - millis()) <= 0) {
    if (h != lastHash) einkPush((const uint8_t*)cv.getBuffer(), EK_W, EK_H, true);   // leave the newest picture behind
    einkSleepNow(key, millis() - lastDataMs);
  }
}
