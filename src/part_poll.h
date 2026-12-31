// Sentinel Glance: Neptune Apex and Aquarino KH readers. Included once by main.cpp, after part_layout.h.
// Both are read-only HTTP GETs on the local network. The only POST is the Apex's own sign-in, which the
// newer Apex firmware requires; the login and password stay on this device and go only to that Apex.
// Protocols follow the sentinel-alarm (Apex) and sentinel-kh-aquarino (Aquarino) projects.
#pragma once
#include "point_lookup.h"
#include "bounded.h"

// ---------- Time- and size-limited reads (ported from Sentinel Alarm 1.9.4, ApexTransport.h) ----------
// HTTPClient's own timeout restarts whenever a byte arrives, so a slow or stalled controller could keep the network
// task busy for good. This client gives every read a total time and a total byte limit.
constexpr int HTTP_TOO_LARGE = -101, HTTP_NO_MEMORY = -102, HTTP_TOO_SLOW = -103;
class BudgetClient : public WiFiClient {
 public:
  BudgetClient(uint32_t durationMs, uint32_t maxBytes) : budget_(millis(), durationMs, maxBytes) {}
  int available() override { return allowed() ? WiFiClient::available() : 0; }
  uint8_t connected() override { return allowed() ? WiFiClient::connected() : 0; }
  int peek() override { return allowed() ? WiFiClient::peek() : -1; }
  int read() override { uint8_t v; return read(&v, 1) == 1 ? v : -1; }
  int read(uint8_t* data, size_t size) override {
    if (!allowed()) return -1;
    int n = WiFiClient::read(data, size);
    if (n > 0 && !budget_.consume(n)) { stopNow(); return -1; }
    return n;
  }
  size_t readBytes(char* data, size_t size) override {
    size_t got = 0; uint32_t idle = millis();
    while (got < size && allowed()) {
      int n = read(reinterpret_cast<uint8_t*>(data) + got, size - got);
      if (n < 0) break;
      if (n) { got += n; idle = millis(); }
      else {
        if (!WiFiClient::connected()) break;
        if (uint32_t(millis() - idle) >= getTimeout()) break;
        delay(1);
      }
    }
    return got;
  }
  size_t readBytes(uint8_t* data, size_t size) override { return readBytes(reinterpret_cast<char*>(data), size); }
  bool failed() const { return stopped_; }
 private:
  void stopNow() { stopped_ = true; WiFiClient::stop(); setTimeout(1); }
  bool allowed() {
    if (stopped_) return false;
    if (!budget_.alive(millis()) || WiFi.status() != WL_CONNECTED) { stopNow(); return false; }
    return true;
  }
  bounded::ReadBudget budget_;
  bool stopped_ = false;
};

class BodySink : public Stream {
 public:
  BodySink(String& body, size_t limit) : body_(body), limit_(limit) {}
  size_t write(uint8_t v) override { return write(&v, 1); }
  size_t write(const uint8_t* d, size_t n) override {
    if (failed_ || n > limit_ - body_.length() || !body_.concat(reinterpret_cast<const char*>(d), n)) { failed_ = true; setWriteError(); return 0; }
    return n;
  }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
  bool failed() const { return failed_; }
 private:
  String& body_; size_t limit_; bool failed_ = false;
};

// Reads the answer body into `body`, within the time, byte and memory limits. 200 on success, else a negative code.
static int readBudgetBody(HTTPClient& http, BudgetClient& client, String& body) {
  body = "";
  size_t limit = bounded::largeFree() / 2;
  if (limit > bounded::maxResponse()) limit = bounded::maxResponse();
  int expected = http.getSize();
  if (expected > 0 && size_t(expected) > limit) return HTTP_TOO_LARGE;
  if (expected > 0 && !body.reserve(expected)) return HTTP_NO_MEMORY;
  BodySink sink(body, limit);
  int n = http.writeToStream(&sink);
  if (client.failed()) return HTTP_TOO_SLOW;
  if (sink.failed()) return HTTP_TOO_LARGE;
  if (n < 0) return n;
  if (expected >= 0 && size_t(expected) != body.length()) return HTTP_TOO_SLOW;
  return 200;
}

static const char* noAnswerText(int code) { return code == HTTP_TOO_SLOW ? "Apex too slow" : "no answer"; }

// ---------- Neptune Apex ----------
enum ApexMode : uint8_t { AX_UNKNOWN = 0, AX_OPEN, AX_BASIC, AX_REST };
struct ApexRun {
  ApexMode mode = AX_UNKNOWN;
  String sid;                 // REST session cookie, "connect.sid=..."
  uint32_t nextAt = 0;
};
ApexRun apexRun[MAX_DEVICES];
constexpr uint32_t APEX_CYCLE_MS = 30000, AQUARINO_CYCLE_MS = 60000;

// Keeps only the fields the lookup reads, so a big Apex fits in the ESP32's memory.
static void apexFilter(JsonDocument& f) {
  for (int w = 0; w < 2; w++) {
    JsonObject b = w ? f["istat"].to<JsonObject>() : f.to<JsonObject>();
    b["hostname"] = true; b["serial"] = true;
    JsonObject in = b["inputs"][0].to<JsonObject>();
    for (const char* k : {"did", "id", "name", "type", "value"}) in[k] = true;
    JsonObject out = b["outputs"][0].to<JsonObject>();
    for (const char* k : {"did", "id", "name", "type", "status", "watt", "amp"}) out[k] = true;
    JsonObject mod = b["modules"][0].to<JsonObject>();
    for (const char* k : {"abaddr", "hwtype", "name", "present"}) mod[k] = true;
    mod["extra"]["levels"] = true;
  }
}

// One request. Returns the HTTP status (negative = no connection or limit hit); fills `out` when it was 200 and parsed.
static int apexRequest(const char* host, const char* path, ApexMode mode, const char* user, const char* pass,
                       const String& sid, JsonDocument& out, bool& parsed, bool& tooBig) {
  parsed = false; tooBig = false;
  BudgetClient client(12000, 160 * 1024);
  HTTPClient http;
  http.useHTTP10(true);
  http.setConnectTimeout(4000);
  http.setTimeout(4000);
  if (!http.begin(client, String("http://") + host + path)) return -1;
  if (mode == AX_BASIC && user[0]) http.setAuthorization(user, pass);
  if (mode == AX_REST && sid.length()) http.addHeader("Cookie", sid);
  int code = http.GET();
  if (code == 200) {
    String body;
    int rc = readBudgetBody(http, client, body);
    http.end();
    if (rc == HTTP_TOO_LARGE || rc == HTTP_NO_MEMORY) { tooBig = true; return 200; }
    if (rc != 200) return rc;
    JsonDocument filter; apexFilter(filter);
    DeserializationError e = deserializeJson(out, body, DeserializationOption::Filter(filter));
    body = String();                        // the raw answer is no longer needed; free it before the lookups
    parsed = !e;
    tooBig = e == DeserializationError::NoMemory;
    return 200;
  }
  http.end();
  return code;
}

// REST sign-in. Returns the HTTP status; on 200 `sid` holds the session cookie.
static int apexLogin(const char* host, const char* user, const char* pass, String& sid) {
  BudgetClient client(10000, 16 * 1024);
  HTTPClient http;
  http.setConnectTimeout(4000);
  http.setTimeout(4000);
  const char* keys[] = {"Set-Cookie"};
  http.collectHeaders(keys, 1);
  if (!http.begin(client, String("http://") + host + "/rest/login")) return -1;
  http.addHeader("Content-Type", "application/json");
  JsonDocument b; b["login"] = user; b["password"] = pass; b["remember_me"] = false;
  String body; serializeJson(b, body);
  int code = http.POST(body);
  body = "";
  if (code == 200) {
    String c = http.header("Set-Cookie");
    int semi = c.indexOf(';');
    if (semi > 0) c = c.substring(0, semi);
    sid = c;
    if (!sid.length()) code = -2;
  }
  http.end();
  return code;
}

// Fetches the Apex's status into `out`, sorting out which firmware flavour it is. Sets `why` on failure.
static bool apexFetch(ApexRun& r, const char* host, const char* user, const char* pass, JsonDocument& out, char* why, size_t wn) {
  bool parsed, big;
  auto fail = [&](const char* m) { strlcpy(why, m, wn); return false; };
  for (int round = 0; round < 3; round++) {
    switch (r.mode) {
      case AX_UNKNOWN: {
        int c = apexRequest(host, "/cgi-bin/status.json", AX_OPEN, user, pass, r.sid, out, parsed, big);
        if (c == 200 && parsed) { r.mode = AX_OPEN; return true; }
        if (c == 200) return fail(big ? "Apex too big for memory" : "unexpected reply");
        if (!user[0]) return fail(c == 401 || c == 403 ? "login needed" : c < 0 ? noAnswerText(c) : "status HTTP error");
        int lc = apexLogin(host, user, pass, r.sid);
        if (lc == 200) { r.mode = AX_REST; break; }
        if (lc == 401 || lc == 403) return fail("login refused");
        if (lc == 404) { r.mode = AX_BASIC; break; }     // older firmware: HTTP Basic on status.json
        return fail(lc < 0 ? "no answer" : "login failed");
      }
      case AX_OPEN:
      case AX_BASIC: {
        int c = apexRequest(host, "/cgi-bin/status.json", r.mode, user, pass, r.sid, out, parsed, big);
        if (c == 200 && parsed) return true;
        if (c == 200) return fail(big ? "Apex too big for memory" : "unexpected reply");
        if (c == 401 || c == 403) { r.mode = AX_UNKNOWN; return fail(user[0] ? "login refused" : "login needed"); }
        if (c < 0) return fail(noAnswerText(c));
        r.mode = AX_UNKNOWN; return fail("status HTTP error");
      }
      case AX_REST: {
        if (!r.sid.length()) {
          int lc = apexLogin(host, user, pass, r.sid);
          if (lc != 200) { r.mode = AX_UNKNOWN; return fail(lc == 401 || lc == 403 ? "login refused" : lc < 0 ? "no answer" : "login failed"); }
        }
        int c = apexRequest(host, "/rest/status", AX_REST, user, pass, r.sid, out, parsed, big);
        if (c == 200 && parsed) return true;
        if (c == 200) return fail(big ? "Apex too big for memory" : "unexpected reply");
        if (c == 401 || c == 403) { r.sid = ""; continue; }       // session expired: sign in again
        if (c == 404) { r.mode = AX_BASIC; continue; }
        if (c < 0) return fail(noAnswerText(c));
        return fail("status HTTP error");
      }
    }
  }
  return fail("no answer");
}

// Reads every layout source of kind apex on controller i. The network work happens outside the lock.
static void apexDevice(int i) {
  ApexRun& r = apexRun[i];
  char host[40], user[24], pass[32]; bool want;
  { Lock l; strlcpy(host, cfg.dev[i].host, 40); strlcpy(user, cfg.dev[i].user, 24); strlcpy(pass, cfg.dev[i].pass, 32);
    want = devUsed(cfg.dev[i]) && cfg.dev[i].type == DEV_APEX; }
  if (!want) { if (r.nextAt || r.mode != AX_UNKNOWN) r = ApexRun(); return; }
  uint32_t now = millis();
  if (r.nextAt && (int32_t)(now - r.nextAt) < 0) return;
  r.nextAt = now + APEX_CYCLE_MS; if (!r.nextAt) r.nextAt = 1;

  int idx[layout::MAX_SOURCES]; char path[layout::MAX_SOURCES][40]; int n = 0;
  {
    Lock l;
    if (layoutActive)
      for (int k = 0; k < lay.nSources; k++)
        if (lay.src[k].kind == layout::K_APEX && devIndexFromId(lay.src[k].device) == i) { idx[n] = k; strlcpy(path[n], lay.src[k].path, 40); n++; }
  }
  if (!n) { Lock l; strlcpy(dev[i].status, "no values chosen", 40); return; }

  bounded::BoundedDoc* bd = new bounded::BoundedDoc();
  JsonDocument* doc = &bd->doc;
  char why[32] = "";
  bool ok = apexFetch(r, host, user, pass, *doc, why, sizeof why);
  uint32_t t = millis();
  Lock l;
  if (!ok) {
    strlcpy(dev[i].status, why, 40);
    for (int q = 0; q < n; q++) if (idx[q] < lay.nSources) srcState[idx[q]].valid = false;
    delete bd; return;
  }
  JsonObjectConst root = doc->as<JsonObjectConst>();
  int got = 0;
  for (int q = 0; q < n; q++) {
    if (idx[q] >= lay.nSources) continue;
    double v;
    if (pointlookup::apex::lookup(root, path[q], v)) { srcState[idx[q]].raw = v; srcState[idx[q]].valid = true; srcState[idx[q]].at = t; got++; }
    else srcState[idx[q]].valid = false;
  }
  dev[i].lastReply = t; dev[i].everReplied = true; answers++;
  strlcpy(dev[i].status, got ? "ok" : "no matching values", 40);
  delete bd;
}

// For the editor's browse list: reads the Apex now and returns its pickable points as a JSON array.
// Blocks a few seconds. Uses its own sign-in state so the polling loop's session is left alone.
static bool apexBrowse(int i, String& json, char* why, size_t wn) {
  char host[40], user[24], pass[32]; bool ok;
  { Lock l; strlcpy(host, cfg.dev[i].host, 40); strlcpy(user, cfg.dev[i].user, 24); strlcpy(pass, cfg.dev[i].pass, 32);
    ok = devUsed(cfg.dev[i]) && cfg.dev[i].type == DEV_APEX; }
  if (!ok) { strlcpy(why, "not an Apex controller", wn); return false; }
  bounded::BoundedDoc* bd = new bounded::BoundedDoc();
  JsonDocument* doc = &bd->doc;
  ApexRun scratch;
  bool got = apexFetch(scratch, host, user, pass, *doc, why, wn);
  if (got) {
    JsonDocument* list = new JsonDocument();
    JsonArray a = list->to<JsonArray>();
    pointlookup::apex::list(doc->as<JsonObjectConst>(), a);
    serializeJson(*list, json);
    delete list;
  }
  delete bd;
  return got;
}

// ---------- Aquarino KH ----------
// The Aquarino serves one request at a time and answers 503 when busy. Requests go out one by one with a gap.
static bool aquarinoGet(const char* host, const char* obj, JsonDocument& out) {
  for (int attempt = 0; attempt < 3; attempt++) {
    BudgetClient client(8000, 64 * 1024);
    HTTPClient http;
    http.useHTTP10(true);
    http.setConnectTimeout(3000);
    http.setTimeout(4000);
    char url[96]; snprintf(url, sizeof url, "http://%s/data.json?obj=%s", host, obj);
    if (!http.begin(client, url)) return false;
    int code = http.GET();
    bool ok = false;
    if (code == 200) {
      String body;
      if (readBudgetBody(http, client, body) == 200) ok = deserializeJson(out, body) == DeserializationError::Ok;
    }
    http.end();
    if (ok) return true;
    if (code != 503) return false;
    delay(1000);
  }
  return false;
}

static void aquarinoDevice(int i) {
  static uint32_t nextAt[MAX_DEVICES];
  char host[40]; bool want;
  { Lock l; strlcpy(host, cfg.dev[i].host, 40); want = devUsed(cfg.dev[i]) && cfg.dev[i].type == DEV_AQUARINO; }
  if (!want) { nextAt[i] = 0; return; }
  uint32_t now = millis();
  if (nextAt[i] && (int32_t)(now - nextAt[i]) < 0) return;
  nextAt[i] = now + AQUARINO_CYCLE_MS; if (!nextAt[i]) nextAt[i] = 1;

  int idx[layout::MAX_SOURCES]; char path[layout::MAX_SOURCES][40]; int n = 0;
  {
    Lock l;
    if (layoutActive)
      for (int k = 0; k < lay.nSources; k++)
        if (lay.src[k].kind == layout::K_AQUARINO && devIndexFromId(lay.src[k].device) == i) { idx[n] = k; strlcpy(path[n], lay.src[k].path, 40); n++; }
  }
  if (!n) { Lock l; strlcpy(dev[i].status, "no values chosen", 40); return; }

  // Each source is "object:key". Fetch every distinct object once.
  char objs[layout::MAX_SOURCES][16]; int no = 0;
  int objOf[layout::MAX_SOURCES]; const char* key[layout::MAX_SOURCES];
  for (int q = 0; q < n; q++) {
    char o[16]; objOf[q] = -1; key[q] = nullptr;
    if (!pointlookup::aquarino::split(path[q], o, sizeof o, &key[q])) continue;
    for (int u = 0; u < no; u++) if (!strcmp(objs[u], o)) { objOf[q] = u; break; }
    if (objOf[q] < 0) { strlcpy(objs[no], o, 16); objOf[q] = no++; }
  }
  JsonDocument* docs = new JsonDocument[no ? no : 1];
  bool have[layout::MAX_SOURCES] = {false};
  int answered = 0;
  for (int u = 0; u < no; u++) {
    if (u) delay(400);
    have[u] = aquarinoGet(host, objs[u], docs[u]);
    answered += have[u];
  }
  uint32_t t = millis();
  Lock l;
  int got = 0;
  for (int q = 0; q < n; q++) {
    if (idx[q] >= lay.nSources) continue;
    double v;
    if (objOf[q] >= 0 && have[objOf[q]] && pointlookup::aquarino::lookup(docs[objOf[q]].as<JsonVariantConst>(), key[q], v)) {
      srcState[idx[q]].raw = v; srcState[idx[q]].valid = true; srcState[idx[q]].at = t; got++;
    } else srcState[idx[q]].valid = false;
  }
  if (answered) { dev[i].lastReply = t; dev[i].everReplied = true; answers++; strlcpy(dev[i].status, got ? "ok" : "no matching values", 40); }
  else strlcpy(dev[i].status, "no answer", 40);
  delete[] docs;
}
