// Sentinel Glance: E-Ink panel driver glue for the CrowPanel ESP32-S3 4.2" (UC8276 revision, GPIO 7 powers the panel).
#ifdef BOARD_EINK
#include <Arduino.h>
#include <SPI.h>
#include <GxEPD2_BW.h>
#include "eink_panel.h"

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
#endif
