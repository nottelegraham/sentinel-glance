// Sentinel Glance: Home Assistant two-page dashboard for the Core2 (320 x 240).
// Page 1: status bar, four range circles (temp, pH, alk, heater) and three tiles (room, CO2, power).
// Page 2: the five doser containers as vertical bars with "N d left".
// Buttons under the screen: A = menu, B = page 1, C = page 2. A swipe also changes page.
#pragma once

int haPage = 0;   // 0 or 1

static bool haDashActive() { return sc.haOn; }

constexpr uint32_t HA_GREEN = 0x2E9E5B, HA_TRACK_HEAT = 0xFBE3B8, HA_BLUE = 0x2F6FED;

// Fits a string into maxW: the large font if it fits, else a smaller one.
static void fitText(const char* s, int x, int y, int maxW, uint32_t col, lgfx::textdatum_t datum, bool bigFirst = false) {
  const lgfx::IFont* f[3] = {&fonts::FreeSans9pt7b, &fonts::Font2, &fonts::Font0};
  for (int k = bigFirst ? 0 : 1; k < 3; k++) {
    cv.setFont(f[k]);
    if (cv.textWidth(s) <= maxW || k == 2) { text(s, x, y, f[k], col, datum); return; }
  }
}

static void haRing(int x, int y, const char* name, float v, float lo, float hi, float tgt, bool hasTgt,
                   uint32_t col, uint32_t track, const char* valTxt, const char* rangeTxt, bool fresh) {
  cv.fillRoundRect(x, y, 72, 96, 8, C(COL_CARD));
  fitText(name, x + 36, y + 10, 66, COL_INK, middle_center, true);
  int cx = x + 36, cy = y + 49, ro = 27, ri = 20;
  ringArc(cx, cy, ri, ro, 135, 45, track);   // 270 degrees, opening at the bottom
  float f = fresh ? hadash::ringFrac(v, lo, hi) : 0;
  if (f > 0.01f) ringArc(cx, cy, ri, ro, 135, 135 + 270 * f, col);
  if (hasTgt) {                              // black tick at the target
    float a = (135 + 270 * hadash::ringFrac(tgt, lo, hi)) * 0.0174533f;
    float c = cosf(a), s = sinf(a);
    RoundAt r(cx);
    cv.drawWideLine(cx + c * (ri - 3), cy + s * (ri - 3), cx + c * (ro + 3), cy + s * (ro + 3), 1.5f, C(0x000000));
  }
  text(fresh ? valTxt : "--", cx, cy, &fonts::FreeSansBold9pt7b, fresh ? COL_INK : COL_MUTE, middle_center);
  fitText(rangeTxt, cx, y + 86, 68, COL_MUTE, middle_center);
}

static void haTile(int x, int y, const char* name, const char* big, const char* unit, const char* sub, bool fresh) {
  cv.fillRoundRect(x, y, 98, 90, 8, C(COL_CARD));
  fitText(name, x + 49, y + 12, 90, COL_MUTE, middle_center, true);
  if (fresh) drawValue(big, unit, x + 49, y + 42, &fonts::FreeSansBold12pt7b, &fonts::Font2, COL_INK);
  else text("--", x + 49, y + 42, &fonts::FreeSansBold12pt7b, COL_MUTE, middle_center);
  fitText(sub, x + 49, y + 72, 90, COL_MUTE, middle_center);
}

static void drawHaPage1(const hadash::Values& v, bool fresh) {
  // status bar
  cv.fillRoundRect(7, 6, 306, 30, 8, C(COL_CARD));
  const lgfx::IFont* BF = &fonts::FreeSansBold9pt7b;
  char ck[16] = "--:--", b[40] = "";
  if (timeValid()) {
    time_t t = time(nullptr); tm lt; localtime_r(&t, &lt);
    if (sc.clock24) strftime(ck, sizeof ck, "%H:%M", &lt);
    else { int h = lt.tm_hour % 12; if (!h) h = 12; snprintf(ck, sizeof ck, "%d:%02d %s", h, lt.tm_min, lt.tm_hour < 12 ? "AM" : "PM"); }
    strftime(b, sizeof b, "%b %d", &lt);
  }
  const char* pill = "Reef normal"; uint32_t pc = HA_GREEN; char pb[16];
  if (alarmCount) { snprintf(pb, sizeof pb, "%d alarm%s", alarmCount, alarmCount == 1 ? "" : "s"); pill = pb; pc = COL_RED; }
  else if (!fresh) { pill = "HA offline"; pc = COL_AMBER; }
  // four items (time, date, weather, pill) spread with equal gaps between 15 and 305
  const int L = 15, R = 305, PW = 85;
  cv.setFont(BF);
  int wClk = cv.textWidth(ck), wDate = cv.textWidth(b);
  char w[40] = "";
  int wWx = 0;
  if (fresh && !isnan(v.wxTemp)) {
    char wl[16]; hadash::weatherLabel(v.wx, wl, sizeof wl);
    snprintf(w, sizeof w, "%d F %s", (int)lroundf(v.wxTemp), wl);
    if (R - L - wClk - wDate - PW - cv.textWidth(w) < 3 * 6) snprintf(w, sizeof w, "%d F", (int)lroundf(v.wxTemp));
    wWx = cv.textWidth(w);
  }
  int n = wWx ? 4 : 3;
  int gap = (R - L - wClk - wDate - wWx - PW) / (n - 1);
  int x = L;
  text(ck, x, 21, BF, COL_INK, middle_left); x += wClk + gap;
  text(b, x, 21, BF, COL_INK, middle_left); x += wDate + gap;
  if (wWx) { text(w, x, 21, BF, COL_INK, middle_left); x += wWx + gap; }
  cv.fillRoundRect(x, 11, PW, 20, 10, C(pc));
  fitText(pill, x + PW / 2, 21, PW - 7, 0xFFFFFF, middle_center);

  char val[24], rng[24];
  snprintf(val, sizeof val, "%.1f", v.tank); haRing(7, 42, "Temp", v.tank, 74, 80, 77, true, 0x6DBE5A, COL_LINE, val, "74-80 F", fresh && !isnan(v.tank));
  snprintf(val, sizeof val, "%.2f", v.ph); haRing(85, 42, "pH", v.ph, 7.8f, 8.6f, 0, false, 0x9B7BD6, COL_LINE, val, "7.8-8.6", fresh && !isnan(v.ph));
  snprintf(val, sizeof val, "%.2f", v.alk); haRing(163, 42, "Alk", v.alk, 6, 9, 7.5f, true, HA_BLUE, COL_LINE, val, "6-9 dKH", fresh && !isnan(v.alk));
  snprintf(val, sizeof val, "%d", (int)lroundf(v.stripW));
  snprintf(rng, sizeof rng, v.heater == 1 ? "Plug on" : (v.heater == 0 ? "Plug off" : "Plug ?"));
  haRing(241, 42, "Heater", v.stripW, 0, 600, 0, false, 0xE8A33A, HA_TRACK_HEAT, val, rng, fresh && !isnan(v.stripW));

  char big[16], sub[24];
  snprintf(big, sizeof big, "%.1f", v.roomT);
  if (!isnan(v.roomRh)) snprintf(sub, sizeof sub, "%d%% humidity", (int)lroundf(v.roomRh)); else strlcpy(sub, "humidity --", sizeof sub);
  haTile(7, 144, "Reef room", big, "F", sub, fresh && !isnan(v.roomT));
  snprintf(big, sizeof big, "%d", (int)lroundf(v.co2));
  haTile(111, 144, "CO2", big, "ppm", v.fan == 1 ? "Fan running" : (v.fan == 0 ? "Vent armed" : "Fan ?"), fresh && !isnan(v.co2));
  snprintf(big, sizeof big, "%d", (int)lroundf(v.load));
  if (!isnan(v.battery)) snprintf(sub, sizeof sub, "Battery %d%%", (int)lroundf(v.battery)); else strlcpy(sub, "Battery --", sizeof sub);
  haTile(215, 144, "Power", big, "W", sub, fresh && !isnan(v.load));
}

static void drawHaPage2(const hadash::Values& v, const float* mlDay, bool fresh) {
  cv.fillRoundRect(7, 6, 306, 24, 8, C(COL_CARD));
  text("Doser containers", 16, 18, &fonts::FreeSansBold9pt7b, COL_INK, middle_left);
  for (int k = 0; k < 2; k++) cv.fillCircle(290 + k * 12, 18, 3, C(k == haPage ? COL_ACC : COL_LINE));
  for (int i = 0; i < hadash::PUMPS; i++) {
    int x = 7 + i * 62, y = 36, w = 58, h = 198;
    cv.fillRoundRect(x, y, w, h, 8, C(COL_CARD));
    const hadash::Pump& p = hadash::pump(i);
    char l1[16], l2[16] = ""; strlcpy(l1, p.name, sizeof l1);
    char* sp = strchr(l1, ' ');
    if (sp) { *sp = 0; strlcpy(l2, sp + 1, sizeof l2); }
    if (l2[0]) { fitText(l1, x + w / 2, y + 12, w - 4, COL_INK, middle_center, true); fitText(l2, x + w / 2, y + 28, w - 4, COL_INK, middle_center, true); }
    else fitText(l1, x + w / 2, y + 20, w - 4, COL_INK, middle_center, true);

    float pct = fresh ? v.pct[i] : NAN;
    char pb[12]; if (isnan(pct)) strlcpy(pb, "--", sizeof pb); else snprintf(pb, sizeof pb, "%d%%", (int)lroundf(pct));
    text(pb, x + w / 2, y + 46, &fonts::FreeSansBold9pt7b, isnan(pct) ? COL_MUTE : COL_INK, middle_center);

    int bx = x + (w - 22) / 2, by = y + 60, bh = 108;
    cv.fillRoundRect(bx, by, 22, bh, 7, C(COL_LINE));
    if (!isnan(pct) && pct > 0) {
      int fh = (int)lroundf(bh * constrain(pct, 0.0f, 100.0f) / 100.0f); if (fh < 8) fh = 8;
      uint32_t col = (pct < hadash::LOW_PCT) ? COL_AMBER : HA_BLUE;
      cv.fillRoundRect(bx, by + bh - fh, 22, fh, 7, C(col));
    }
    float rate = (i == hadash::PUMP_NAOH) ? hadash::NAOH_ML_PER_DAY : mlDay[i];
    char dl[16]; hadash::formatDays(hadash::daysLeft(pct, p.capML, rate), dl, sizeof dl);
    fitText(dl, x + w / 2, y + 184, w - 4, COL_MUTE, middle_center);
  }
}

static void drawHaDash() {
  hadash::Values v; float mlDay[hadash::PUMPS]; uint32_t at;
  { Lock l; v = haVals; at = haValsAt; memcpy(mlDay, haMlDay, sizeof mlDay); }
  bool fresh = at && (uint32_t)(millis() - at) < HA_STALE_MS;
  if (haPage) drawHaPage2(v, mlDay, fresh); else drawHaPage1(v, fresh);
}
