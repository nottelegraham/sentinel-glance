// Sentinel Glance: LCDWIKI E32R35T ("3.5inch ESP32-32E Display"): classic ESP32, 4 MB flash, no PSRAM, 480 x 320 ST7796
// screen, resistive touch. A small stand-in for the parts of M5Unified the Glance uses on the Core2, so the same screens
// run on this board (strip_canvas.h draws them at 480 x 320).
//
// Pins, the same as Sentinel Alarm 1.9.5 (TouchDisplay35.h):
//   Screen  SCLK 14, MOSI 13, MISO 12, CS 15, DC 2, backlight 27; reset is the board's EN line
//   Touch   XPT2046 on the same bus: CS 33, IRQ 36
//   RGB LED 22 / 16 / 17, on when low. Speaker amplifier enable 4, on when low (kept off).
//   BOOT    GPIO 0
#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include "strip_canvas.h"
#include "touch_e35.h"

using namespace lgfx::textdatum;
using M5Canvas = StripCanvas;
#define ps_malloc(n) malloc(n)   // no PSRAM: the history rings are kept small (part_history.h)

constexpr int E35_LED_R = 22, E35_LED_G = 16, E35_LED_B = 17, E35_AMP = 4, E35_BOOT = 0;

class E35Display : public lgfx::LGFX_Device {
  lgfx::Panel_ST7796 _panel;
  lgfx::Bus_SPI _bus;
  lgfx::Light_PWM _light;
  lgfx::Touch_XPT2046 _touch;
 public:
  E35Display() {
    {
      auto c = _bus.config();
      c.spi_host = SPI2_HOST; c.spi_mode = 0;
      c.freq_write = 40000000; c.freq_read = 16000000;
      c.spi_3wire = false; c.use_lock = true; c.dma_channel = SPI_DMA_CH_AUTO;
      c.pin_sclk = 14; c.pin_mosi = 13; c.pin_miso = 12; c.pin_dc = 2;
      _bus.config(c);
      _panel.setBus(&_bus);
    }
    {
      auto c = _panel.config();
      c.pin_cs = 15; c.pin_rst = -1; c.pin_busy = -1;
      c.panel_width = 320; c.panel_height = 480;
      c.offset_x = 0; c.offset_y = 0; c.offset_rotation = 0;
      c.readable = false; c.invert = false; c.rgb_order = false;
      c.dlen_16bit = false; c.bus_shared = true;   // the touch chip is on the same bus
      _panel.config(c);
    }
    {
      auto c = _light.config();
      c.pin_bl = 27; c.invert = false; c.freq = 5000; c.pwm_channel = 7;
      _light.config(c);
      _panel.setLight(&_light);
    }
    {
      auto c = _touch.config();
      c.x_min = 300; c.x_max = 3900; c.y_min = 300; c.y_max = 3900;
      c.bus_shared = true; c.pin_int = 36; c.offset_rotation = 0;
      c.spi_host = SPI2_HOST; c.freq = 1000000;
      c.pin_sclk = 14; c.pin_mosi = 13; c.pin_miso = 12; c.pin_cs = 33;
      _touch.config(c);
      _panel.setTouch(&_touch);
    }
    setPanel(&_panel);
  }
};

namespace m5 {
struct rtc_datetime_t {   // no clock chip: the time comes from the network
  struct { int year = 0, month = 0, date = 0, weekDay = 0; } date;
  struct { int hours = 0, minutes = 0, seconds = 0; } time;
};
}

struct E35Button {
  bool clicked = false;
  bool wasClicked() const { return clicked; }
  bool wasPressed() const { return clicked; }
};

// One raw reading of the touch panel, averaged over a short burst so one noisy sample can't become a tap.
static bool e35ReadTouch(E35Display& lcd, touchcal::Point& out) {
  float x = 0, y = 0; int n = 0;
  for (int i = 0; i < 4; i++) {
    lgfx::touch_point_t tp;
    if (!lcd.getTouchRaw(&tp, 1)) continue;
    x += tp.x; y += tp.y; n++;
  }
  if (n < 3) return false;
  out = {x / n, y / n};
  return true;
}

struct E35M5 {
  struct Config { bool output_power = true; };
  Config config() { return Config(); }
  E35Display Display;
  struct { bool setExtOutput(bool) { return false; } int getBatteryLevel() { return -1; } bool isCharging() { return false; } } Power;
  struct { void setVolume(int) {} void tone(int, int) {} } Speaker;
  struct { m5::rtc_datetime_t getDateTime() { return m5::rtc_datetime_t(); } void setDateTime(const m5::rtc_datetime_t&) {} } Rtc;
  E35Button BtnA, BtnB, BtnC;   // the Core2's three screen buttons do not exist here: nothing ever reports a press
  E35Button Boot;               // the BOOT button: back to the first page
  E35Touch Touch;

  void led(bool r, bool g) { digitalWrite(E35_LED_R, r ? LOW : HIGH); digitalWrite(E35_LED_G, g ? LOW : HIGH); }

  void begin(const Config&) {
    Serial.begin(115200);
    pinMode(E35_AMP, OUTPUT); digitalWrite(E35_AMP, HIGH);   // speaker amplifier off
    for (int p : {E35_LED_R, E35_LED_G, E35_LED_B}) { pinMode(p, OUTPUT); digitalWrite(p, HIGH); }
    pinMode(E35_BOOT, INPUT_PULLUP);
    Display.init();
    Display.setRotation(1);
    Display.fillScreen(0);
    Display.setBrightness(180);
    static E35Display* lcd = &Display;
    Touch.begin([](touchcal::Point& p) { return e35ReadTouch(*lcd, p); });
  }
  void update() {
    Touch.poll();
    static bool last = HIGH; static uint32_t at = 0;
    bool lv = digitalRead(E35_BOOT);
    Boot.clicked = last == LOW && lv == HIGH && millis() - at > 30;
    if (lv != last) { last = lv; at = millis(); }
  }
};
E35M5 M5;
