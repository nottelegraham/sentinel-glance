// Plays a finger on the E32R35T's touch panel: first-start setup, taps, swipes, the 5 second hold and saved calibration.
#include <cstdio>
#include "../src/touch_e35.h"
uint32_t fakeMs = 1000;
std::map<std::string, std::string> fakeNvs;
constexpr int E35Touch::TARGET_X[4], E35Touch::TARGET_Y[4];
static int fails = 0;
#define CHECK(cond, name) do { if (cond) printf("  ok   %s\n", name); else { printf("  FAIL %s\n", name); fails++; } } while (0)

static bool finger = false; static float fx, fy;   // layout coordinates
static bool panel(touchcal::Point& p) {            // a panel that is rotated and mirrored
  if (!finger) return false;
  p = {300 + 3600 * (1 - fy / 240), 300 + 3600 * (fx / 320)};
  return true;
}
struct Seen { int click = 0, flick = 0, x = 0, y = 0, dx = 0; };
static void run(E35Touch& t, uint32_t ms, Seen& s) {
  for (uint32_t e = fakeMs + ms; fakeMs < e; fakeMs += 10) {
    if (fakeMs % 200 < 100) { t.sample(); continue; }   // half the time the board is busy drawing: only sample() runs
    t.poll();
    if (t.d.wasClicked()) { s.click++; s.x = t.d.x; s.y = t.d.y; }
    if (t.d.wasFlicked()) { s.flick++; s.dx = t.d.distanceX(); }
  }
}
static Seen tap(E35Touch& t, float x, float y, uint32_t ms = 80) { Seen s; fx = x; fy = y; finger = true; run(t, ms, s); finger = false; run(t, 300, s); return s; }

int main() {
  E35Touch t; t.begin(panel);
  CHECK(t.calOn && !t.calibrated, "first start opens touch setup");
  Seen n; run(t, 31000, n);
  CHECK(!t.calOn, "nobody there for 30 s: carries on without it");
  tap(t, 100, 100);
  CHECK(t.calOn && t.calStep == 0, "any tap comes back to touch setup");
  for (int i = 0; i < 4; i++) tap(t, 160, 120);
  CHECK(t.calOn && t.calRetry && !t.calibrated, "four taps on one spot: asks again");
  for (int i = 0; i < 4; i++) { Seen s = tap(t, E35Touch::TARGET_X[i], E35Touch::TARGET_Y[i]); fails += s.click; }
  CHECK(t.calibrated && !t.calOn, "four good taps finish it");
  Seen s = tap(t, 20, 15);
  CHECK(s.click == 1 && std::abs(s.x - 20) <= 1 && std::abs(s.y - 15) <= 1, "a tap lands where the finger is, once");
  int hit = 0; for (int i = 0; i < 40; i++) hit += tap(t, 200, 180, 60).click == 1;
  CHECK(hit == 40, "quick taps are not lost while a frame is drawn");
  Seen f; fx = 250; fy = 120; finger = true; run(t, 60, f); for (int i = 0; i < 10; i++) { fx -= 12; run(t, 20, f); } finger = false; run(t, 200, f);
  CHECK(f.flick == 1 && !f.click && f.dx < -90, "a swipe left is a swipe, not a tap");
  Seen h = tap(t, 160, 120, 5600);
  CHECK(t.calOn && !h.click, "holding still for 5 s starts touch setup again");
  run(t, 31000, h);
  CHECK(!t.calOn && t.calibrated, "left alone, the old calibration stays");
  E35Touch again; again.begin(panel);
  CHECK(again.calibrated && !again.calOn && tap(again, 300, 220).x == 300, "calibration survives a restart");
  puts(fails ? "FAILED" : "ALL PASS");
  return fails ? 1 : 0;
}
