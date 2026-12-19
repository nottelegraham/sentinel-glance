// What a tile should say and how worried it should look, decided without any display code.
// The renderers (Core2, touchscreen, e-paper) only draw what this returns, so all three agree.
#pragma once
#include <cmath>
#include <cstdio>
#include <cstring>
#include "layout.h"

namespace layout {

enum Status : uint8_t {
  ST_OK = 0,
  ST_LOW,      // below the local low limit
  ST_HIGH,     // above the local high limit
  ST_ALARM,    // the controller itself reports an alarm for this value
  ST_STALE,    // last good read is older than the stale limit
  ST_NODATA,   // never read, or the last read failed
};

constexpr uint32_t STALE_AFTER_SEC = 300;

// Severity for picking the worst tile on a screen, or for the alarm light. Higher is worse.
inline int severity(Status s) {
  switch (s) {
    case ST_ALARM: return 4;
    case ST_LOW: case ST_HIGH: return 3;
    case ST_NODATA: return 2;
    case ST_STALE: return 1;
    default: return 0;
  }
}
inline bool isAlarm(Status s) { return s == ST_ALARM || s == ST_LOW || s == ST_HIGH; }

inline double shownValue(const Source& s, double raw) { return raw / (s.scale > 0 ? s.scale : 1.0); }

// "7.98", "78.4", "--" when there is nothing to show. A pump percentage is clamped to 0 to 100.
inline void formatValue(const Source& s, bool have, double raw, char* out, size_t n) {
  if (!n) return;
  if (!have || !std::isfinite(raw)) { snprintf(out, n, "--"); return; }
  double v = shownValue(s, raw);
  if (s.kind == K_PUMP && !strcmp(s.unit, "%")) v = v < 0 ? 0 : (v > 100 ? 100 : v);
  snprintf(out, n, "%.*f", s.decimals > 3 ? 3 : s.decimals, v);
}

// Age is seconds since the last good read; haveValue is false until there has been one.
inline Status statusFor(const Source& s, bool haveValue, double raw, uint32_t ctrlAlarmMask, uint32_t ageSec) {
  if (!haveValue || !std::isfinite(raw)) return ST_NODATA;
  if (ageSec > STALE_AFTER_SEC) return ST_STALE;
  if (s.kind == K_REG && (ctrlAlarmMask & s.alarmMask)) return ST_ALARM;
  double v = shownValue(s, raw);
  if (s.hasLow && v < s.low) return ST_LOW;
  if (s.hasHigh && v > s.high) return ST_HIGH;
  return ST_OK;
}

// Bar fill, 0 to 1, for a bar tile. Uses the container size for pumps and the limits otherwise.
inline float barFraction(const Source& s, bool have, double raw) {
  if (!have || !std::isfinite(raw)) return 0;
  double v = shownValue(s, raw), lo, hi;
  if (s.kind == K_PUMP && !strcmp(s.unit, "%")) { lo = 0; hi = 100; }
  else if (s.kind == K_PUMP && s.capacityML) { v = raw; lo = 0; hi = s.capacityML; }
  else if (s.hasLow && s.hasHigh) { lo = s.low; hi = s.high; }
  else return 0;
  if (hi <= lo) return 0;
  double f = (v - lo) / (hi - lo);
  return (float)(f < 0 ? 0 : (f > 1 ? 1 : f));
}

}  // namespace layout
