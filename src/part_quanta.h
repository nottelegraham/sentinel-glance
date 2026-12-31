// Sentinel Glance: Quanta Controller reader for the E-Ink page 3 (the "Quanta" page).
// Included once by main.cpp for BOARD_EINK, before part_eink_ui.h. The controller answers plain JSON on port 80, no login:
//   GET /api/state   live levels, time of day, acclimation factor (read every 30 s)
//   GET /api/config  schedule curves, intensity, acclimation settings (read again only when cfgGen changes)
// Everything runs in its own task on core 1, so a slow controller can never stall the screen.
#pragma once
#include <ESPmDNS.h>

constexpr uint32_t Q_POLL_MS = 30000;
constexpr uint32_t Q_STALE_MS = 120000;   // live values older than this show "--"

struct QCurve { uint8_t n; int16_t m[16]; int16_t l[16]; char name[12]; };   // points: minute of day, level 0..1000
struct QData {
  bool haveCfg; uint8_t ng; QCurve g[2];           // the first two light groups (for example Blue and White)
  int intensity; bool acclOn; int startPct; int days; uint32_t start;
  char tankName[28];
  uint32_t cfgGen, stGen;                          // generation of the loaded config / reported by the last state
  int sec; bool timeOk; int live[2]; int acclF; uint32_t epoch;
};

static QData qd;                       // guarded by mtx
static uint32_t qdAt = 0;              // millis() of the last good state read, 0 = never
static char qStatus[40] = "off";       // guarded by mtx; shown on the settings page
static char qResolved[20] = "";        // cached address of the .local name
static bool qResolvedOld = false;      // it did not answer last time

static void qSet(const char* s) { Lock l; strlcpy(qStatus, s, sizeof qStatus); }
static bool qIsFresh() { return qdAt && (uint32_t)(millis() - qdAt) < Q_STALE_MS; }

// A bare IP is used as is; a name goes through DNS, then mDNS for ".local".
static bool qPickHost(const char* name, char* out, size_t n) {
  if (!name[0]) return false;
  bool isIp = true;
  for (const char* p = name; *p; p++) if (!isdigit((uint8_t)*p) && *p != '.') isIp = false;
  if (isIp) { strlcpy(out, name, n); return true; }
  IPAddress a;
  if (WiFi.hostByName(name, a)) { snprintf(out, n, "%u.%u.%u.%u", a[0], a[1], a[2], a[3]); return true; }
  size_t L = strlen(name);
  if (L > 6 && !strcmp(name + L - 6, ".local")) {
    if (qResolved[0] && !qResolvedOld) { strlcpy(out, qResolved, n); return true; }
    if (!haMdnsUp) haMdnsUp = MDNS.begin("sentinel-glance");
    if (haMdnsUp) {
      char nm[40]; strlcpy(nm, name, sizeof nm); nm[L - 6] = 0;
      IPAddress r = MDNS.queryHost(nm, 2000);
      if (r != IPAddress((uint32_t)0)) { snprintf(qResolved, sizeof qResolved, "%u.%u.%u.%u", r[0], r[1], r[2], r[3]); qResolvedOld = false; strlcpy(out, qResolved, n); return true; }
    }
    if (qResolved[0]) { strlcpy(out, qResolved, n); return true; }
  }
  return false;
}

static bool qGet(const char* host, const char* path, String& out, int& code) {
  BudgetClient client(15000, 64 * 1024);   // see haRequest()
  HTTPClient http;
  char url[96]; snprintf(url, sizeof url, "http://%s%s", host, path);
  if (!http.begin(client, url)) { code = -1; return false; }
  http.setConnectTimeout(3000); http.setTimeout(6000);
  code = http.GET();
  if (code != 200) { http.end(); return false; }
  int got = readBudgetBody(http, client, out);
  http.end();
  if (got != 200) { code = got; return false; }
  return true;
}

static bool qParseState(const String& s, QData& d) {
  JsonDocument f;
  f["cfgGen"] = true; f["time"]["sec"] = true; f["time"]["valid"] = true; f["time"]["epoch"] = true; f["accl"] = true; f["groups"] = true;
  JsonDocument j;
  if (deserializeJson(j, s, DeserializationOption::Filter(f))) return false;
  if (!j["time"]["sec"].is<int>()) return false;
  d.sec = j["time"]["sec"] | 0;
  d.timeOk = j["time"]["valid"] | false;
  d.epoch = j["time"]["epoch"] | 0u;
  d.acclF = j["accl"] | 1000;
  d.stGen = j["cfgGen"] | 0u;
  for (int i = 0; i < 2; i++) d.live[i] = j["groups"][i] | 0;
  return true;
}

static bool qParseCfg(const String& s, QData& d) {
  JsonDocument f;
  f["groups"][0]["name"] = true; f["groups"][0]["points"] = true; f["intensity"] = true; f["accl"] = true; f["setup"]["name"] = true;
  JsonDocument j;
  if (deserializeJson(j, s, DeserializationOption::Filter(f))) return false;
  JsonArray gs = j["groups"].as<JsonArray>();
  if (gs.isNull()) return false;
  d.ng = 0;
  for (JsonObject g : gs) {
    if (d.ng >= 2) break;
    QCurve& c = d.g[d.ng];
    c.n = 0;
    strlcpy(c.name, g["name"] | "?", sizeof c.name);
    for (JsonVariant p : g["points"].as<JsonArray>()) {
      if (c.n >= 16) break;
      c.m[c.n] = p[0] | 0; c.l[c.n] = p[1] | 0; c.n++;
    }
    d.ng++;
  }
  d.intensity = j["intensity"] | 100;
  JsonObject a = j["accl"];
  d.acclOn = a["on"] | false;
  d.startPct = a["startPct"] | 100;
  d.days = a["days"] | 0;
  d.start = a["start"] | 0u;
  strlcpy(d.tankName, j["setup"]["name"] | "", sizeof d.tankName);
  d.cfgGen = d.stGen;
  d.haveCfg = true;
  return true;
}

static void quantaTask(void*) {
  uint32_t lastPoll = 0;
  bool polled = false;
  static char host[40], ip[20];
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(500));
    { Lock l; strlcpy(host, cfg.qHost, sizeof host); }
    if (!host[0]) { qSet("not set"); polled = false; continue; }
    if (WiFi.status() != WL_CONNECTED) { qSet("waiting for Wi-Fi"); continue; }
    uint32_t now = millis();
    if (polled && now - lastPoll < Q_POLL_MS) continue;
    polled = true; lastPoll = now;
    if (!qPickHost(host, ip, sizeof ip)) { qSet("name not found: use the IP"); continue; }
    String body; int code = 0;
    if (!qGet(ip, "/api/state", body, code)) {
      qResolvedOld = true;   // look the name up again; the old address stays as a fallback
      char m[40];
      if (code < 0) strlcpy(m, "no answer from the controller", sizeof m); else snprintf(m, sizeof m, "controller answered HTTP %d", code);
      qSet(m); continue;
    }
    static QData n;
    { Lock l; n = qd; }
    if (!qParseState(body, n)) { qSet("unreadable answer"); continue; }
    if (!n.haveCfg || n.cfgGen != n.stGen) {
      String cb;
      if (qGet(ip, "/api/config", cb, code)) qParseCfg(cb, n);
      else if (!n.haveCfg) { qSet("could not read the schedule"); continue; }
    }
    { Lock l; qd = n; qdAt = millis() ? millis() : 1; strlcpy(qStatus, n.ng ? "OK" : "no light groups", sizeof qStatus); answers++; }
  }
}

// ---- schedule maths (levels 0..1000; linear between points, wrapping through midnight) ----
static float qLvl(const QCurve& c, float m) {
  if (c.n == 0) return 0;
  if (c.n == 1) return c.l[0];
  auto lerp = [](float m0, float l0, float m1, float l1, float x) { return m1 <= m0 ? l1 : l0 + (l1 - l0) * (x - m0) / (m1 - m0); };
  if (m < c.m[0]) return lerp(c.m[c.n - 1] - 1440.0f, c.l[c.n - 1], c.m[0], c.l[0], m);
  for (int i = 1; i < c.n; i++) if (m <= c.m[i]) return lerp(c.m[i - 1], c.l[i - 1], c.m[i], c.l[i], m);
  return lerp(c.m[c.n - 1], c.l[c.n - 1], c.m[0] + 1440.0f, c.l[0], m);
}

static void qFmtTime(int minOfDay, char* o, size_t n) {
  minOfDay = ((minOfDay % 1440) + 1440) % 1440;
  int h = minOfDay / 60, mi = minOfDay % 60;
  if (sc.clock24) snprintf(o, n, "%d:%02d", h, mi);
  else { int h12 = h % 12; if (!h12) h12 = 12; snprintf(o, n, "%d:%02d %s", h12, mi, h < 12 ? "AM" : "PM"); }
}

// The next thing the schedule will do, as one line, for example "Blue fades out by 9:00 PM".
static bool qNext(const QData& d, int nowMin, char* out, size_t n) {
  int bestDist = 100000; bool ok = false;
  for (int g = 0; g < d.ng; g++) {
    const QCurve& c = d.g[g];
    if (c.n < 2) continue;
    int dist[16], lv[16], ord[16];
    for (int k = 0; k < c.n; k++) { int dd = ((c.m[k] - nowMin) % 1440 + 1440) % 1440; dist[k] = dd ? dd : 1440; lv[k] = c.l[k]; ord[k] = k; }
    for (int a = 0; a < c.n; a++) for (int b = a + 1; b < c.n; b++) if (dist[ord[b]] < dist[ord[a]]) { int t = ord[a]; ord[a] = ord[b]; ord[b] = t; }
    float cur = qLvl(c, (float)nowMin);
    int first = ord[0];
    char tm[16], line[48]; line[0] = 0; int when = 0;
    if (fabsf(lv[first] - cur) > 30) {   // a ramp is in progress and ends at the first point
      when = dist[first];
      qFmtTime(c.m[first], tm, sizeof tm);
      int pct = (int)lroundf(lv[first] * d.intensity / 1000.0f);
      if (lv[first] <= 10) snprintf(line, sizeof line, "%s fades out by %s", c.name, tm);
      else if (lv[first] > cur) snprintf(line, sizeof line, "%s rises to %d%% by %s", c.name, pct, tm);
      else snprintf(line, sizeof line, "%s eases to %d%% by %s", c.name, pct, tm);
    } else {                             // flat now: find the point where the level starts to change
      for (int j = 0; j < c.n; j++) {
        int a = ord[j], b = ord[(j + 1) % c.n];
        if (abs(lv[b] - lv[a]) > 30) {
          when = dist[a];
          qFmtTime(c.m[a], tm, sizeof tm);
          if (cur <= 10) snprintf(line, sizeof line, "%s turns on at %s", c.name, tm);
          else snprintf(line, sizeof line, "%s starts to ease at %s", c.name, tm);
          break;
        }
      }
    }
    if (line[0] && when < bestDist) { bestDist = when; strlcpy(out, line, n); ok = true; }
  }
  return ok;
}
