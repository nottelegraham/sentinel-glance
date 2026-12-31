// The Glance must get back on Wi-Fi by itself, however the connection was lost and however long the router is away.
#include <cstdio>
#include "../src/wifi_watch.h"
using namespace wifiwatch;

static int fails = 0;
#define CHECK(cond, name) do { if (cond) printf("  ok   %s\n", name); else { printf("  FAIL %s\n", name); fails++; } } while (0)

int main() {
  const uint32_t starts[] = {1000u, 0xFFFFF000u};
  for (uint32_t t0 : starts) {   // the second start makes the millisecond clock wrap mid-outage
    Watch w; int retry = 0, reset = 0; uint32_t first = 0;
    w.tick(t0, true, false);
    for (uint32_t t = 100; t <= 8u * 3600000u; t += 100) {   // router gone for 8 hours, the library never helps
      Action a = w.tick(t0 + t, false, false);
      if (a != NONE && !first) first = t;
      retry += a == RETRY; reset += a == RESET;
    }
    CHECK(first && first <= 4000, "first retry within 4 s of the drop");
    CHECK(retry + reset > 1400, "still trying after 8 hours");
    CHECK(reset > 300 && reset * 3 <= retry + 3, "every 4th try restarts the radio");
    CHECK(w.downFor(t0 + 60100) == 60000, "knows how long it has been down");
    CHECK(w.tick(t0 + 9u * 3600000u, true, false) == NONE && w.downFor(t0 + 9u * 3600000u) == 0, "stops once it is back");
    CHECK(w.tick(t0 + 9u * 3600000u + 100, false, false) == NONE && w.tick(t0 + 9u * 3600000u + 3200, false, false) == RETRY, "a second drop starts over");
  }
  { Watch w; bool early = false;
    for (uint32_t t = 0; t < 11900; t += 100) early |= w.tick(t, false, false) != NONE;
    CHECK(!early && !w.everUp(), "the join at power-on is left alone for 12 s");
    CHECK(w.tick(12100, false, false) == RETRY, "then it retries"); }
  { Watch w; int n = 0, reset = 0; w.tick(1, true, false);
    for (uint32_t t = 100; t <= 600000; t += 100) { Action a = w.tick(t, false, true); n += a != NONE; reset += a == RESET; }
    CHECK(n >= 9 && n <= 10 && !reset, "with a phone on the hotspot: once a minute, radio never restarted"); }
  { Quiet q; int kicks = 0; uint32_t ans = 0;
    for (uint32_t t = 0; t < 3600000; t += 1000) kicks += q.tick(t, true, 0);
    CHECK(!kicks, "nothing ever answered (not set up yet): leave Wi-Fi alone");
    for (uint32_t t = 0; t < 3600000; t += 1000) { if (t % 30000 == 0) ans++; kicks += q.tick(t, true, ans); }
    CHECK(!kicks, "answers coming in: leave Wi-Fi alone");
    uint32_t firstKick = 0;
    for (uint32_t t = 3600000; t < 3600000 + 6u * 3600000u; t += 1000) if (q.tick(t, true, ans)) { kicks++; if (!firstKick) firstKick = t - 3600000; }
    CHECK(firstKick >= 540000 && firstKick <= 600000, "everything silent for 10 minutes: rejoin");
    CHECK(kicks >= 6 && kicks <= 9, "then less and less often, down to hourly"); }
  puts(fails ? "FAILED" : "ALL PASS");
  return fails ? 1 : 0;
}
