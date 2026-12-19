#include "../src/ghl_api.h"
#include <cstdio>

static int fails = 0;
#define CHECK(cond, name) do { if (cond) printf("  ok   %s\n", name); else { printf("  FAIL %s\n", name); fails++; } } while (0)

static bool canon(const char* in, const char* want) {
  char out[64];
  return ghlapi::normalize(in, out, sizeof out) && !strcmp(out, want);
}
static bool refused(const char* in) {
  char out[64];
  return !ghlapi::normalize(in, out, sizeof out);
}

int main() {
  puts("allow-list: accepted paths, written in canonical form");
  CHECK(canon("SENSOR[0] ACTVALUE", "SENSOR[0] ACTVALUE"), "sensor value");
  CHECK(canon("sensor[3] actvalue[1]", "SENSOR[3] ACTVALUE[1]"), "case ignored, unit subindex");
  CHECK(canon("  SENSOR[31]   DESCRIPTION  ", "SENSOR[31] DESCRIPTION"), "spaces trimmed");
  CHECK(canon("SENSOR ACTVALUE", "SENSOR ACTVALUE"), "Mitras heat sink: sensor without index");
  CHECK(canon("SWITCHCHANNEL[63] ACTCURRENT", "SWITCHCHANNEL[63] ACTCURRENT"), "outlet current, last index");
  CHECK(canon("DOSER[2] FILLLEVEL", "DOSER[2] FILLLEVEL"), "doser fill level");
  CHECK(canon("DOSER[2] CAPACITY", "DOSER[2] CAPACITY"), "doser capacity");
  CHECK(canon("KHDIRECTOR ACTVALUE", "KHDIRECTOR ACTVALUE"), "KH Director, no index");
  CHECK(canon("IONDIRECTOR[4] ACTVALUE", "IONDIRECTOR[4] ACTVALUE"), "ION Director value 5");
  CHECK(canon("LEVELSENSOR[15] ACTSTATE", "LEVELSENSOR[15] ACTSTATE"), "level sensor");
  CHECK(canon("FLOWSENSOR[3] ACTFLOW", "FLOWSENSOR[3] ACTFLOW"), "flow sensor");
  CHECK(canon("ILLUMINATION MASTERBRIGHTNESS", "ILLUMINATION MASTERBRIGHTNESS"), "master brightness, no index");
  CHECK(canon("ILLUMINATION[2] ACTBRIGHTNESS", "ILLUMINATION[2] ACTBRIGHTNESS"), "channel brightness");
  CHECK(canon("SENSOR[0] DATARECORD[3]", "SENSOR[0] DATARECORD[3]"), "history record");
  CHECK(canon("SYSTEM SERIALNUMBER", "SYSTEM SERIALNUMBER"), "serial number");
  CHECK(canon("SYSTEM FIRMWARE", "SYSTEM FIRMWARE"), "firmware");
  CHECK(canon("SYSTEM UNIXTIME", "SYSTEM UNIXTIME"), "device time");

  puts("allow-list: refused (read-only, and anything unknown)");
  CHECK(refused("SET SENSOR[0] DESVALUE 24.5"), "SET with a value");
  CHECK(refused("SENSOR[0] DESVALUE 24.5"), "setpoint write without verb");
  CHECK(refused("GET SENSOR[0] ACTVALUE"), "verb included");
  CHECK(refused("SPECIALFUNCTION FEEDPAUSE[0]"), "special function (SET only)");
  CHECK(refused("KHDIRECTOR STARTACTION"), "KH Director action");
  CHECK(refused("IONDIRECTOR[0] STARTACTION"), "ION Director action");
  CHECK(refused("SENSOR[32] ACTVALUE"), "sensor index out of range");
  CHECK(refused("SWITCHCHANNEL[64] ACTSTATE"), "outlet index out of range");
  CHECK(refused("SENSOR[0] ACTVALUE[3]"), "unit subindex out of range");
  CHECK(refused("SENSOR[0] DATARECORD"), "history record needs an index");
  CHECK(refused("SENSOR[0] DESCRIPTION[1]"), "subindex on a feature without one");
  CHECK(refused("KHDIRECTOR[0] ACTVALUE"), "index on a resource without one");
  CHECK(refused("SENSOR [0] ACTVALUE"), "space before bracket");
  CHECK(refused("SENSOR[0]ACTVALUE"), "no space between parts");
  CHECK(refused("SENSOR[0] ACTVALUE; SET SENSOR[0] DESVALUE 1"), "second command");
  CHECK(refused("SENSOR[0] ACTVALUE\nSET SENSOR[0] DESVALUE 1"), "newline injection");
  CHECK(refused("SENSOR[0 ACTVALUE"), "missing bracket");
  CHECK(refused("SENSOR[-1] ACTVALUE"), "negative index");
  CHECK(refused("TIMER[0] ACTVALUE"), "timer switching times");
  CHECK(refused("SENSOR[0] ACTVALUE[]"), "empty bracket");
  CHECK(refused(""), "empty path");
  CHECK(refused(nullptr), "null path");

  puts("buildGet");
  char line[64];
  CHECK(ghlapi::buildGet("sensor[1] actvalue", line, sizeof line) && !strcmp(line, "GET SENSOR[1] ACTVALUE"), "GET line");
  CHECK(!ghlapi::buildGet("SET SENSOR[0] DESVALUE 1", line, sizeof line), "SET never built");
  CHECK(!ghlapi::buildGet("SENSOR[1] ACTVALUE", line, 8), "buffer too small");

  puts("replies");
  ghlapi::Reply r;
  CHECK(ghlapi::parseReply("ACK <24.412>", r) && r.kind == ghlapi::Kind::Number && r.num > 24.411 && r.num < 24.413, "number");
  CHECK(ghlapi::parseReply("ACK <-65.000>\r\n", r) && r.kind == ghlapi::Kind::Number && r.num == -65.0, "negative number, CRLF");
  CHECK(ghlapi::parseReply("ACK <\"Display tank\">", r) && r.kind == ghlapi::Kind::Text && !strcmp(r.text, "Display tank"), "text");
  CHECK(ghlapi::parseReply("ACK <\"2209119016\">", r) && r.kind == ghlapi::Kind::Text && !strcmp(r.text, "2209119016"), "serial as text");
  CHECK(ghlapi::parseReply("ACK <\"7.52\">", r) && r.kind == ghlapi::Kind::Text && !strcmp(r.text, "7.52"), "firmware as text");
  CHECK(ghlapi::parseReply("ACK", r) && r.kind == ghlapi::Kind::Ack, "bare ACK");
  CHECK(ghlapi::parseReply("NACK (-105)", r) && r.kind == ghlapi::Kind::Nack && r.code == -105, "NACK -105 (API off)");
  CHECK(ghlapi::parseReply("NACK (-104)", r) && r.code == -104, "NACK -104");
  CHECK(ghlapi::parseReply("client #7", r) && r.kind == ghlapi::Kind::Greeting, "greeting 1");
  CHECK(ghlapi::parseReply("server->count() #2", r) && r.kind == ghlapi::Kind::Greeting && r.clients == 2, "greeting 2, client count");
  CHECK(!ghlapi::parseReply("ACK <24.4x>", r) && r.kind == ghlapi::Kind::Unknown, "bad number");
  CHECK(!ghlapi::parseReply("ACK <24.412", r), "missing >");
  CHECK(!ghlapi::parseReply("NACK -105", r), "NACK without parentheses");
  CHECK(!ghlapi::parseReply("", r) && !ghlapi::parseReply("   \r\n", r), "empty");
  CHECK(!ghlapi::parseReply("hello", r), "unknown line");
  {
    char big[200]; memset(big, 'A', sizeof big - 1); big[sizeof big - 1] = 0;
    CHECK(!ghlapi::parseReply(big, r), "oversized line refused");
  }
  CHECK(ghlapi::parseReply("ACK <\"0123456789012345678901234567890123456789012345678901234567890\">", r) && r.kind == ghlapi::Kind::Text && strlen(r.text) == sizeof r.text - 1, "long text is cut off, not overrun");

  puts("what a reply means");
  {
    ghlapi::Reply q;
    ghlapi::parseReply("ACK <24.4>", q);                 CHECK(ghlapi::classify(q) == ghlapi::Outcome::Value, "number is a value");
    ghlapi::parseReply("ACK <\"abc\">", q);              CHECK(ghlapi::classify(q) == ghlapi::Outcome::Failed, "text is not a value");
    ghlapi::parseReply("ACK", q);                        CHECK(ghlapi::classify(q) == ghlapi::Outcome::Failed, "bare ACK is not a value");
    ghlapi::parseReply("NACK (-105)", q);                CHECK(ghlapi::classify(q) == ghlapi::Outcome::ApiOff, "-105 means the API is off");
    ghlapi::parseReply("NACK (-101)", q);                CHECK(ghlapi::classify(q) == ghlapi::Outcome::Failed, "-101 fails one value only");
    ghlapi::parseReply("client #3", q);                  CHECK(ghlapi::classify(q) == ghlapi::Outcome::Ignore, "greeting is ignored");
    ghlapi::parseReply("garbage", q);                    CHECK(ghlapi::classify(q) == ghlapi::Outcome::Ignore, "unknown line is ignored");
  }

  puts("nack text");
  CHECK(!strcmp(ghlapi::nackText(-105), "GHL API is off on this controller"), "-105 message");
  CHECK(ghlapi::nackText(-3)[0] != 0 && ghlapi::nackText(-999)[0] != 0, "every code has a message");

  puts(fails ? "FAILED" : "ALL PASS");
  return fails;
}
