// Home Assistant dashboard: what to ask Home Assistant for, how to read the answer, and how to work out
// "days left" from a week of history. Pure logic (no network, no display) so it also builds on a PC for tests.
#pragma once
#include <ArduinoJson.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace hadash {

constexpr int PUMPS = 5;   // pumps 1, 2, 3, 4 and 6. Pump 5 is never shown.
struct Pump { const char* name; const char* entity; uint32_t capML; };
inline const Pump& pump(int i) {
  static const Pump p[PUMPS] = {
    {"Calcium",    "sensor.ghl_doser_calcium_volume",    2000},
    {"NaOH",       "sensor.ghl_doser_naoh_volume",       3800},
    {"Kalk",       "sensor.ghl_doser_kalk_volume",       22712},
    {"Easy Trace", "sensor.ghl_doser_easy_trace_volume", 2000},
    {"New water",  "sensor.ghl_doser_change_new_volume", 56800},
  };
  return p[i];
}
constexpr int PUMP_NAOH = 1;
constexpr float NAOH_ML_PER_DAY = 48.0f;   // NaOH is dosed by hand-set schedule: use the known dose, not history
constexpr float LOW_PCT = 20.0f;           // any container turns amber below this

// ---- what to read ------------------------------------------------------------------------------------
constexpr const char* E_TANK = "sensor.main_reef_ghl_im100_tank_temperature";
constexpr const char* E_PH = "sensor.main_reef_ghl_im100_ph";
constexpr const char* E_ALK = "sensor.aquarinokh_alkalinity";
constexpr const char* E_HEATER = "switch.tp_link_power_strip_67fb_plug_1";
constexpr const char* E_STRIP_W = "sensor.tp_link_power_strip_67fb_current_consumption";
constexpr const char* E_ROOM_T = "sensor.craft_room_whole_house_fan_rf_controller_scd41_temperature";
constexpr const char* E_ROOM_RH = "sensor.craft_room_whole_house_fan_rf_controller_scd41_humidity";
constexpr const char* E_CO2 = "sensor.craft_room_whole_house_fan_rf_controller_co2";
constexpr const char* E_LOAD = "sensor.mpp_solar_pip_812lv_ms_ac_output_active_power";
constexpr const char* E_BATTERY = "sensor.fd_26_cc_d5_2f_2f_battery";
constexpr const char* E_FAN = "input_boolean.whole_house_fan_running";
constexpr const char* E_WEATHER = "weather.forecast_home";

struct Values {
  float tank, ph, alk, stripW, roomT, roomRh, co2, load, battery, wxTemp;
  float pct[PUMPS];
  int heater;          // 1 on, 0 off, -1 unknown
  int fan;             // whole house fan running: 1 yes, 0 no, -1 unknown
  char wx[24];         // Home Assistant weather state, e.g. "partlycloudy"
  Values() : tank(NAN), ph(NAN), alk(NAN), stripW(NAN), roomT(NAN), roomRh(NAN), co2(NAN), load(NAN), battery(NAN), wxTemp(NAN), heater(-1), fan(-1) {
    for (int i = 0; i < PUMPS; i++) pct[i] = NAN;
    wx[0] = 0;
  }
};

// The Jinja template that returns every value in one answer. A value that is missing or "unavailable" comes back as null.
inline std::string templateText() {
  auto f = [](const char* e) { return std::string("states('") + e + "') | float(none)"; };
  std::string t = std::string("{% set w = '") + E_WEATHER + "' %}{{ {\n";
  t += "\"tank\": " + f(E_TANK) + ",\n\"ph\": " + f(E_PH) + ",\n\"alk\": " + f(E_ALK) + ",\n";
  t += std::string("\"heat\": states('") + E_HEATER + "'),\n\"strip\": " + f(E_STRIP_W) + ",\n";
  t += "\"rt\": " + f(E_ROOM_T) + ",\n\"rh\": " + f(E_ROOM_RH) + ",\n\"co2\": " + f(E_CO2) + ",\n";
  t += "\"load\": " + f(E_LOAD) + ",\n\"bat\": " + f(E_BATTERY) + ",\n";
  t += std::string("\"fan\": states('") + E_FAN + "'),\n\"wx\": states(w),\n\"wt\": state_attr(w, 'temperature') | float(none),\n\"d\": [";
  for (int i = 0; i < PUMPS; i++) { t += f(pump(i).entity); if (i < PUMPS - 1) t += ", "; }
  t += "]\n} | tojson }}";
  return t;
}

// Request body for POST /api/template. Returns the length, or 0 if it does not fit.
inline size_t buildRequest(char* out, size_t n) {
  JsonDocument d;
  std::string t = templateText();
  d["template"] = t;
  size_t len = measureJson(d);
  if (len + 1 > n) return 0;
  return serializeJson(d, out, n);
}

inline float num(JsonVariantConst v) { return v.is<float>() ? v.as<float>() : NAN; }

inline bool parse(const char* json, Values& out) {
  JsonDocument d;
  if (deserializeJson(d, json) != DeserializationError::Ok || !d.is<JsonObject>()) return false;
  Values v;
  v.tank = num(d["tank"]); v.ph = num(d["ph"]); v.alk = num(d["alk"]);
  v.stripW = num(d["strip"]); v.roomT = num(d["rt"]); v.roomRh = num(d["rh"]); v.co2 = num(d["co2"]);
  v.load = num(d["load"]); v.battery = num(d["bat"]); v.wxTemp = num(d["wt"]);
  const char* h = d["heat"] | "";
  v.heater = !strcmp(h, "on") ? 1 : (!strcmp(h, "off") ? 0 : -1);
  const char* fn = d["fan"] | "";
  v.fan = !strcmp(fn, "on") ? 1 : (!strcmp(fn, "off") ? 0 : -1);
  snprintf(v.wx, sizeof v.wx, "%s", (const char*)(d["wx"] | ""));
  JsonArrayConst a = d["d"];
  for (int i = 0; i < PUMPS && i < (int)a.size(); i++) v.pct[i] = num(a[i]);
  out = v;
  return true;
}

// Home Assistant weather state → a short word for the status bar.
inline void weatherLabel(const char* s, char* out, size_t n) {
  struct M { const char* k; const char* v; };
  static const M m[] = {{"clear-night", "Clear"}, {"sunny", "Sunny"}, {"partlycloudy", "P. cloudy"}, {"cloudy", "Cloudy"},
    {"rainy", "Rain"}, {"pouring", "Rain"}, {"snowy", "Snow"}, {"snowy-rainy", "Sleet"}, {"fog", "Fog"}, {"hail", "Hail"},
    {"lightning", "Storm"}, {"lightning-rainy", "Storm"}, {"windy", "Windy"}, {"windy-variant", "Windy"}, {"exceptional", "Alert"}};
  for (const M& e : m) if (!strcmp(s, e.k)) { snprintf(out, n, "%s", e.v); return; }
  snprintf(out, n, "%.9s", s);
}

// ---- days left ---------------------------------------------------------------------------------------
// Fraction (0..1) of a ring for value v between lo and hi.
inline float ringFrac(float v, float lo, float hi) {
  if (std::isnan(v) || !(hi > lo)) return 0;
  float f = (v - lo) / (hi - lo);
  return f < 0 ? 0 : (f > 1 ? 1 : f);
}

// Days until the container is empty. INFINITY when use is negligible (under 0.05 % of the container a day).
inline float daysLeft(float pct, uint32_t capML, float mlPerDay) {
  if (std::isnan(pct) || std::isnan(mlPerDay) || !capML) return NAN;
  if (mlPerDay < 0.0005f * capML) return INFINITY;
  return (pct / 100.0f * capML) / mlPerDay;
}

inline void formatDays(float d, char* out, size_t n) {
  if (std::isnan(d)) snprintf(out, n, "-- d left");
  else if (std::isinf(d) || d >= 99) snprintf(out, n, "99+ d");
  else if (d < 1) snprintf(out, n, "<1 d left");
  else snprintf(out, n, "%d d left", (int)d);
}

inline int64_t civilDays(int y, unsigned m, unsigned d) {   // days since 1970-01-01
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int64_t)doe - 719468;
}

// "2026-12-13T14:00:00.123456+00:00" → seconds since 1970 (Home Assistant answers in UTC).
inline bool parseIso(const char* s, int64_t& t) {
  int Y, M, D, h, m, sec;
  if (sscanf(s, "%d-%d-%dT%d:%d:%d", &Y, &M, &D, &h, &m, &sec) != 6) return false;
  t = civilDays(Y, (unsigned)M, (unsigned)D) * 86400 + h * 3600 + m * 60 + sec;
  return true;
}

// Reads one /api/history/period answer byte by byte (it is large) and adds up how much each doser
// container went DOWN. Refills (rises) are ignored. Answer shape: [[{entity_id,state,...},{state,last_changed},...],[...]]
struct HistFeed {
  float prev[PUMPS], dec[PUMPS];
  int64_t firstTs[PUMPS];
  int count[PUMPS];

  HistFeed() { reset(); }
  void reset() {
    for (int i = 0; i < PUMPS; i++) { prev[i] = NAN; dec[i] = 0; firstTs[i] = 0; count[i] = 0; }
    depth = 0; inStr = esc = armed = haveStr = false; tl = 0; cur = -1; pend = NAN; pendTs = 0;
  }

  void feed(char c) {
    if (inStr) {
      if (esc) { esc = false; push(c); }
      else if (c == '\\') esc = true;
      else if (c == '"') { inStr = false; endString(); }
      else push(c);
      return;
    }
    switch (c) {
      case '"': inStr = true; tl = 0; break;
      case '[': depth++; if (depth == 2) { cur = -1; pend = NAN; pendTs = 0; } break;
      case ']': depth--; break;
      case ':': if (haveStr) { snprintf(key, sizeof key, "%s", last); armed = true; } break;
      case ',': case '{': case '}': armed = false; haveStr = false; break;
      default: break;
    }
  }
  void feed(const char* p, size_t n) { for (size_t i = 0; i < n; i++) feed(p[i]); }

  // Millilitres a day, over the time the history covers (at most 7 days, at least 1). NaN = no usable history.
  float mlPerDay(int i, int64_t nowTs) const {
    if (count[i] < 1) return NAN;
    double days = 7.0;
    if (firstTs[i] > 0 && nowTs > firstTs[i]) days = (double)(nowTs - firstTs[i]) / 86400.0;
    if (days > 7.0) days = 7.0;
    if (days < 1.0) days = 1.0;
    return (float)(dec[i] / 100.0 * pump(i).capML / days);
  }

 private:
  int depth; bool inStr, esc, armed, haveStr;
  char tok[72], key[72], last[72];
  int tl, cur;
  float pend; int64_t pendTs;

  void push(char c) { if (tl < (int)sizeof tok - 1) tok[tl++] = c; }
  void state(int i, float v) {
    if (!std::isnan(prev[i]) && v < prev[i]) dec[i] += prev[i] - v;
    prev[i] = v; count[i]++;
  }
  void endString() {
    tok[tl] = 0;
    if (!armed) { snprintf(last, sizeof last, "%s", tok); haveStr = true; return; }
    armed = false; haveStr = false;
    if (!strcmp(key, "entity_id")) {
      cur = -1;
      for (int i = 0; i < PUMPS; i++) if (!strcmp(tok, pump(i).entity)) cur = i;
      if (cur >= 0) {
        prev[cur] = NAN;
        if (!std::isnan(pend)) state(cur, pend);
        if (pendTs && !firstTs[cur]) firstTs[cur] = pendTs;
      }
    } else if (!strcmp(key, "state")) {
      char* end = nullptr;
      float v = strtof(tok, &end);
      bool ok = tl > 0 && end && *end == 0 && !std::isnan(v);
      if (ok) { if (cur >= 0) state(cur, v); else pend = v; }
    } else if (!strcmp(key, "last_changed")) {
      int64_t t;
      if (parseIso(tok, t)) { if (cur >= 0) { if (!firstTs[cur]) firstTs[cur] = t; } else if (!pendTs) pendTs = t; }
    }
  }
};

}  // namespace hadash
