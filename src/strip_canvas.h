// Sentinel Glance: a drawing surface for a 480 x 320 screen on a board without PSRAM.
//
// All Glance screens are laid out on 320 x 240 (the Core2). This takes the same drawing calls and draws them at full
// 480 x 320 resolution: positions are stretched to fill the screen, circles stay round, and text uses the next larger
// font instead of being blown up, so nothing looks scaled.
//
// A full 480 x 320 frame needs 300 KB, far more than the board has. Each frame is drawn in 16 strips through one 19 KB
// buffer, and a strip is only sent to the screen when its pixels changed.
#pragma once
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <math.h>
#include <string.h>

class StripCanvas {
 public:
  static constexpr int W = 480, H = 320, STRIP = 20, STRIPS = H / STRIP;
  static_assert(H % STRIP == 0, "strips must cover the screen exactly");
  static constexpr float SX = 1.5f, SY = 4.0f / 3.0f;   // from the 320 x 240 layout; SY is also the size of round things

  explicit StripCanvas(lgfx::LovyanGFX* display) : sp_(display) {}

  bool begin() {
    sp_.setColorDepth(16);
    sp_.setPsram(false);
    return ok_ = sp_.createSprite(W, STRIP) != nullptr;
  }

  // Draws one frame. `draw` runs once per strip; `between` runs after each strip (the board reads its touch panel there).
  template <class Draw, class Between>
  void frame(Draw draw, Between between) {
    if (!ok_) return;
    for (int i = 0; i < STRIPS; i++) {
      top_ = i * STRIP;
      draw();
      uint32_t h = 2166136261u;
      const uint32_t* p = (const uint32_t*)sp_.getBuffer();
      for (size_t n = sp_.bufferLength() / 4; n; n--) h = (h ^ *p++) * 16777619u;
      if (!h) h = 1;                  // 0 means "not drawn yet"
      if (h != hash_[i]) { hash_[i] = h; sp_.pushSprite(0, top_); }
      between();
    }
  }
  void resendAll() { memset(hash_, 0, sizeof hash_); }

  // Around a round thing, x offsets from its centre must grow like its radius does, not like the wider screen.
  void anchor(int cx) { anchored_ = true; ax_ = cx; }
  void anchorOff() { anchored_ = false; }

  void setFont(const lgfx::IFont* f) {
    const lgfx::IFont* g = f;
    if (f == &fonts::Font0) g = &fonts::Font2;
    else if (f == &fonts::Font2) g = &fonts::FreeSans9pt7b;
    else if (f == &fonts::FreeSans9pt7b) g = &fonts::FreeSans12pt7b;
    else if (f == &fonts::FreeSansBold9pt7b) g = &fonts::FreeSansBold12pt7b;
    else if (f == &fonts::FreeSansBold12pt7b) g = &fonts::FreeSansBold18pt7b;
    else if (f == &fonts::FreeSansBold18pt7b) g = &fonts::FreeSansBold24pt7b;
    sp_.setFont(g);
  }
  void setTextColor(uint16_t c) { sp_.setTextColor(c); }
  void setTextDatum(lgfx::textdatum_t d) { sp_.setTextDatum(d); }
  int textWidth(const char* s) { return (int)ceilf(sp_.textWidth(s) / SX); }
  int fontHeight() { return (int)lroundf(sp_.fontHeight() / SY); }
  void drawString(const char* s, int x, int y) {
    if (hidden(Y(y) - 60, Y(y) + 60)) return;
    sp_.drawString(s, X(x), Y(y) - top_);
  }

  void fillScreen(uint16_t c) { sp_.fillSprite(c); }
  void fillRect(int x, int y, int w, int h, uint16_t c) { box(x, y, w, h, [&](int X0, int Y0, int WW, int HH) { sp_.fillRect(X0, Y0, WW, HH, c); }); }
  void fillRoundRect(int x, int y, int w, int h, int r, uint16_t c) { box(x, y, w, h, [&](int X0, int Y0, int WW, int HH) { sp_.fillRoundRect(X0, Y0, WW, HH, corner(r, WW, HH), c); }); }
  void drawRoundRect(int x, int y, int w, int h, int r, uint16_t c) { box(x, y, w, h, [&](int X0, int Y0, int WW, int HH) { sp_.drawRoundRect(X0, Y0, WW, HH, corner(r, WW, HH), c); }); }
  void drawFastHLine(int x, int y, int w, uint16_t c) {
    if (!hidden(Y(y), Y(y))) sp_.fillRect(X(x), Y(y) - top_, X(x + w) - X(x), 1, c);
  }
  void fillCircle(float x, float y, float r, uint16_t c) { round(y, r, [&](int R) { sp_.fillCircle(X(x), Y(y) - top_, R, c); }); }
  void drawCircle(float x, float y, float r, uint16_t c) { round(y, r, [&](int R) { sp_.drawCircle(X(x), Y(y) - top_, R, c); }); }
  void fillArc(int x, int y, int r0, int r1, float a0, float a1, uint16_t c) {
    round(y, max2(r0, r1), [&](int) { sp_.fillArc(X(x), Y(y) - top_, (int)lroundf(r0 * SY), (int)lroundf(r1 * SY), a0, a1, c); });
  }
  void drawWideLine(float x0, float y0, float x1, float y1, float r, uint16_t c) {
    float R = r * SY;
    int lo = (int)floorf(min2(y0, y1) * SY - R - 2), hi = (int)ceilf(max2(y0, y1) * SY + R + 2);
    if (!hidden(lo, hi)) sp_.drawWideLine(X(x0), Y(y0) - top_, X(x1), Y(y1) - top_, R, c);
  }

 private:
  static float min2(float a, float b) { return a < b ? a : b; }
  static float max2(float a, float b) { return a > b ? a : b; }
  int X(float x) const { return (int)lroundf(anchored_ ? ax_ * SX + (x - ax_) * SY : x * SX); }
  static int Y(float y) { return (int)lroundf(y * SY); }
  bool hidden(int y0, int y1) const { return y1 < top_ || y0 >= top_ + STRIP; }
  static int corner(int r, int w, int h) { int R = (int)lroundf(r * SY), m = (w < h ? w : h) / 2; return R > m ? m : R; }
  template <class F> void box(int x, int y, int w, int h, F f) {
    if (w <= 0 || h <= 0) return;
    int x0 = X(x), y0 = Y(y), x1 = X(x + w), y1 = Y(y + h);   // edges, not sizes, are rounded: neighbours stay flush
    if (x1 <= x0) x1 = x0 + 1;
    if (y1 <= y0) y1 = y0 + 1;
    if (!hidden(y0, y1 - 1)) f(x0, y0 - top_, x1 - x0, y1 - y0);
  }
  template <class F> void round(float y, float r, F f) {
    int R = (int)lroundf(r * SY);
    if (!hidden(Y(y) - R - 1, Y(y) + R + 1)) f(R);
  }

  lgfx::LGFX_Sprite sp_;
  bool ok_ = false, anchored_ = false;
  int top_ = 0, ax_ = 0;
  uint32_t hash_[STRIPS] = {};
};
