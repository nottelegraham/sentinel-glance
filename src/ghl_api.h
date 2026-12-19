// GHL API helpers (header-only, no Arduino dependencies).
//
// The official GHL API is a plain-text protocol for ProfiLux 4 / 4.1 (and variants), Mitras LX7 and LX8:
//
//   GET SENSOR[0] ACTVALUE      ->  ACK <24.412>
//   GET SENSOR[0] DESCRIPTION   ->  ACK <"Display tank">
//   anything the device refuses ->  NACK (-105)
//
// Transport used here: WebSocket ws://<host>/ghl-api/ (text frames, up to 25 clients). The TCP port (10002)
// serves one client at a time and is deliberately not used, so GHL Connect is never locked out.
//
// Sentinel Glance is read-only: this file can only build GET commands. normalize() checks a stored path against
// a GET-only allow-list taken from GHL API reference v1.1, so a SET (or anything unknown) is rejected.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

namespace ghlapi {

constexpr const char* WS_PATH = "/ghl-api/";
constexpr size_t MAX_PATH = 48;

// maxIndex: -1 = the resource has no index. idxOptional: the index may be left out (Mitras SENSOR ACTVALUE).
// subMode: 0 = no subindex, 1 = subindex optional, 2 = subindex required. Ranges are the firmware's maximum;
// the device answers NACK (-101) for an index it does not have.
struct Rule { const char* resource; int maxIndex; bool idxOptional; const char* feature; int subMode; int maxSub; };

static const Rule RULES[] = {
  {"SENSOR", 31, true,  "ACTVALUE",   1, 2},
  {"SENSOR", 31, false, "DESVALUE",   1, 2},
  {"SENSOR", 31, false, "DESCRIPTION", 0, 0},
  {"SENSOR", 31, false, "DATARECORD", 2, 255},
  {"SWITCHCHANNEL", 63, false, "ACTSTATE",    0, 0},
  {"SWITCHCHANNEL", 63, false, "ACTCURRENT",  0, 0},
  {"SWITCHCHANNEL", 63, false, "DESCRIPTION", 0, 0},
  {"ILLUMINATION", 31, false, "ACTBRIGHTNESS", 0, 0},
  {"ILLUMINATION", 31, false, "BRIGHTNESS",    2, 23},
  {"ILLUMINATION", 31, false, "TIME",          2, 23},
  {"ILLUMINATION", 31, false, "POINTCOUNT",    0, 0},
  {"ILLUMINATION", 31, false, "DESCRIPTION",    0, 0},
  {"ILLUMINATION", -1, false, "MASTERBRIGHTNESS", 0, 0},
  {"TIMER", 31, false, "DESCRIPTION", 0, 0},
  {"DOSER", 31, false, "CAPACITY",    0, 0},
  {"DOSER", 31, false, "FILLLEVEL",   0, 0},
  {"DOSER", 31, false, "DESCRIPTION", 0, 0},
  {"DOSER", 31, false, "DATARECORD",  2, 255},
  {"FLOWSENSOR", 3, false, "ACTFLOW",     0, 0},
  {"FLOWSENSOR", 3, false, "DESCRIPTION", 0, 0},
  {"LEVELSENSOR", 15, false, "ACTSTATE",    0, 0},
  {"LEVELSENSOR", 15, false, "DESCRIPTION", 0, 0},
  {"KHDIRECTOR", -1, false, "ACTVALUE",   0, 0},
  {"KHDIRECTOR", -1, false, "DESVALUE",   0, 0},
  {"KHDIRECTOR", -1, false, "DATARECORD", 2, 255},
  {"IONDIRECTOR", 4, false, "ACTVALUE",   0, 0},
  {"IONDIRECTOR", 4, false, "DESVALUE",   0, 0},
  {"IONDIRECTOR", 4, false, "DATARECORD", 2, 255},
  {"SYSTEM", -1, false, "UNIXTIME",      0, 0},
  {"SYSTEM", -1, false, "FIRMWARE",      0, 0},
  {"SYSTEM", -1, false, "SERIALNUMBER",  0, 0},
};

namespace detail {
inline bool isSpace(char c) { return c == ' ' || c == '\t'; }
inline bool isAlpha(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
inline char upper(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c; }

// Reads NAME at *pp (letters only, upper-cased) into out. Returns false on an empty or oversized name.
inline bool readName(const char*& p, char* out, size_t n) {
  size_t k = 0;
  while (isAlpha(*p)) { if (k + 1 >= n) return false; out[k++] = upper(*p++); }
  out[k] = 0;
  return k > 0;
}
// Reads "[digits]" at *pp. Returns 1 and sets v, 0 when there is no bracket, -1 on a malformed bracket.
inline int readIndex(const char*& p, int& v) {
  if (*p != '[') return 0;
  p++;
  if (*p < '0' || *p > '9') return -1;
  long x = 0; int digits = 0;
  while (*p >= '0' && *p <= '9') { x = x * 10 + (*p++ - '0'); if (++digits > 4) return -1; }
  if (*p != ']') return -1;
  p++;
  v = (int)x;
  return 1;
}
}  // namespace detail

// Checks "RESOURCE[index] FEATURE[sub]" (no GET/SET verb) against the allow-list and writes it in canonical form
// (upper case, single space, e.g. "SENSOR[0] ACTVALUE[1]") to out. Returns false for anything not allowed.
inline bool normalize(const char* path, char* out, size_t outN) {
  using namespace detail;
  if (!path || !out || outN < 8) return false;
  const char* p = path;
  while (isSpace(*p)) p++;
  char res[20], feat[20];
  if (!readName(p, res, sizeof res)) return false;
  int idx = 0, hasIdx = readIndex(p, idx);
  if (hasIdx < 0) return false;
  if (!isSpace(*p)) return false;            // resource and feature must be separated by a space
  while (isSpace(*p)) p++;
  if (!readName(p, feat, sizeof feat)) return false;
  int sub = 0, hasSub = readIndex(p, sub);
  if (hasSub < 0) return false;
  while (isSpace(*p)) p++;
  if (*p) return false;                      // anything left over (a SET value, a second command) is refused

  for (const Rule& r : RULES) {
    if (strcmp(r.resource, res) || strcmp(r.feature, feat)) continue;
    if (r.maxIndex < 0) { if (hasIdx) continue; }
    else {
      if (!hasIdx && !r.idxOptional) continue;
      if (hasIdx && idx > r.maxIndex) continue;
    }
    if (r.subMode == 0 && hasSub) continue;
    if (r.subMode == 2 && !hasSub) continue;
    if (hasSub && sub > r.maxSub) continue;
    int n = snprintf(out, outN, "%s", res);
    if (hasIdx) n += snprintf(out + n, outN - n, "[%d]", idx);
    n += snprintf(out + n, outN - n, " %s", feat);
    if (hasSub) n += snprintf(out + n, outN - n, "[%d]", sub);
    return n > 0 && (size_t)n < outN;
  }
  return false;
}

// Builds the line to send, "GET <canonical path>". Returns false when the path is not allowed.
inline bool buildGet(const char* path, char* out, size_t outN) {
  char canon[MAX_PATH];
  if (!normalize(path, canon, sizeof canon)) return false;
  int n = snprintf(out, outN, "GET %s", canon);
  return n > 0 && (size_t)n < outN;
}

// ---- replies ----
enum class Kind : uint8_t { Unknown, Greeting, Ack, Number, Text, Nack };

struct Reply {
  Kind kind = Kind::Unknown;
  double num = 0;       // Number
  int code = 0;         // Nack, e.g. -105
  char text[48] = "";   // Text, without its quotes (cut off if longer)
  int clients = -1;     // Greeting "server->count() #y": clients connected right now, otherwise -1
};

inline bool startsWith(const char* s, const char* prefix) { return strncmp(s, prefix, strlen(prefix)) == 0; }

// Parses one line from the device: the two greeting lines sent on connect, "ACK", "ACK <number>",
// "ACK <\"text\">" and "NACK (code)". Returns false (kind Unknown) for anything else.
inline bool parseReply(const char* line, Reply& r) {
  using namespace detail;
  r = Reply();
  if (!line) return false;
  while (isSpace(*line) || *line == '\r' || *line == '\n') line++;
  size_t len = strlen(line);
  while (len && (isSpace(line[len - 1]) || line[len - 1] == '\r' || line[len - 1] == '\n')) len--;
  if (!len) return false;
  char buf[96];
  if (len >= sizeof buf) return false;
  memcpy(buf, line, len); buf[len] = 0;

  if (startsWith(buf, "client #")) { r.kind = Kind::Greeting; return true; }
  if (startsWith(buf, "server->count() #")) {
    r.kind = Kind::Greeting;
    const char* d = buf + strlen("server->count() #");
    if (*d >= '0' && *d <= '9') r.clients = atoi(d);
    return true;
  }
  if (startsWith(buf, "NACK")) {
    const char* p = buf + 4;
    while (isSpace(*p)) p++;
    if (*p != '(') return false;
    char* end = nullptr;
    long c = strtol(p + 1, &end, 10);
    if (end == p + 1 || *end != ')') return false;
    r.kind = Kind::Nack; r.code = (int)c;
    return true;
  }
  if (startsWith(buf, "ACK")) {
    const char* p = buf + 3;
    while (isSpace(*p)) p++;
    if (!*p) { r.kind = Kind::Ack; return true; }
    if (*p != '<') return false;
    char* close = strrchr(buf, '>');
    if (!close || close < p + 1 || close[1]) return false;
    *close = 0;
    const char* v = p + 1;
    if (*v == '"') {
      size_t n = strlen(v);
      if (n < 2 || v[n - 1] != '"') return false;
      n -= 2;
      if (n >= sizeof r.text) n = sizeof r.text - 1;
      memcpy(r.text, v + 1, n); r.text[n] = 0;
      r.kind = Kind::Text;
      return true;
    }
    char* end = nullptr;
    double x = strtod(v, &end);
    if (end == v || *end) return false;
    r.kind = Kind::Number; r.num = x;
    return true;
  }
  return false;
}

// What a reply means for a GET that asked for a number.
//   Value  : a number, store it.            Failed : the device answered but not with a usable number.
//   ApiOff : NACK -105, the API switch is off on the controller.   Ignore : greeting or noise, keep waiting.
enum class Outcome : uint8_t { Ignore, Value, Failed, ApiOff };
inline Outcome classify(const Reply& r) {
  switch (r.kind) {
    case Kind::Number: return Outcome::Value;
    case Kind::Ack: case Kind::Text: return Outcome::Failed;
    case Kind::Nack: return r.code == -105 ? Outcome::ApiOff : Outcome::Failed;
    default: return Outcome::Ignore;
  }
}

// Short human text for the device screen and the web app.
inline const char* nackText(int code) {
  switch (code) {
    case -105: return "GHL API is off on this controller";
    case -104: return "no stored record";
    case -103: return "wrong data type";
    case -102: return "feature not supported here";
    case -101: return "index or hardware not present";
    case -100: return "controller does not have this";
    default:   return code >= -8 && code <= -1 ? "command not understood" : "controller refused";
  }
}

}  // namespace ghlapi
