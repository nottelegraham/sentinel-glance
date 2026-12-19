#include "../src/layout_eval.h"
#include <cstdio>

using namespace layout;

static int fails = 0;
#define CHECK(cond, name) do { if (cond) printf("  ok   %s\n", name); else { printf("  FAIL %s\n", name); fails++; } } while (0)

static Source make(int kind, float scale, int dec, const char* unit) {
  Source s;
  memset(&s, 0, sizeof s);
  s.kind = (uint8_t)kind; s.scale = scale; s.decimals = (uint8_t)dec;
  strcpy(s.unit, unit);
  return s;
}

int main() {
  char t[16];

  puts("formatting");
  Source ph = make(K_REG, 100, 2, "");
  formatValue(ph, true, 798, t, sizeof t);
  CHECK(!strcmp(t, "7.98"), "pH 798 / 100 = 7.98");
  Source temp = make(K_REG, 10, 1, "F");
  formatValue(temp, true, 784, t, sizeof t);
  CHECK(!strcmp(t, "78.4"), "temperature one decimal");
  formatValue(temp, false, 0, t, sizeof t);
  CHECK(!strcmp(t, "--"), "no value reads --");
  formatValue(temp, true, NAN, t, sizeof t);
  CHECK(!strcmp(t, "--"), "NaN reads --");
  Source zeroScale = make(K_REG, 0, 1, "");
  formatValue(zeroScale, true, 5, t, sizeof t);
  CHECK(!strcmp(t, "5.0"), "a zero scale is treated as 1");
  Source pct = make(K_PUMP, 50, 0, "%");
  pct.capacityML = 5000;
  formatValue(pct, true, 2500, t, sizeof t);
  CHECK(!strcmp(t, "50"), "pump 2500 mL of 5000 = 50 %");
  formatValue(pct, true, 9999, t, sizeof t);
  CHECK(!strcmp(t, "100"), "percent clamps at 100");
  formatValue(pct, true, -20, t, sizeof t);
  CHECK(!strcmp(t, "0"), "percent clamps at 0");
  char tiny[3];
  formatValue(ph, true, 798, tiny, sizeof tiny);
  CHECK(strlen(tiny) == 2, "output is cut to fit, not overrun");

  puts("status");
  ph.hasLow = true; ph.low = 7.9f; ph.hasHigh = true; ph.high = 8.4f; ph.alarmMask = 1;
  CHECK(statusFor(ph, true, 820, 0, 10) == ST_OK, "inside limits");
  CHECK(statusFor(ph, true, 780, 0, 10) == ST_LOW, "below low");
  CHECK(statusFor(ph, true, 850, 0, 10) == ST_HIGH, "above high");
  CHECK(statusFor(ph, true, 820, 1, 10) == ST_ALARM, "controller alarm bit matches");
  CHECK(statusFor(ph, true, 820, 2, 10) == ST_OK, "other sensor's alarm bit is ignored");
  CHECK(statusFor(ph, true, 780, 1, 10) == ST_ALARM, "controller alarm outranks a local limit");
  CHECK(statusFor(ph, false, 0, 0, 0) == ST_NODATA, "never read");
  CHECK(statusFor(ph, true, NAN, 0, 0) == ST_NODATA, "failed read");
  CHECK(statusFor(ph, true, 820, 0, STALE_AFTER_SEC + 1) == ST_STALE, "old value is stale");
  CHECK(statusFor(ph, true, 820, 0, STALE_AFTER_SEC) == ST_OK, "exactly at the limit is not stale yet");
  CHECK(statusFor(ph, true, 780, 1, 9999) == ST_STALE, "stale beats an old alarm: do not trust old data");
  Source ap = make(K_APEX, 1, 1, "F");
  ap.alarmMask = 1;
  CHECK(statusFor(ap, true, 78, 1, 5) == ST_OK, "alarm mask applies to register sources only");

  puts("severity");
  CHECK(severity(ST_ALARM) > severity(ST_LOW) && severity(ST_LOW) > severity(ST_NODATA) &&
        severity(ST_NODATA) > severity(ST_STALE) && severity(ST_STALE) > severity(ST_OK), "alarm > limit > no data > stale > ok");
  CHECK(isAlarm(ST_ALARM) && isAlarm(ST_LOW) && isAlarm(ST_HIGH) && !isAlarm(ST_STALE) && !isAlarm(ST_NODATA) && !isAlarm(ST_OK), "which statuses count as alarms");

  puts("bars");
  CHECK(barFraction(pct, true, 2500) == 0.5f, "percent pump half full");
  CHECK(barFraction(pct, true, 99999) == 1.0f, "clamped at full");
  CHECK(barFraction(pct, false, 0) == 0, "no data is empty");
  Source ml = make(K_PUMP, 1, 0, "mL");
  ml.capacityML = 4000;
  CHECK(barFraction(ml, true, 1000) == 0.25f, "mL pump against container size");
  Source lim = make(K_REG, 10, 1, "F");
  lim.hasLow = true; lim.low = 76; lim.hasHigh = true; lim.high = 80;
  CHECK(barFraction(lim, true, 780) == 0.5f, "limits give the bar its range");
  Source bare = make(K_REG, 1, 0, "");
  CHECK(barFraction(bare, true, 5) == 0, "no range, empty bar");

  printf("%s (%d failed)\n", fails ? "SOME FAILED" : "ALL PASS", fails);
  return fails ? 1 : 0;
}
