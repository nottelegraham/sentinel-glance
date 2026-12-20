// Host tests for the Home Assistant dashboard logic.
#include <cstdio>
#include "../src/ha_dash.h"
using namespace hadash;

static int fails = 0;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL: %s\n", m); fails++; } } while (0)

int main() {
  puts("request");
  {
    std::string t = templateText();
    for (int i = 0; i < PUMPS; i++) CHECK(t.find(pump(i).entity) != std::string::npos, "template asks for each pump");
    CHECK(t.find(E_FAN) != std::string::npos, "template asks for the fan");
    CHECK(t.find(E_TANK) != std::string::npos && t.find(E_PH) != std::string::npos && t.find(E_ALK) != std::string::npos, "template asks for tank, pH, alk");
    CHECK(t.find("sensor.ghl_doser_") != std::string::npos, "doser entities present");
    CHECK(t.find("pump5") == std::string::npos && t.find("_5_") == std::string::npos, "no pump 5");
    char body[2048];
    size_t n = buildRequest(body, sizeof body);
    CHECK(n > 100 && n < 2000, "request body fits");
    JsonDocument d;
    CHECK(deserializeJson(d, body) == DeserializationError::Ok && d["template"].is<const char*>(), "body is JSON with a template");
    CHECK(strstr(d["template"].as<const char*>(), "tojson") != nullptr, "template ends with tojson");
    char tiny[20];
    CHECK(buildRequest(tiny, sizeof tiny) == 0, "too small a buffer is refused");
  }

  puts("answer");
  {
    const char* a = "{\"tank\": 77.7, \"ph\": 8.22, \"alk\": 7.02, \"heat\": \"off\", \"fan\": \"on\", \"strip\": 118.4, \"rt\": 72.1, \"rh\": 48, \"co2\": 438, "
                    "\"load\": 412, \"bat\": 96, \"wx\": \"partlycloudy\", \"wt\": 38.0, \"d\": [62.0, 48, 19.1, null, 74]}\n";
    Values v;
    CHECK(parse(a, v), "answer parses");
    auto near = [](float a, float b) { return fabsf(a - b) < 0.001f; };
    CHECK(near(v.tank, 77.7f) && near(v.ph, 8.22f) && near(v.alk, 7.02f) && near(v.co2, 438) && near(v.load, 412) && near(v.battery, 96), "numbers read");
    CHECK(v.fan == 1, "fan running");
    CHECK(v.heater == 0 && fabsf(v.stripW - 118.4f) < 0.001f, "heater off, strip watts");
    CHECK(v.pct[0] == 62 && v.pct[1] == 48 && std::isnan(v.pct[3]) && v.pct[4] == 74, "doser percents, null stays NaN");
    char w[16]; weatherLabel(v.wx, w, sizeof w);
    CHECK(!strcmp(w, "P. cloudy"), "weather word");
    weatherLabel("mystery-weather-x", w, sizeof w);
    CHECK(!strcmp(w, "mystery-w"), "unknown weather is cut short");
    CHECK(!parse("not json", v), "garbage is refused");
    CHECK(!parse("[1,2]", v), "a list is refused");
    CHECK(parse("{\"tank\": null, \"heat\": \"unavailable\"}", v) && std::isnan(v.tank) && v.heater == -1 && v.fan == -1, "unavailable values");
  }

  puts("days left");
  {
    char b[24];
    CHECK(fabsf(daysLeft(48, 3800, NAOH_ML_PER_DAY) - 38.0f) < 0.01f, "NaOH 48% of 3800 mL at 48 mL a day is 38 days");
    formatDays(daysLeft(48, 3800, NAOH_ML_PER_DAY), b, sizeof b); CHECK(!strcmp(b, "38 d left"), "format 38");
    formatDays(daysLeft(81, 2000, 0.1f), b, sizeof b); CHECK(!strcmp(b, "99+ d"), "negligible use shows 99+ d");
    formatDays(daysLeft(81, 2000, 5), b, sizeof b); CHECK(!strcmp(b, "99+ d"), "more than 99 days shows 99+ d");
    formatDays(daysLeft(1, 2000, 100), b, sizeof b); CHECK(!strcmp(b, "<1 d left"), "under a day");
    formatDays(daysLeft(NAN, 2000, 5), b, sizeof b); CHECK(!strcmp(b, "-- d left"), "unknown");
    CHECK(fabsf(ringFrac(77, 74, 80) - 0.5f) < 1e-6f && ringFrac(50, 74, 80) == 0 && ringFrac(99, 74, 80) == 1, "ring fraction clamps");
  }

  puts("history");
  {
    // Calcium: 80 -> 78 -> refill to 100 -> 99 -> unavailable -> 97. Drops: 2 + 1 + 2 = 5 percent of 2000 mL = 100 mL.
    // Easy Trace is listed with its state before its entity id. Kalk has one point only.
    const char* h =
      "[[{\"entity_id\":\"sensor.ghl_doser_calcium_volume\",\"state\":\"80.0\",\"attributes\":{},\"last_changed\":\"2026-12-13T14:00:00+00:00\"},"
      "{\"last_changed\":\"2026-12-14T14:00:00+00:00\",\"state\":\"78.0\"},{\"last_changed\":\"2026-12-15T14:00:00+00:00\",\"state\":\"100.0\"},"
      "{\"last_changed\":\"2026-12-16T14:00:00+00:00\",\"state\":\"99.0\"},{\"last_changed\":\"2026-12-17T14:00:00+00:00\",\"state\":\"unavailable\"},"
      "{\"last_changed\":\"2026-12-18T14:00:00+00:00\",\"state\":\"97.0\"}],"
      "[{\"state\":\"50.0\",\"entity_id\":\"sensor.ghl_doser_easy_trace_volume\",\"last_changed\":\"2026-12-13T14:00:00+00:00\"},"
      "{\"last_changed\":\"2026-12-19T14:00:00+00:00\",\"state\":\"49.0\"}],"
      "[{\"entity_id\":\"sensor.ghl_doser_kalk_volume\",\"state\":\"19.0\",\"last_changed\":\"2026-12-13T14:00:00+00:00\"}],"
      "[{\"entity_id\":\"sensor.something_else\",\"state\":\"5\"},{\"state\":\"1\"}]]";
    HistFeed f;
    for (const char* p = h; *p; p++) f.feed(*p);
    int64_t now = 0; parseIso("2026-12-20T14:00:00+00:00", now);
    CHECK(fabsf(f.dec[0] - 5.0f) < 0.001f, "calcium drops add up, refill ignored");
    CHECK(f.count[0] == 5, "calcium counted its numeric states only");
    CHECK(fabsf(f.mlPerDay(0, now) - 100.0f / 7.0f) < 0.01f, "calcium: 100 mL over 7 days");
    CHECK(fabsf(f.dec[3] - 1.0f) < 0.001f, "state before entity id still counted");
    CHECK(fabsf(f.mlPerDay(3, now) - 20.0f / 7.0f) < 0.01f, "easy trace: 20 mL over 7 days");
    CHECK(f.dec[2] == 0 && f.mlPerDay(2, now) == 0, "one point means no use yet");
    CHECK(std::isnan(f.mlPerDay(1, now)), "no points means unknown");
    // a sensor that only started 2 days ago is divided by 2 days, not 7
    HistFeed g;
    const char* h2 = "[[{\"entity_id\":\"sensor.ghl_doser_calcium_volume\",\"state\":\"50\",\"last_changed\":\"2026-12-18T14:00:00.5+00:00\"},{\"last_changed\":\"2026-12-19T14:00:00+00:00\",\"state\":\"40\"}]]";
    g.feed(h2, strlen(h2));
    CHECK(fabsf(g.mlPerDay(0, now) - 100.0f) < 0.1f, "short history is divided by its own length");
    // bytes arriving in odd pieces do not matter
    HistFeed k;
    for (const char* p = h; *p; p += 7) k.feed(p, strnlen(p, 7));
    CHECK(fabsf(k.dec[0] - 5.0f) < 0.001f, "chunking does not matter");
    // a quote escaped inside a string does not end it
    HistFeed e;
    const char* h3 = "[[{\"entity_id\":\"sensor.ghl_doser_calcium_volume\",\"state\":\"9\",\"note\":\"a\\\"state\\\":\\\"1\",\"last_changed\":\"2026-12-18T14:00:00+00:00\"},{\"state\":\"8\"}]]";
    e.feed(h3, strlen(h3));
    CHECK(fabsf(e.dec[0] - 1.0f) < 0.001f, "escaped quotes are skipped");
  }

  if (fails) { printf("%d FAILED\n", fails); return 1; }
  puts("all passed");
  return 0;
}
