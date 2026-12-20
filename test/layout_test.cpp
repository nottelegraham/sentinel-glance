// Host tests for src/layout.h. Needs ArduinoJson on the include path (CI takes it from PlatformIO's library folder).
#include "../src/layout.h"
#include <cstdio>
#include <string>

using namespace layout;

static int fails = 0;
#define CHECK(cond, name) do { if (cond) printf("  ok   %s\n", name); else { printf("  FAIL %s\n", name); fails++; } } while (0)

static Layout* L() { static Layout l; return &l; }

// Parses text; returns true if accepted. `err` gets the reason when refused.
static bool load(const char* text, char* err = nullptr, size_t errN = 0) {
  JsonDocument d;
  if (deserializeJson(d, text)) { if (err) snprintf(err, errN, "not json"); return false; }
  return fromJson(*L(), d, err, errN);
}

static bool refused(const char* text, const char* wantPart) {
  char err[96] = "";
  bool ok = load(text, err, sizeof err);
  bool match = !ok && strstr(err, wantPart);
  if (ok || !match) printf("       got: %s\n", ok ? "(accepted)" : err);
  return match;
}

static const char* GOOD = R"({
  "version": 2,
  "sources": [
    { "id": "s1", "device": "d1", "kind": "api", "path": "sensor[0] actvalue", "label": "Tank", "unit": "F", "decimals": 1, "scale": 1 },
    { "id": "s2", "device": "d2", "kind": "reg", "reg": 10000, "scale": 100, "decimals": 2, "label": "pH", "alarmMask": 1 },
    { "id": "s3", "device": "d3", "kind": "pump", "pump": 1, "capacityML": 5000, "label": "Pump 1", "unit": "%" },
    { "id": "s4", "device": "d4", "kind": "apex", "path": "input:Temp", "label": "Apex temp" },
    { "id": "s5", "device": "d5", "kind": "aquarino", "path": "home.VAL.Alkalinity.VL", "label": "KH", "decimals": 2 }
  ],
  "thresholds": { "s1": { "low": 76, "high": 80 }, "s2": { "low": 7.9 } },
  "screens": [
    { "id": "home", "title": "Reef", "profiles": {
        "core2": [ { "w": "number", "src": "s1", "x": 0, "y": 0, "cw": 4, "ch": 3, "color": "#6DBE5A" },
                   { "w": "number", "src": "s2", "x": 4, "y": 0, "cw": 4, "ch": 3 },
                   { "w": "text", "text": "Hello", "x": 0, "y": 3, "cw": 4, "ch": 1 },
                   { "w": "clock", "x": 4, "y": 3, "cw": 4, "ch": 1 } ],
        "aitrip28": [ { "w": "number", "src": "s1", "x": 0, "y": 0, "cw": 6, "ch": 3 } ],
        "crowpanel42": [ { "w": "bar", "src": "s3", "x": 0, "y": 0, "cw": 5, "ch": 4 } ] } },
    { "id": "more", "title": "More", "profiles": { "core2": [ { "w": "alarms", "x": 0, "y": 0, "cw": 8, "ch": 6 } ] } }
  ],
  "rotateSec": 15
})";

int main() {
  char err[96];

  puts("accepts a full layout");
  CHECK(load(GOOD, err, sizeof err), "good layout loads");
  CHECK(L()->nSources == 5 && L()->nScreens == 2, "5 sources, 2 screens");
  CHECK(!strcmp(L()->src[0].path, "SENSOR[0] ACTVALUE"), "GHL API path stored in canonical form");
  CHECK(L()->src[1].reg == 10000 && L()->src[1].scale == 100 && L()->src[1].alarmMask == 1, "register source fields");
  CHECK(L()->src[2].pump == 1 && L()->src[2].capacityML == 5000, "pump source fields");
  CHECK(L()->src[0].hasLow && L()->src[0].hasHigh && L()->src[0].low == 76 && L()->src[0].high == 80, "both limits");
  CHECK(L()->src[1].hasLow && !L()->src[1].hasHigh, "low limit only");
  CHECK(L()->scr[0].n[CORE2] == 4 && L()->scr[0].n[AITRIP28] == 1 && L()->scr[0].n[CROWPANEL42] == 1, "tiles per display");
  CHECK(L()->scr[1].n[AITRIP28] == 0, "a display with no list has no tiles");
  CHECK(L()->scr[0].w[CORE2][0].color == 0x6DBE5A, "tile color");
  CHECK(!strcmp(L()->scr[0].w[CORE2][2].text, "Hello"), "text tile");
  CHECK(L()->scr[0].w[CORE2][2].src == -1, "text tile needs no source");
  CHECK(L()->rotateSec == 15, "rotate time");

  puts("round trip");
  {
    JsonDocument d;
    toJson(*L(), d);
    std::string text;
    serializeJson(d, text);
    static Layout second;
    JsonDocument d2;
    bool ok = !deserializeJson(d2, text) && fromJson(second, d2, err, sizeof err);
    CHECK(ok, "saved text loads again");
    CHECK(ok && !memcmp(&second.nSources, &L()->nSources, 3), "counts and rotate time match");
    bool same = ok;
    for (int i = 0; ok && i < L()->nSources; i++)
      same &= !strcmp(second.src[i].id, L()->src[i].id) && second.src[i].kind == L()->src[i].kind &&
              !strcmp(second.src[i].path, L()->src[i].path) && second.src[i].reg == L()->src[i].reg &&
              second.src[i].hasLow == L()->src[i].hasLow && second.src[i].low == L()->src[i].low;
    CHECK(same, "sources match");
    bool wsame = ok;
    for (int s = 0; ok && s < L()->nScreens; s++)
      for (int p = 0; p < PROFILES; p++) {
        wsame &= second.scr[s].n[p] == L()->scr[s].n[p];
        for (int j = 0; j < L()->scr[s].n[p]; j++) {
          const Widget &a = second.scr[s].w[p][j], &b = L()->scr[s].w[p][j];
          wsame &= a.type == b.type && a.src == b.src && a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h && a.color == b.color && !strcmp(a.text, b.text);
        }
      }
    CHECK(wsame, "tiles match");
  }

  puts("refuses bad input, with a reason");
  CHECK(refused("[]", "not an object"), "not an object");
  puts("rings tile and targets");
  {
    const char* rg = "{\"version\":2,\"sources\":[{\"id\":\"s1\",\"device\":\"d1\",\"kind\":\"reg\",\"reg\":1,\"target\":77,\"span\":3},{\"id\":\"s2\",\"device\":\"d1\",\"kind\":\"reg\",\"reg\":2,\"target\":8.2},{\"id\":\"s3\",\"device\":\"d1\",\"kind\":\"reg\",\"reg\":3}],\"screens\":[{\"id\":\"a\",\"profiles\":{\"core2\":[{\"w\":\"rings\",\"src\":\"s1\",\"src2\":\"s2\",\"src3\":\"s3\",\"x\":0,\"y\":0,\"cw\":8,\"ch\":6}]}}]}";
    char e3[96] = "";
    bool ok = load(rg, e3, sizeof e3);
    CHECK(ok, "rings with three values is accepted");
    CHECK(ok && L()->src[0].hasTarget && L()->src[0].target == 77 && L()->src[0].span == 3, "target and range are stored");
    CHECK(ok && L()->src[1].hasTarget && L()->src[1].span == 0, "range is optional");
    CHECK(ok && !L()->src[2].hasTarget, "target is optional");
    CHECK(ok && L()->scr[0].w[CORE2][0].src2 == 2 && L()->scr[0].w[CORE2][0].src3 == 3, "ring values are stored as index + 1");
    JsonDocument d; toJson(*L(), d);
    std::string t; serializeJson(d, t);
    CHECK(t.find("\"src3\":\"s3\"") != std::string::npos && t.find("\"target\":77") != std::string::npos && t.find("\"span\":3") != std::string::npos, "rings and targets are written back");
    CHECK(refused("{\"version\":2,\"sources\":[{\"id\":\"s1\",\"device\":\"d1\",\"kind\":\"reg\",\"reg\":1}],\"screens\":[{\"id\":\"a\",\"profiles\":{\"core2\":[{\"w\":\"rings\",\"src\":\"s1\",\"src3\":\"zz\",\"x\":0,\"y\":0,\"cw\":8,\"ch\":6}]}}]}", "third value does not exist"), "unknown third value is refused");
    CHECK(refused("{\"version\":2,\"sources\":[{\"id\":\"s1\",\"device\":\"d1\",\"kind\":\"reg\",\"reg\":1,\"target\":5,\"span\":-1}],\"screens\":[{\"id\":\"a\",\"profiles\":{}}]}", "range 0 or more"), "negative range is refused");
  }
  puts("graph tile with a second value");
  {
    const char* two = "{\"version\":2,\"sources\":[{\"id\":\"s1\",\"device\":\"d1\",\"kind\":\"reg\",\"reg\":1,\"label\":\"A\"},{\"id\":\"s2\",\"device\":\"d1\",\"kind\":\"reg\",\"reg\":2,\"label\":\"B\"}],\"screens\":[{\"id\":\"a\",\"profiles\":{\"core2\":[{\"w\":\"spark\",\"src\":\"s1\",\"src2\":\"s2\",\"x\":0,\"y\":2,\"cw\":8,\"ch\":3}]}}]}";
    char e2[96] = "";
    bool ok = load(two, e2, sizeof e2);
    CHECK(ok, "graph with a second value is accepted");
    CHECK(ok && L()->scr[0].w[CORE2][0].src == 0 && L()->scr[0].w[CORE2][0].src2 == 2, "second value is stored as index + 1");
    JsonDocument d; toJson(*L(), d);
    std::string t; serializeJson(d, t);
    CHECK(t.find("\"src2\":\"s2\"") != std::string::npos, "second value is written back");
    CHECK(refused("{\"version\":2,\"sources\":[{\"id\":\"s1\",\"device\":\"d1\",\"kind\":\"reg\",\"reg\":1}],\"screens\":[{\"id\":\"a\",\"profiles\":{\"core2\":[{\"w\":\"spark\",\"src\":\"s1\",\"src2\":\"s9\",\"x\":0,\"y\":0,\"cw\":8,\"ch\":3}]}}]}", "second value does not exist"), "unknown second value is refused");
  }
  CHECK(refused("{\"version\":2,\"sources\":[{\"id\":\"s1\",\"device\":\"d1\",\"kind\":\"reg\",\"reg\":1}],\"thresholds\":{\"s1\":{\"low\":5,\"high\":2}},\"screens\":[{\"id\":\"a\"}]}", "limits for s1: low must be below high"), "limit message names the source");
  CHECK(refused("{\"version\":2,\"sources\":[{\"id\":\"s1\",\"device\":\"d1\",\"kind\":\"reg\",\"reg\":1}],\"thresholds\":{\"zz\":{\"low\":5}},\"screens\":[{\"id\":\"a\"}]}", "unknown source zz"), "unknown-source message names the key");
  CHECK(refused("{\"version\":1,\"screens\":[]}", "version"), "wrong version");
  CHECK(refused("{\"version\":2,\"screens\":[]}", "at least one screen"), "no screens");
  CHECK(refused("{\"version\":2}", "at least one screen"), "screens missing");
  CHECK(refused("{\"version\":2,\"sources\":[{\"id\":\"s 1\",\"device\":\"d1\",\"kind\":\"reg\",\"reg\":1}],\"screens\":[{\"id\":\"a\"}]}", "bad id"), "id with a space");
  CHECK(refused("{\"version\":2,\"sources\":[{\"id\":\"s1\",\"device\":\"d1\",\"kind\":\"reg\",\"reg\":1},{\"id\":\"s1\",\"device\":\"d1\",\"kind\":\"reg\",\"reg\":2}],\"screens\":[{\"id\":\"a\"}]}", "used twice"), "duplicate source id");
  CHECK(refused("{\"version\":2,\"sources\":[{\"id\":\"s1\",\"device\":\"d1\",\"kind\":\"modbus\"}],\"screens\":[{\"id\":\"a\"}]}", "unknown kind"), "unknown kind");
  CHECK(refused("{\"version\":2,\"sources\":[{\"id\":\"s1\",\"device\":\"d1\",\"kind\":\"reg\",\"reg\":70000}],\"screens\":[{\"id\":\"a\"}]}", "register"), "register out of range");
  CHECK(refused("{\"version\":2,\"sources\":[{\"id\":\"s1\",\"device\":\"d1\",\"kind\":\"reg\"}],\"screens\":[{\"id\":\"a\"}]}", "register"), "register missing");
  CHECK(refused("{\"version\":2,\"sources\":[{\"id\":\"s1\",\"device\":\"d1\",\"kind\":\"reg\",\"reg\":1,\"scale\":0}],\"screens\":[{\"id\":\"a\"}]}", "scale"), "scale zero");
  CHECK(refused("{\"version\":2,\"sources\":[{\"id\":\"s1\",\"device\":\"d1\",\"kind\":\"reg\",\"reg\":1,\"decimals\":5}],\"screens\":[{\"id\":\"a\"}]}", "decimals"), "too many decimals");
  CHECK(refused("{\"version\":2,\"sources\":[{\"id\":\"s1\",\"device\":\"d1\",\"kind\":\"pump\",\"pump\":7}],\"screens\":[{\"id\":\"a\"}]}", "pump"), "pump 7");
  CHECK(refused("{\"version\":2,\"sources\":[{\"id\":\"s1\",\"device\":\"d1\",\"kind\":\"api\",\"path\":\"SWITCHCHANNEL[1] ON\"}],\"screens\":[{\"id\":\"a\"}]}", "not a readable"), "a SET-style path is refused");
  CHECK(refused("{\"version\":2,\"sources\":[{\"id\":\"s1\",\"device\":\"d1\",\"kind\":\"api\",\"path\":\"SET SWITCHCHANNEL[1] ACTSTATE 1\"}],\"screens\":[{\"id\":\"a\"}]}", "not a readable"), "a SET command is refused");
  CHECK(refused("{\"version\":2,\"sources\":[{\"id\":\"s1\",\"device\":\"d1\",\"kind\":\"api\"}],\"screens\":[{\"id\":\"a\"}]}", "not a readable"), "api path missing");
  CHECK(refused("{\"version\":2,\"sources\":[{\"id\":\"s1\",\"device\":\"d1\",\"kind\":\"apex\"}],\"screens\":[{\"id\":\"a\"}]}", "point name"), "apex point name missing");
  CHECK(refused("{\"version\":2,\"sources\":[{\"id\":\"s1\",\"device\":\"d1\",\"kind\":\"reg\",\"reg\":1,\"label\":\"this label is far too long\"}],\"screens\":[{\"id\":\"a\"}]}", "too long"), "label too long");
  CHECK(refused("{\"version\":2,\"sources\":[{\"id\":\"s1\",\"device\":\"d1\",\"kind\":\"reg\",\"reg\":1,\"label\":\"caf\\u00e9\"}],\"screens\":[{\"id\":\"a\"}]}", "plain text"), "non-ASCII label");
  CHECK(refused("{\"version\":2,\"sources\":[{\"id\":\"s1\",\"device\":\"d1\",\"kind\":\"reg\",\"reg\":1}],\"thresholds\":{\"s9\":{\"low\":1}},\"screens\":[{\"id\":\"a\"}]}", "unknown source"), "limits for a missing source");
  CHECK(refused("{\"version\":2,\"sources\":[{\"id\":\"s1\",\"device\":\"d1\",\"kind\":\"reg\",\"reg\":1}],\"thresholds\":{\"s1\":{\"low\":9,\"high\":3}},\"screens\":[{\"id\":\"a\"}]}", "low must be below"), "low above high");
  CHECK(refused("{\"version\":2,\"screens\":[{\"id\":\"a\"},{\"id\":\"a\"}]}", "used twice"), "duplicate screen id");

  puts("tile placement");
  const char* pre = "{\"version\":2,\"sources\":[{\"id\":\"s1\",\"device\":\"d1\",\"kind\":\"reg\",\"reg\":1}],\"screens\":[{\"id\":\"a\",\"profiles\":{\"core2\":[";
  const char* post = "]}}]}";
  auto tile = [&](const char* body) { return std::string(pre) + body + post; };
  CHECK(load(tile("{\"w\":\"number\",\"src\":\"s1\",\"x\":0,\"y\":0,\"cw\":8,\"ch\":6}").c_str()), "a tile may fill the whole Core2 grid");
  CHECK(refused(tile("{\"w\":\"number\",\"src\":\"s1\",\"x\":1,\"y\":0,\"cw\":8,\"ch\":6}").c_str(), "outside the grid"), "too wide for Core2");
  CHECK(refused(tile("{\"w\":\"number\",\"src\":\"s1\",\"x\":0,\"y\":1,\"cw\":8,\"ch\":6}").c_str(), "outside the grid"), "too tall for Core2");
  CHECK(refused(tile("{\"w\":\"number\",\"src\":\"s1\",\"x\":0,\"y\":0,\"cw\":0,\"ch\":2}").c_str(), "outside the grid"), "zero width");
  CHECK(refused(tile("{\"w\":\"number\",\"src\":\"s1\",\"x\":-1,\"y\":0,\"cw\":2,\"ch\":2}").c_str(), "outside the grid"), "negative position");
  CHECK(refused(tile("{\"w\":\"number\",\"src\":\"s1\",\"cw\":2,\"ch\":2}").c_str(), "outside the grid"), "position missing");
  CHECK(refused(tile("{\"w\":\"number\",\"src\":\"s1\",\"x\":0,\"y\":0,\"cw\":4,\"ch\":3},{\"w\":\"number\",\"src\":\"s1\",\"x\":3,\"y\":2,\"cw\":4,\"ch\":3}").c_str(), "overlaps"), "overlapping tiles");
  CHECK(load(tile("{\"w\":\"number\",\"src\":\"s1\",\"x\":0,\"y\":0,\"cw\":4,\"ch\":3},{\"w\":\"number\",\"src\":\"s1\",\"x\":4,\"y\":0,\"cw\":4,\"ch\":3}").c_str()), "tiles that touch are fine");
  CHECK(refused(tile("{\"w\":\"number\",\"src\":\"nope\",\"x\":0,\"y\":0,\"cw\":2,\"ch\":2}").c_str(), "source that exists"), "tile points at a missing source");
  CHECK(refused(tile("{\"w\":\"number\",\"x\":0,\"y\":0,\"cw\":2,\"ch\":2}").c_str(), "source that exists"), "number tile without a source");
  CHECK(refused(tile("{\"w\":\"gauge\",\"x\":0,\"y\":0,\"cw\":2,\"ch\":2}").c_str(), "unknown widget"), "unknown widget");
  CHECK(refused(tile("{\"w\":\"text\",\"x\":0,\"y\":0,\"cw\":2,\"ch\":1}").c_str(), "text missing"), "text tile without text");
  CHECK(refused(tile("{\"w\":\"clock\",\"x\":0,\"y\":0,\"cw\":2,\"ch\":1,\"color\":\"red\"}").c_str(), "#RRGGBB"), "bad color");
  CHECK(refused(tile("{\"w\":\"clock\",\"x\":0,\"y\":0,\"cw\":2,\"ch\":1,\"color\":\"#12345G\"}").c_str(), "#RRGGBB"), "color with a bad digit");
  {
    // 13 one-cell tiles on a 8 x 6 grid
    std::string many;
    for (int i = 0; i < 13; i++) {
      char b[96];
      snprintf(b, sizeof b, "%s{\"w\":\"clock\",\"x\":%d,\"y\":%d,\"cw\":1,\"ch\":1}", i ? "," : "", i % 8, i / 8);
      many += b;
    }
    CHECK(refused(tile(many.c_str()).c_str(), "too many tiles"), "13 tiles on one screen");
  }
  CHECK(load(("{\"version\":2,\"screens\":[{\"id\":\"a\",\"profiles\":{\"aitrip28\":[{\"w\":\"clock\",\"x\":5,\"y\":7,\"cw\":1,\"ch\":1}]}}]}"), err, sizeof err), "AITRIP last cell (6 x 8 grid)");
  CHECK(refused("{\"version\":2,\"screens\":[{\"id\":\"a\",\"profiles\":{\"aitrip28\":[{\"w\":\"clock\",\"x\":6,\"y\":0,\"cw\":1,\"ch\":1}]}}]}", "outside the grid"), "AITRIP column 7");
  CHECK(load(("{\"version\":2,\"screens\":[{\"id\":\"a\",\"profiles\":{\"crowpanel42\":[{\"w\":\"clock\",\"x\":9,\"y\":6,\"cw\":1,\"ch\":1}]}}]}"), err, sizeof err), "CrowPanel last cell (10 x 7 grid)");
  CHECK(refused("{\"version\":2,\"screens\":[{\"id\":\"a\"}],\"rotateSec\":500}", "rotate"), "rotate time too long");

  puts("limits on count");
  {
    std::string s = "{\"version\":2,\"sources\":[";
    for (int i = 0; i < 17; i++) {
      char b[96];
      snprintf(b, sizeof b, "%s{\"id\":\"s%d\",\"device\":\"d1\",\"kind\":\"reg\",\"reg\":%d}", i ? "," : "", i + 1, i);
      s += b;
    }
    s += "],\"screens\":[{\"id\":\"a\"}]}";
    CHECK(refused(s.c_str(), "too many sources"), "17 sources");
    std::string t = "{\"version\":2,\"screens\":[";
    for (int i = 0; i < 7; i++) {
      char b[48];
      snprintf(b, sizeof b, "%s{\"id\":\"a%d\"}", i ? "," : "", i);
      t += b;
    }
    t += "]}";
    CHECK(refused(t.c_str(), "too many screens"), "7 screens");
  }

  puts("migration from the original four tiles");
  {
    LegacyTile t[4];
    memset(t, 0, sizeof t);
    strcpy(t[0].label, "Temp"); t[0].device = 0; t[0].reg = 10013; t[0].scale = 10; t[0].decimals = 1; strcpy(t[0].unit, "F"); t[0].alarmMask = 2; t[0].color = 0x6DBE5A;
    strcpy(t[1].label, "pH");   t[1].device = 0; t[1].reg = 10000; t[1].scale = 100; t[1].decimals = 2; t[1].alarmMask = 1; t[1].hasLow = true; t[1].low = 7.9f; t[1].color = 0x9B7BD6;
    strcpy(t[2].label, "Pump 1"); t[2].device = 1; t[2].isPump = true; t[2].reg = 1; t[2].scale = 50; strcpy(t[2].unit, "%"); t[2].capacityML = 5000; t[2].hasLow = true; t[2].low = 10; t[2].color = 0xE8A317;
    strcpy(t[3].label, "Pump 2"); t[3].device = 1; t[3].isPump = true; t[3].reg = 2; t[3].scale = 50; strcpy(t[3].unit, "%"); t[3].capacityML = 5000; t[3].color = 0x3FB6C8;
    static Layout m;
    migrateLegacy(m, t, 4);
    CHECK(m.nSources == 4 && m.nScreens == 1, "four sources, one screen");
    CHECK(!strcmp(m.src[0].id, "s1") && !strcmp(m.src[0].device, "d1") && m.src[0].kind == K_REG && m.src[0].reg == 10013, "temperature tile becomes a register source");
    CHECK(m.src[0].scale == 10 && m.src[0].alarmMask == 2, "scale and alarm mask carried over");
    CHECK(m.src[2].kind == K_PUMP && m.src[2].pump == 1 && !strcmp(m.src[2].device, "d2") && m.src[2].capacityML == 5000, "pump tile becomes a pump source on the doser");
    CHECK(m.src[1].hasLow && m.src[1].low == 7.9f && !m.src[1].hasHigh, "limits carried over");
    CHECK(m.scr[0].n[CORE2] == 4 && m.scr[0].n[AITRIP28] == 4 && m.scr[0].n[CROWPANEL42] == 4, "four tiles on every display");
    CHECK(m.scr[0].w[CORE2][3].x == 4 && m.scr[0].w[CORE2][3].y == 3 && m.scr[0].w[CORE2][3].w == 4, "Core2 tiles in a 2 x 2 block");
    CHECK(m.scr[0].w[CORE2][0].color == 0x6DBE5A, "accent color kept");
    // The migrated layout must itself be a valid layout: save it, load it back.
    JsonDocument d;
    toJson(m, d);
    static Layout back;
    bool ok = fromJson(back, d, err, sizeof err);
    if (!ok) printf("       got: %s\n", err);
    CHECK(ok, "migrated layout passes the same checks as a typed one");
    CHECK(ok && back.nSources == 4 && back.scr[0].n[CROWPANEL42] == 4, "and loads back whole");
    LegacyTile one;
    memset(&one, 0, sizeof one);
    strcpy(one.label, "Only"); one.reg = 10000; one.scale = 0;
    migrateLegacy(m, &one, 1);
    CHECK(m.nSources == 1 && m.src[0].scale == 1 && m.scr[0].n[CORE2] == 1, "a zero scale is repaired to 1");
  }

  puts("empty layout");
  {
    static Layout e;
    defaults(e);
    JsonDocument d;
    toJson(e, d);
    static Layout back;
    CHECK(fromJson(back, d, err, sizeof err) && back.nScreens == 1 && back.nSources == 0, "defaults save and load");
  }

  printf("%s (%d failed)\n", fails ? "SOME FAILED" : "ALL PASS", fails);
  return fails ? 1 : 0;
}
