// Touch calibration for the E32R35T: any panel orientation, and bad taps refused. From Sentinel Alarm.
#include <cstdio>
#include "../src/touch_cal.h"
using touchcal::Map; using touchcal::Point;
static int fails = 0;
#define CHECK(cond, name) do { if (cond) printf("  ok   %s\n", name); else { printf("  FAIL %s\n", name); fails++; } } while (0)
int main() {
  const Point screen[4] = {{40, 40}, {440, 40}, {240, 280}, {240, 160}};
  for (int o = 0; o < 8; ++o) {
    auto panel = [o](Point p) {
      float u = p.x / 480, v = p.y / 320;
      if (o & 1) u = 1 - u;
      if (o & 2) v = 1 - v;
      if (o & 4) { float t = u; u = v; v = t; }
      return Point{300 + 3600 * u, 300 + 3600 * v};
    };
    Point raw[4];
    for (int i = 0; i < 4; ++i) raw[i] = panel(screen[i]);
    Map m;
    bool ok = touchcal::solve(raw, screen, m) && touchcal::verify(m, raw[3], screen[3], 2);
    for (int x = 0; x <= 480; x += 60)
      for (int y = 0; y <= 320; y += 40) {
        Point r = panel({(float)x, (float)y});
        int sx, sy; m.apply(r.x, r.y, sx, sy);
        ok = ok && std::abs(sx - x) <= 1 && std::abs(sy - y) <= 1;
      }
    CHECK(ok, "orientation maps to the screen");
    CHECK(!touchcal::verify(m, raw[0], screen[3], 30), "a fourth tap in the wrong place is caught");
  }
  Map m;
  const Point same[3] = {{2000, 2000}, {2010, 1990}, {1995, 2005}}, line[3] = {{500, 500}, {2000, 2000}, {3500, 3500}}, dead[3] = {{0, 0}, {0, 0}, {0, 0}};
  CHECK(!touchcal::solve(same, screen, m), "three taps on one spot refused");
  CHECK(!touchcal::solve(line, screen, m), "taps in a line refused");
  CHECK(!touchcal::solve(dead, screen, m), "touch panel not connected: refused");
  puts(fails ? "FAILED" : "ALL PASS");
  return fails ? 1 : 0;
}
