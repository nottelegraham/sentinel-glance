// Sentinel Glance: Home Assistant reader for the two-page dashboard.
// Included once by main.cpp. One POST to /api/template every 30 s returns every value; the doser history
// (about 7 days) is read now and then to work out "days left". All of it runs in its own task on core 1,
// so a slow Home Assistant can never stall the screen or the controller polling.
#pragma once
#include <ESPmDNS.h>
#include "ha_dash.h"

constexpr uint32_t HA_POLL_MS = 30000;
constexpr uint32_t HA_HIST_MS = 6UL * 3600UL * 1000UL;   // refresh the history every 6 h
constexpr uint32_t HA_STALE_MS = 120000;                  // values older than this show "--"

hadash::Values haVals;                  // guarded by mtx
uint32_t haValsAt = 0;                  // millis() of the last good poll, 0 = never
float haMlDay[hadash::PUMPS];           // guarded by mtx; NaN = unknown
bool haHaveHist = false;
char haStatus[48] = "off";              // guarded by mtx; shown on the setup page
volatile bool haPollNow = false;
volatile bool haUseIp = false;          // which address worked last
static char haResolved[16] = "";        // cached address of the .local name
static bool haResolvedOld = false;      // the cached address did not answer: look the name up again, keep it only as a fallback
static bool haMdnsUp = false;

// Receives the history answer a few hundred bytes at a time and feeds the parser. Nothing is kept.
struct HaSink : public Stream {
  hadash::HistFeed* f;
  explicit HaSink(hadash::HistFeed* feed) : f(feed) {}
  size_t write(uint8_t c) override { f->feed((char)c); return 1; }
  size_t write(const uint8_t* b, size_t n) override { f->feed((const char*)b, n); return n; }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
};

static void haSetStatus(const char* s) { Lock l; strlcpy(haStatus, s, sizeof haStatus); }

// "homeassistant.local" does not always resolve on an ESP32, so try the name, then mDNS, then the IP box.
static bool haPickHost(const Config& c, char* out, size_t n) {
  bool useIp = haUseIp && c.haIp[0];
  for (int pass = 0; pass < 2; pass++, useIp = !useIp) {
    if (useIp) { if (!c.haIp[0]) continue; strlcpy(out, c.haIp, n); return true; }
    if (!c.haHost[0]) continue;
    IPAddress ip;
    if (WiFi.hostByName(c.haHost, ip)) { strlcpy(out, c.haHost, n); return true; }
    size_t L = strlen(c.haHost);
    if (L > 6 && !strcmp(c.haHost + L - 6, ".local")) {
      if (haResolved[0] && !haResolvedOld) { strlcpy(out, haResolved, n); return true; }
      if (!haMdnsUp) haMdnsUp = MDNS.begin("sentinel-glance");
      if (haMdnsUp) {
        char nm[40]; strlcpy(nm, c.haHost, sizeof nm); nm[L - 6] = 0;
        IPAddress r = MDNS.queryHost(nm, 2000);
        if (r != IPAddress((uint32_t)0)) { snprintf(haResolved, sizeof haResolved, "%u.%u.%u.%u", r[0], r[1], r[2], r[3]); haResolvedOld = false; strlcpy(out, haResolved, n); return true; }
      }
      if (haResolved[0]) { strlcpy(out, haResolved, n); return true; }
    }
  }
  return false;
}

// `client` limits the whole request in time: HTTPClient alone waits for ever if Wi-Fi drops halfway through an answer,
// and then this task never polled again until a restart.
static int haRequest(HTTPClient& http, BudgetClient& client, const Config& c, const char* host, const char* path, const char* body) {
  char url[400]; snprintf(url, sizeof url, "http://%s%s", host, path);
  if (!http.begin(client, url)) return -1;
  char auth[300]; snprintf(auth, sizeof auth, "Bearer %s", c.haToken);
  http.addHeader("Authorization", auth);
  http.setConnectTimeout(4000); http.setTimeout(8000);
  if (body) { http.addHeader("Content-Type", "application/json"); return http.POST((uint8_t*)body, strlen(body)); }
  return http.GET();
}

static void haExplain(int code, char* out, size_t n) {
  if (code == 401 || code == 403) snprintf(out, n, "token rejected (HTTP %d)", code);
  else if (code < 0) snprintf(out, n, "no answer from Home Assistant");
  else snprintf(out, n, "Home Assistant answered HTTP %d", code);
}

static bool haPoll(const Config& c, const char* host) {
  static char body[2400];
  if (!hadash::buildRequest(body, sizeof body)) { haSetStatus("request too long"); return false; }
  BudgetClient client(20000, 64 * 1024);
  HTTPClient http;
  int code = haRequest(http, client, c, host, "/api/template", body);
  if (code != 200) { http.end(); char m[48]; haExplain(code, m, sizeof m); haSetStatus(m); return false; }
  String ans;
  int got = readBudgetBody(http, client, ans);
  http.end();
  if (got != 200) { haSetStatus("answer cut off"); return false; }
  hadash::Values v;
  if (!hadash::parse(ans.c_str(), v)) { haSetStatus("unreadable answer"); return false; }
  { Lock l; haVals = v; haValsAt = millis() ? millis() : 1; strlcpy(haStatus, "OK", sizeof haStatus); answers++; }
  return true;
}

static bool haHistory(const Config& c, const char* host) {
  time_t now = time(nullptr);
  if (now < 1704067200) return false;   // clock not set yet
  time_t from = now - 7 * 86400; tm g; gmtime_r(&from, &g);
  char path[420]; int n = snprintf(path, sizeof path, "/api/history/period/%04d-%02d-%02dT%02d:%02d:%02dZ?filter_entity_id=",
                                   g.tm_year + 1900, g.tm_mon + 1, g.tm_mday, g.tm_hour, g.tm_min, g.tm_sec);
  for (int i = 0; i < hadash::PUMPS; i++) n += snprintf(path + n, sizeof path - n, "%s%s", i ? "," : "", hadash::pump(i).entity);
  snprintf(path + n, sizeof path - n, "&minimal_response&no_attributes");
  static hadash::HistFeed feed;
  feed.reset();
  HaSink sink(&feed);
  BudgetClient client(120000, 16 * 1024 * 1024);
  HTTPClient http;
  int code = haRequest(http, client, c, host, path, nullptr);
  if (code != 200) { http.end(); return false; }
  int wrote = http.writeToStream(&sink);
  http.end();
  if (wrote < 0 || client.failed()) return false;   // cut off: keep the last good numbers
  Lock l;
  for (int i = 0; i < hadash::PUMPS; i++) haMlDay[i] = feed.mlPerDay(i, (int64_t)now);
  haHaveHist = true;
  return true;
}

static void haTask(void*) {
  for (int i = 0; i < hadash::PUMPS; i++) haMlDay[i] = NAN;
#ifdef BOARD_EINK
  if (ekRtcHistAt) { memcpy(haMlDay, ekRtcMlDay, sizeof haMlDay); haHaveHist = true; }   // from before the last sleep
#endif
  uint32_t lastPoll = 0, nextHist = 0;
  bool polled = false;
  static Config c;   // large: keep it off the task's stack
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(500));
    { Lock l; c = cfg; }
    if (!c.haOn) { haSetStatus("off"); polled = false; continue; }
    if (!c.haToken[0]) { haSetStatus("needs a token"); continue; }
    if (WiFi.status() != WL_CONNECTED) { haSetStatus("waiting for Wi-Fi"); continue; }
    uint32_t now = millis();
    if (!haPollNow && polled && now - lastPoll < HA_POLL_MS) continue;
    haPollNow = false; polled = true; lastPoll = now;
    char host[40];
    if (!haPickHost(c, host, sizeof host)) { haSetStatus(c.haIp[0] ? "address not found" : "name not found: add the IP"); continue; }
    bool ok = haPoll(c, host);
    if (!ok && c.haIp[0] && strcmp(host, c.haIp)) { haUseIp = true; ok = haPoll(c, c.haIp); if (ok) strlcpy(host, c.haIp, sizeof host); }
    else if (ok) haUseIp = !strcmp(host, c.haIp) && c.haIp[0];
    if (!ok) { haUseIp = false; haResolvedOld = true; }   // nothing worked: start from the name again, the address may have changed
#ifdef BOARD_EINK   // the doser history is heavy: read it every 6 h, not on every wake
    bool histDue = (int32_t)(now - nextHist) >= 0 && timeValid() && (!ekRtcHistAt || (int64_t)time(nullptr) - ekRtcHistAt >= 6 * 3600);
#else
    bool histDue = (int32_t)(now - nextHist) >= 0;
#endif
    if (ok && histDue) {
      bool hok = haHistory(c, host);
      nextHist = hok ? now + HA_HIST_MS : now + 300000;
#ifdef BOARD_EINK
      if (hok) { Lock l; memcpy(ekRtcMlDay, haMlDay, sizeof ekRtcMlDay); ekRtcHistAt = time(nullptr); }
#endif
    }
  }
}
