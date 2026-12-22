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
  ekDots(2, 0, 200, 284);
}

static void ekPage2(const hadash::Values& v, const float* mlDay, bool fresh) {
  text("Doser containers", 8, 20, &fonts::FreeSansBold12pt7b, EK_BLK, middle_left);
  ekDots(2, 1, 366, 20);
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
  row("Updates", sc.ekSleep ? "every 15 min, sleeps between" : "always on, about every minute");
  if (apActive) { snprintf(b, sizeof b, "%s  192.168.8.1", apName); row("Hotspot", b); }
  text("Roller: up = settings, down = page 2, push = home", EK_W / 2, 284, F, EK_BLK, middle_center);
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
  else if (haPage) { ekPage2(v, mlDay, fresh); key = 1; }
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
    ekSettings = (ekRtcPage == 2); haPage = (ekRtcPage == 1);
  } else if (cause == ESP_SLEEP_WAKEUP_GPIO || cause == ESP_SLEEP_WAKEUP_EXT1 || wakeMask) {
    ekWake = 2;
    if (wakeMask & (1u << EK_PIN_UP)) { ekSettings = true; haPage = 0; }
    else if (wakeMask & (1u << EK_PIN_DOWN)) { ekSettings = false; haPage = 1; }
    else { ekSettings = false; haPage = 0; }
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
      else if (k == 1) { ekSettings = false; haPage = 1; }
      else { ekSettings = false; haPage = 0; }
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
  ekRtcPage = key == 1 ? 1 : (key == 2 ? 2 : 0);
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
  if (sc.ekSleep && !setupOnly && otaProgress < 0 && !otaInstallReq && (int32_t)(ekAwakeUntil - millis()) <= 0) {
    if (h != lastHash) einkPush((const uint8_t*)cv.getBuffer(), EK_W, EK_H, true);   // leave the newest picture behind
    einkSleepNow(key, millis() - lastDataMs);
  }
}
