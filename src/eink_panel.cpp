// Sentinel Glance: E-Ink panel driver glue for the CrowPanel ESP32-S3 4.2" (UC8276 revision, GPIO 7 powers the panel).
#ifdef BOARD_EINK
#include <Arduino.h>
#include <SPI.h>
#include <GxEPD2_BW.h>
#include "eink_panel.h"
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <esp_sleep.h>

#define EPD_PWR   7
#define EPD_CS    45
#define EPD_DC    46
#define EPD_RST   47
#define EPD_BUSY  48
#define EPD_SCK   12
#define EPD_MOSI  11

typedef GxEPD2_420_SE0420NQ04 PanelClass;
typedef GxEPD2_BW<PanelClass, PanelClass::HEIGHT> PanelDisplay;
static PanelDisplay* panel = nullptr;

void einkInit() {
  gpio_hold_dis((gpio_num_t)EPD_PWR); gpio_deep_sleep_hold_dis();
  pinMode(EPD_PWR, OUTPUT); digitalWrite(EPD_PWR, HIGH);
  delay(300);
  SPI.begin(EPD_SCK, -1, EPD_MOSI, EPD_CS);
  panel = new PanelDisplay(PanelClass(EPD_CS, EPD_DC, EPD_RST, EPD_BUSY));
  panel->init(115200, true, 50, false);
  panel->setRotation(0);
}

void einkPush(const uint8_t* buf, int w, int h, bool full) {
  if (!panel) return;
  if (full) panel->setFullWindow(); else panel->setPartialWindow(0, 0, w, h);
  panel->firstPage();
  do {
    for (int y = 0; y < h; y++) {
      const uint8_t* row = buf + (size_t)y * w;
      for (int x = 0; x < w; x++) {
        uint8_t v = row[x];
        int lum = ((v >> 5) & 7) * 77 / 7 + ((v >> 2) & 7) * 151 / 7 + (v & 3) * 28 / 3;   // 0..256 weighted R, G, B
        panel->drawPixel(x, y, lum < 128 ? GxEPD_BLACK : GxEPD_WHITE);
      }
    }
  } while (panel->nextPage());
}

void einkDeepSleep(uint64_t us, uint64_t wakeMask) {
  if (panel) panel->hibernate();                          // panel controller to deep sleep (the picture stays)
  digitalWrite(EPD_PWR, LOW); gpio_hold_en((gpio_num_t)EPD_PWR); gpio_deep_sleep_hold_en();   // and cut its power
  for (int p = 0; p < 22; p++) {
    if (!(wakeMask & (1ULL << p))) continue;
    rtc_gpio_init((gpio_num_t)p); rtc_gpio_set_direction((gpio_num_t)p, RTC_GPIO_MODE_INPUT_ONLY);
    rtc_gpio_pullup_en((gpio_num_t)p); rtc_gpio_pulldown_dis((gpio_num_t)p);
  }
  esp_sleep_enable_timer_wakeup(us);
#if defined(SOC_GPIO_SUPPORT_DEEPSLEEP_WAKEUP)
  esp_deep_sleep_enable_gpio_wakeup(wakeMask, ESP_GPIO_WAKEUP_GPIO_LOW);
#else
  esp_sleep_enable_ext1_wakeup(wakeMask, ESP_EXT1_WAKEUP_ALL_LOW);
#endif
  esp_deep_sleep_start();
}

void einkWakePinsRelease() {
  for (int p = 4; p <= 6; p++) rtc_gpio_deinit((gpio_num_t)p);
}

uint32_t einkWakeMask() {
#if defined(SOC_GPIO_SUPPORT_DEEPSLEEP_WAKEUP)
  return (uint32_t)esp_sleep_get_gpio_wakeup_status();
#else
  return (uint32_t)esp_sleep_get_ext1_wakeup_status();
#endif
}
#endif
