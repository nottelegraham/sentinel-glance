#include <ArduinoJson.h>
#include <cstdio>
#include <string>
#include "../src/bounded.h"
#include "../src/point_lookup.h"

static int fails = 0;
#define CHECK(cond, name) do { if (cond) printf("  ok   %s\n", name); else { printf("  FAIL %s\n", name); fails++; } } while (0)

int main() {
  { bounded::ReadBudget b(1000, 500, 100);
    CHECK(b.alive(1499) && !b.alive(1500), "time budget ends the read");
    CHECK(b.consume(60) && b.consume(40) && !b.consume(1), "byte budget ends the read");
    bounded::ReadBudget w(0xFFFFFF00u, 500, 10);
    CHECK(w.alive(100), "time budget survives the clock wrapping"); }
  { std::string big = "{\"inputs\":[";
    for (int i = 0; i < 2000; i++) { if (i) big += ","; big += "{\"did\":\"p" + std::to_string(i) + "\",\"value\":1.5}"; }
    big += "]}";
    bounded::BoundedDoc small(8 * 1024);
    CHECK(deserializeJson(small.doc, big) == DeserializationError::NoMemory, "an oversized answer is refused, not crashed on");
    bounded::BoundedDoc roomy(1024 * 1024);
    CHECK(deserializeJson(roomy.doc, big) == DeserializationError::Ok, "the same answer fits with room");
    double v = 0;
    CHECK(pointlookup::apex::lookup(roomy.doc.as<JsonObjectConst>(), "input:p1999", v) && v == 1.5, "lookup works on a bounded document");
    JsonDocument filter; filter["inputs"][0]["did"] = true;
    bounded::BoundedDoc f(256 * 1024);
    CHECK(deserializeJson(f.doc, big, ArduinoJson::DeserializationOption::Filter(filter)) == DeserializationError::Ok, "filtering works with the bounded allocator");
    CHECK(f.alloc.used() > 0, "allocator counts what it hands out"); }
  puts(fails ? "FAILED" : "ALL PASS");
  return fails ? 1 : 0;
}
