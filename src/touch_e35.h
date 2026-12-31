// Sentinel Glance: the E32R35T's resistive touch panel: calibration, and taps and flicks from raw readings.
// The panel is read through a function, so test/touch_e35_test.cpp can play a finger on a PC.
#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include "touch_cal.h"

struct E35TouchDetail {   // in the 320 x 240 layout's coordinates, like every other board
  int x = 0, y = 0, dx = 0, dy = 0;
  bool pressed_ = false, clicked_ = false, flicked_ = false;
  bool wasPressed() const { return pressed_; }
  bool wasClicked() const { return clicked_; }
  bool wasFlicked() const { return flicked_; }
  int distanceX() const { return dx; }
  int distanceY() const { return dy; }
};

struct E35Touch {
  static constexpr uint32_t CAL_VERSION = 1, CAL_TIMEOUT_MS = 30000, HOLD_MS = 5000;
  static constexpr int TARGET_X[4] = {27, 293, 160, 160}, TARGET_Y[4] = {30, 30, 210, 120};   // the last one checks the others
  static constexpr float SX = 1.5f, SY = 4.0f / 3.0f;   // screen pixels per layout unit, as in strip_canvas.h
  struct Saved { uint32_t version; touchcal::Map map; };

  E35TouchDetail d;
  uint32_t touches = 0;
  bool calibrated = false;
  bool calOn = false, calRetry = false;   // touch setup: four taps on targets
  int calStep = 0;
  int lastRawX() const { return (int)lastRaw.x; }
  int lastRawY() const { return (int)lastRaw.y; }
  const E35TouchDetail& getDetail() const { return d; }

  void begin(bool (*reader)(touchcal::Point&)) {
    read = reader;
    Preferences p; Saved s{};
    if (p.begin("touch35", true)) {
      if (p.getBytes("cal", &s, sizeof s) == sizeof s && s.version == CAL_VERSION) { map = s.map; calibrated = true; }
      p.end();
    }
    if (!calibrated) startCal();
  }
  void startCal() { calOn = true; calRetry = false; calStep = 0; calAt = millis(); }

  // Reads the panel. Called from loop() and between strips while a frame is being drawn, so a quick tap is not missed.
  void sample() {
    uint32_t now = millis();
    if (now - sampledAt < 10) return;
    sampledAt = now;
    touchcal::Point r;
    if (read(r)) {
      misses = 0; lastRaw = r;
      if (!down) {
        if (++hits < 2) return;             // two readings in a row count as down
        down = true; held = false; downAt = now; downRaw = r; touches++;
        latched.pressed_ = true;
      } else if (!held && now - downAt >= HOLD_MS && moved() < 25) { held = true; if (!calOn) startCal(); }   // hold still for 5 s
    } else {
      hits = 0;
      if (down && ++misses >= 3) { down = false; release(now); }   // three misses count as up
    }
  }
  void poll() {   // once per loop: hands out what happened since the last call
    sample();
    d = latched; latched.pressed_ = latched.clicked_ = latched.flicked_ = false; latched.dx = latched.dy = 0;
    if (calOn && millis() - calAt > CAL_TIMEOUT_MS) calOn = false;   // nobody there: carry on, any tap comes back to it
  }

 private:
  bool (*read)(touchcal::Point&) = nullptr;
  touchcal::Map map;
  touchcal::Point lastRaw{0, 0}, downRaw{0, 0}, calRaw[4];
  E35TouchDetail latched;
  bool down = false, held = false;
  int hits = 0, misses = 0;
  uint32_t sampledAt = 0, downAt = 0, calAt = 0;

  void place(const touchcal::Point& r, int& x, int& y) const {   // raw reading → layout coordinates
    int sx, sy; map.apply(r.x, r.y, sx, sy);
    x = constrain((int)(sx / SX), 0, 319); y = constrain((int)(sy / SY), 0, 239);
  }
  int moved() const {
    if (!calibrated) return 0;
    int x0, y0, x1, y1; place(downRaw, x0, y0); place(lastRaw, x1, y1);
    return max(abs(x1 - x0), abs(y1 - y0));
  }
  void release(uint32_t now) {
    if (held) return;
    if (calOn) { calTap(downRaw); return; }
    if (!calibrated) { startCal(); return; }   // positions aren't known yet: any tap starts touch setup
    int x0, y0, x1, y1; place(downRaw, x0, y0); place(lastRaw, x1, y1);
    int mx = x1 - x0, my = y1 - y0;
    latched.x = x0; latched.y = y0;
    if (abs(mx) >= 30 || abs(my) >= 30) { latched.flicked_ = true; latched.dx = mx; latched.dy = my; }
    else if (now - downAt < 1000) latched.clicked_ = true;
  }
  void calTap(const touchcal::Point& r) {
    calAt = millis();
    calRaw[calStep++] = r;
    if (calStep < 4) return;
    touchcal::Point want[4];
    for (int i = 0; i < 4; i++) want[i] = {TARGET_X[i] * SX, TARGET_Y[i] * SY};
    touchcal::Map m;
    if (touchcal::solve(calRaw, want, m) && touchcal::verify(m, calRaw[3], want[3], 30)) {
      map = m; calibrated = true; calOn = false;
      Saved s{CAL_VERSION, m};
      Preferences p;
      if (p.begin("touch35", false)) { p.putBytes("cal", &s, sizeof s); p.end(); }
    } else { calStep = 0; calRetry = true; }
  }
};
constexpr int E35Touch::TARGET_X[4], E35Touch::TARGET_Y[4];

