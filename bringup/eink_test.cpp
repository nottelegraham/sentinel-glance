// Sentinel Glance: E-Ink bring-up test for the Elecrow CrowPanel 4.2" (400x300).
// This board comes in two panel revisions (SSD1683 and UC8276C) and different power-pin needs.
// The test tries every known combination in turn and labels each one on the screen, so you can
// see which one works. Serial output goes to the board's USB-UART at 115200.
#include <Arduino.h>
#include <SPI.h>
#include <GxEPD2_BW.h>
#include <Fonts/FreeSansBold18pt7b.h>
#include <Fonts/FreeSans12pt7b.h>

#define EPD_PWR   7
#define EPD_PWR2  41
#define EPD_CS    45
#define EPD_DC    46
#define EPD_RST   47
#define EPD_BUSY  48
#define EPD_SCK   12
#define EPD_MOSI  11

template <typename Cls>
static void tryVariant(int n, const char* name, bool pwr2) {
  Serial.printf("\n== variant %d: %s, GPIO41 %s ==\n", n, name, pwr2 ? "HIGH" : "untouched");
  pinMode(EPD_PWR, OUTPUT);  digitalWrite(EPD_PWR, HIGH);
  if (pwr2) { pinMode(EPD_PWR2, OUTPUT); digitalWrite(EPD_PWR2, HIGH); }
  delay(300);
  pinMode(EPD_BUSY, INPUT);
  Serial.printf("BUSY before init: %d\n", digitalRead(EPD_BUSY));
  SPI.end();
  SPI.begin(EPD_SCK, -1, EPD_MOSI, EPD_CS);
  auto* d = new GxEPD2_BW<Cls, Cls::HEIGHT>(Cls(EPD_CS, EPD_DC, EPD_RST, EPD_BUSY));
  d->init(115200, true, 50, false);
  Serial.printf("BUSY after init: %d\n", digitalRead(EPD_BUSY));
  d->setRotation(0);
  d->setFullWindow();
  d->firstPage();
  do {
    d->fillScreen(GxEPD_WHITE);
    d->drawRect(0, 0, 400, 300, GxEPD_BLACK);
    d->fillRect(0, 0, 400, 56, GxEPD_BLACK);
    d->setTextColor(GxEPD_WHITE);
    d->setFont(&FreeSansBold18pt7b);
    d->setCursor(12, 40);
    d->printf("VARIANT %d", n);
    d->setTextColor(GxEPD_BLACK);
    d->setFont(&FreeSans12pt7b);
    d->setCursor(12, 100); d->print(name);
    d->setCursor(12, 135); d->print(pwr2 ? "GPIO 7 + GPIO 41 on" : "GPIO 7 on");
    d->setCursor(12, 200); d->print("Sentinel Glance E-Ink test");
  } while (d->nextPage());
  Serial.println("drawn");
  d->hibernate();
  delete d;
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\nSentinel Glance E-Ink bring-up (variant sweep)");
  tryVariant<GxEPD2_420_GYE042A87>(1, "SSD1683 (GYE042A87)", false);
  delay(4000);
  tryVariant<GxEPD2_420_GYE042A87>(2, "SSD1683 (GYE042A87)", true);
  delay(4000);
  tryVariant<GxEPD2_420_SE0420NQ04>(3, "UC8276 (SE0420NQ04)", true);
  delay(4000);
  tryVariant<GxEPD2_420_SE0420NQ04>(4, "UC8276 (SE0420NQ04)", false);
  delay(4000);
  tryVariant<GxEPD2_420_GDEY042T81>(5, "SSD1683 (GDEY042T81)", false);
  Serial.println("\nsweep done");
}

void loop() { delay(1000); }
