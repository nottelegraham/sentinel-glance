// Sentinel Glance: E-Ink bring-up test for the Elecrow CrowPanel 4.2" (400x300, SSD1683, no green sticker).
// Draws a test screen, then updates a counter every 10 s so you can see partial refresh working.
#include <Arduino.h>
#include <SPI.h>
#include <GxEPD2_BW.h>
#include <Fonts/FreeSansBold18pt7b.h>
#include <Fonts/FreeSans12pt7b.h>

#define EPD_PWR   7    // panel power enable
#define EPD_CS    45
#define EPD_DC    46
#define EPD_RST   47
#define EPD_BUSY  48
#define EPD_SCK   12
#define EPD_MOSI  11

GxEPD2_BW<GxEPD2_420_GYE042A87, GxEPD2_420_GYE042A87::HEIGHT>
    display(GxEPD2_420_GYE042A87(EPD_CS, EPD_DC, EPD_RST, EPD_BUSY));

static void drawFrame() {
  display.fillScreen(GxEPD_WHITE);
  display.drawRect(0, 0, 400, 300, GxEPD_BLACK);
  display.drawRect(3, 3, 394, 294, GxEPD_BLACK);
  display.fillRect(3, 3, 394, 50, GxEPD_BLACK);
  display.setTextColor(GxEPD_WHITE);
  display.setFont(&FreeSansBold18pt7b);
  display.setCursor(14, 40);
  display.print("Sentinel Glance");
  display.setTextColor(GxEPD_BLACK);
  display.setFont(&FreeSans12pt7b);
  display.setCursor(14, 90);  display.print("E-Ink bring-up test");
  display.setCursor(14, 120); display.print("400 x 300, black / white");
  display.setCursor(14, 150); display.print("If you can read this, the");
  display.setCursor(14, 175); display.print("panel and pins are right.");
  display.setCursor(14, 250); display.print("Update count:");
}

static void drawCounter(uint32_t n) {
  display.setFont(&FreeSansBold18pt7b);
  display.setTextColor(GxEPD_BLACK);
  display.setCursor(190, 255);
  display.print(n);
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.println("\nSentinel Glance E-Ink bring-up");
  pinMode(EPD_PWR, OUTPUT);
  digitalWrite(EPD_PWR, HIGH);
#ifdef EPD_PWR_MAIN
  pinMode(EPD_PWR_MAIN, OUTPUT);   // the green-sticker revision also needs this
  digitalWrite(EPD_PWR_MAIN, HIGH);
#endif
  delay(200);
  SPI.begin(EPD_SCK, -1, EPD_MOSI, EPD_CS);
  display.init(115200, true, 50, false);
  display.setRotation(0);
  display.setFullWindow();
  display.firstPage();
  do { drawFrame(); drawCounter(0); } while (display.nextPage());
  Serial.println("full refresh done");
}

void loop() {
  static uint32_t n = 0;
  delay(10000);
  n++;
  display.setPartialWindow(180, 215, 210, 50);
  display.firstPage();
  do { display.fillScreen(GxEPD_WHITE); drawCounter(n); } while (display.nextPage());
  Serial.printf("partial refresh %lu\n", (unsigned long)n);
}
