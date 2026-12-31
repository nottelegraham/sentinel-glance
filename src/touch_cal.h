// Resistive touch calibration: maps raw touch-chip readings to screen pixels. Same code as Sentinel Alarm 1.9.5 (TouchCal.h).
// Plain C++ (no Arduino), tested in test/touch_cal_test.cpp.
#pragma once
#include <cmath>
#include <cstdlib>

namespace touchcal {

// x = a*rx + b*ry + c,  y = d*rx + e*ry + f. An affine map also covers panels whose touch layer is rotated or mirrored
// relative to the screen.
struct Map {
  float a = 0, b = 0, c = 0, d = 0, e = 0, f = 0;
  void apply(float rx, float ry, int& x, int& y) const {
    x = (int)lroundf(a * rx + b * ry + c);
    y = (int)lroundf(d * rx + e * ry + f);
  }
};

struct Point { float x, y; };

// Exact map from three taps. False when the taps are too close together or in a line (a double tap on one target, or a
// touch panel that isn't connected).
inline bool solve(const Point raw[3], const Point screen[3], Map& out) {
  const float det = (raw[1].x - raw[0].x) * (raw[2].y - raw[0].y) - (raw[2].x - raw[0].x) * (raw[1].y - raw[0].y);
  if (!std::isfinite(det) || std::fabs(det) < 400000.0f) return false;   // 12-bit readings; a good set is ~8 million
  auto row = [&](float s0, float s1, float s2, float& p, float& q, float& r) {
    p = ((s1 - s0) * (raw[2].y - raw[0].y) - (s2 - s0) * (raw[1].y - raw[0].y)) / det;
    q = ((s2 - s0) * (raw[1].x - raw[0].x) - (s1 - s0) * (raw[2].x - raw[0].x)) / det;
    r = s0 - p * raw[0].x - q * raw[0].y;
  };
  row(screen[0].x, screen[1].x, screen[2].x, out.a, out.b, out.c);
  row(screen[0].y, screen[1].y, screen[2].y, out.d, out.e, out.f);
  return true;
}

// The fourth tap checks the first three.
inline bool verify(const Map& m, const Point& raw, const Point& screen, int tolerancePx) {
  int x, y;
  m.apply(raw.x, raw.y, x, y);
  return std::abs(x - (int)screen.x) <= tolerancePx && std::abs(y - (int)screen.y) <= tolerancePx;
}

}  // namespace touchcal
