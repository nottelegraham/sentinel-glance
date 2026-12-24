// Sentinel Glance: Elecrow CrowPanel ESP32-S3 4.2" E-Ink (400 x 300, black and white, no touch).
// A small stand-in for the parts of M5Unified the Glance uses on the Core2, so the shared code
// (setup page, Home Assistant reader, alarms) builds unchanged. Drawing goes into an 8-bit
// LovyanGFX sprite; eink_panel.cpp turns that into black and white on the panel.
#pragma once
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <Arduino.h>

using namespace lgfx::textdatum;
using M5Canvas = lgfx::LGFX_Sprite;

// kept across deep sleep
RTC_DATA_ATTR float ekRtcMlDay[5];       // days-left rates from the last doser history
RTC_DATA_ATTR int64_t ekRtcHistAt = 0;   // when that history was read (epoch seconds), 0 = never
RTC_DATA_ATTR int ekRtcPage = 0;         // 0 page 1, 1 page 2, 2 settings, 3 Quanta page

// no PSRAM is used on this board: the history rings are kept tiny and live in normal memory
#define ps_malloc(n) malloc(n)

namespace m5 {
struct rtc_datetime_t {   // no clock chip: the time comes from the network
  struct { int year = 0, month = 0, date = 0, weekDay = 0; } date;
  struct { int hours = 0, minutes = 0, seconds = 0; } time;
};
}

struct EinkButton {
  bool wasClicked() const { return false; }
  bool wasPressed() const { return false; }
};

struct EinkM5 {
  struct Config { bool output_power = true; };
  Config config() { return Config(); }
  struct { bool setExtOutput(bool) { return false; } int getBatteryLevel() { return -1; } bool isCharging() { return false; } } Power;
  struct { void setVolume(int) {} void tone(int, int) {} } Speaker;
  struct { m5::rtc_datetime_t getDateTime() { return m5::rtc_datetime_t(); } void setDateTime(const m5::rtc_datetime_t&) {} } Rtc;
  EinkButton BtnA, BtnB, BtnC;
  struct { uint32_t touches = 0; int lastRawX() const { return 0; } int lastRawY() const { return 0; } } Touch;
  void begin(const Config&) {}
  void update() {}
};
EinkM5 M5;
