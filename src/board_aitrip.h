// Sentinel Glance: AITRIP ESP32-S3 2.8" touchscreen module (PanelLan ZX2D80CE02S-V10, Wireless-Tag
// WT32S3-28S PRO, 320 x 240, capacitive touch). A small stand-in for the parts of M5Unified the Glance
// uses on the Core2, so the same screens and the same Home Assistant dashboard run on this board.
//
// Pins, from the Wireless-Tag datasheet as quoted in KirinDenis/OWLOS-FLIGHT-RADAR issue #26 (not yet
// proven on a real board, so check them if the screen stays blank):
//   LCD  ST7789 on an 8-bit 8080 parallel bus: D0..D7 = 16, 40, 15, 7, 41, 42, 2, 1
//        WR 17, RS/DC 18, RD and CS not used (CS is tied low), reset 3 (shared with the touch chip)
//        backlight 47 (active high)
//   Touch FT6336 on I2C: SDA 8, SCL 9, INT 48, address 0x38
//   Free pins on the EXT IOs header: 10, 11, 12, 13, 14, 21 (21 drives the alarm glow)
// Colours inverted? build with -DAITRIP_INVERT=0 (or 1). Upside down? -DAITRIP_ROTATION=3 (or 1).
#pragma once
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <Arduino.h>

// LovyanGFX already exports its fonts as a global "fonts"; a "using namespace lgfx" would make that ambiguous.
using namespace lgfx::textdatum;   // top_left, middle_center and the rest of the text anchors
using M5Canvas = lgfx::LGFX_Sprite;

#ifndef AITRIP_ROTATION
#define AITRIP_ROTATION 1
#endif
#ifndef AITRIP_INVERT
#define AITRIP_INVERT 1
#endif

class AitripDisplay : public lgfx::LGFX_Device {
  lgfx::Panel_ST7789 _panel;
  lgfx::Bus_Parallel8 _bus;
  lgfx::Light_PWM _light;
  lgfx::Touch_FT5x06 _touch;   // the FT6336 speaks the same protocol
 public:
  AitripDisplay() {
    {
      auto c = _bus.config();
      c.freq_write = 20000000;
      c.pin_wr = 17; c.pin_rd = -1; c.pin_rs = 18;
      c.pin_d0 = 16; c.pin_d1 = 40; c.pin_d2 = 15; c.pin_d3 = 7;
      c.pin_d4 = 41; c.pin_d5 = 42; c.pin_d6 = 2; c.pin_d7 = 1;
      _bus.config(c);
      _panel.setBus(&_bus);
    }
    {
      auto c = _panel.config();
      c.pin_cs = -1; c.pin_rst = 3; c.pin_busy = -1;
      c.memory_width = 240; c.memory_height = 320;
      c.panel_width = 240; c.panel_height = 320;
      c.offset_x = 0; c.offset_y = 0; c.offset_rotation = 0;
      c.readable = false; c.invert = AITRIP_INVERT; c.rgb_order = false;
      c.dlen_16bit = false; c.bus_shared = false;
      _panel.config(c);
    }
    {
      auto c = _light.config();
      c.pin_bl = 47; c.invert = false; c.freq = 44100; c.pwm_channel = 7;
      _light.config(c);
      _panel.setLight(&_light);
    }
    {
      auto c = _touch.config();
      c.x_min = 0; c.x_max = 239; c.y_min = 0; c.y_max = 319;
      c.pin_int = 48; c.pin_rst = -1; c.bus_shared = false; c.offset_rotation = 0;
      c.i2c_port = 1; c.i2c_addr = 0x38; c.pin_sda = 8; c.pin_scl = 9; c.freq = 400000;
      _touch.config(c);
      _panel.setTouch(&_touch);
    }
    setPanel(&_panel);
  }
};

namespace m5 {
struct rtc_datetime_t {   // this board has no clock chip: the time comes from the network
  struct { int year = 0, month = 0, date = 0, weekDay = 0; } date;
  struct { int hours = 0, minutes = 0, seconds = 0; } time;
};
}

// One finger on the screen, worked out into the same taps and flicks the Core2 reports.
struct AitripTouchDetail {
  int x = 0, y = 0, dx = 0, dy = 0;
  bool pressed_ = false, clicked_ = false, flicked_ = false;
  bool wasPressed() const { return pressed_; }
  bool wasClicked() const { return clicked_; }
  bool wasFlicked() const { return flicked_; }
  int distanceX() const { return dx; }
  int distanceY() const { return dy; }
};

struct AitripButton {   // a press-and-release, for the BOOT key
  bool down = false, clicked = false, pressed = false;
  bool wasClicked() const { return clicked; }
  bool wasPressed() const { return pressed; }
};

struct AitripM5 {
  struct Config { bool output_power = true; };
  Config config() { return Config(); }

  AitripDisplay Display;

  struct { bool setExtOutput(bool) { return false; } int getBatteryLevel() { return -1; } bool isCharging() { return false; } } Power;
  struct { void setVolume(int) {} void tone(int, int) {} } Speaker;
  struct { m5::rtc_datetime_t getDateTime() { return m5::rtc_datetime_t(); } void setDateTime(const m5::rtc_datetime_t&) {} } Rtc;

  // The Core2's three screen buttons do not exist here: nothing ever reports a press.
  AitripButton BtnA, BtnB, BtnC;

  struct TouchApi {
    AitripTouchDetail d;
    AitripDisplay* disp = nullptr;
    bool down = false;
    int startX = 0, startY = 0, lastX = 0, lastY = 0;
    uint32_t startMs = 0;
    uint32_t touches = 0;   // diagnostics: shown by /api/status
    int lastRawX() const { return lastX; }
    int lastRawY() const { return lastY; }
    AitripTouchDetail getDetail() const { return d; }
    void poll() {
      d.pressed_ = d.clicked_ = d.flicked_ = false;
      d.dx = d.dy = 0;
      int32_t tx = 0, ty = 0;
      bool now = disp && disp->getTouch(&tx, &ty);
      if (now) {
        lastX = tx; lastY = ty;
        if (!down) { down = true; touches++; startX = tx; startY = ty; startMs = millis(); d.pressed_ = true; }
        d.x = tx; d.y = ty;
      } else if (down) {
        down = false;
        int mx = lastX - startX, my = lastY - startY;
        d.x = lastX; d.y = lastY;
        if (abs(mx) >= 30 || abs(my) >= 30) { d.flicked_ = true; d.dx = mx; d.dy = my; }
        else if (millis() - startMs < 800) { d.clicked_ = true; d.x = startX; d.y = startY; }
      }
    }
  } Touch;

  void begin(const Config&) {
    Display.init();
    Display.setRotation(AITRIP_ROTATION);
    Display.setBrightness(180);
    Display.fillScreen(0);
    Touch.disp = &Display;
  }
  void update() {
    Touch.poll();
  }
};
AitripM5 M5;   // everything is built into one file, so a plain definition is enough
