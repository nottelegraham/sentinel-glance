#include <ArduinoJson.h>
#include <cstdio>
#include <strings.h>
#include "../src/point_lookup.h"

static int fails = 0;
static bool near(double a, double b) { return a - b < 0.001 && b - a < 0.001; }
#define CHECK(cond, name) do { if (cond) printf("  ok   %s\n", name); else { printf("  FAIL %s\n", name); fails++; } } while (0)

static const char* APEX = R"({"istat":{"hostname":"Apex","serial":"AC5:00000","type":"AC5",
 "inputs":[{"did":"base_Temp","type":"Temp","name":"MTEMP","value":79.2},{"did":"base_pH","type":"pH","name":"PHCALR","value":"6.06"},{"did":"bad","type":"x","name":"n","value":null}],
 "outputs":[{"did":"2_1","type":"outlet","name":"Heater","status":["AON","","OK"],"watt":120.5,"amp":1.1},
            {"did":"2_2","type":"outlet","name":"Pump","status":["OFF","","OK"]},
            {"did":"2_3","type":"outlet","name":"Skimmer","status":["TBL","","OK"]},
            {"did":"d1","type":"dos","name":"Dose","status":["AON","","OK",1000,742.5]},
            {"did":"d2","type":"outlet","name":"NotDos","status":["AON","","OK",1000,500]}],
 "modules":[{"abaddr":5,"hwtype":"TRI","name":"Trident","present":true,"extra":{"levels":[3.5,10,20,30]}},
            {"abaddr":6,"hwtype":"FMM","name":"FMM"}]}})";

int main() {
  JsonDocument d;
  deserializeJson(d, APEX);
  JsonObjectConst r = d.as<JsonObjectConst>();
  double v = 0;
  using namespace pointlookup;
  puts("apex");
  CHECK(apex::lookup(r, "input:base_Temp", v) && near(v, 79.2), "probe value");
  CHECK(apex::lookup(r, "input:base_pH", v) && near(v, 6.06), "probe value sent as text");
  CHECK(!apex::lookup(r, "input:bad", v), "null value is not a number");
  CHECK(!apex::lookup(r, "input:missing", v), "unknown probe");
  CHECK(apex::lookup(r, "output:2_1", v) && v == 1, "outlet on");
  CHECK(apex::lookup(r, "output:2_2", v) && v == 0, "outlet off");
  CHECK(!apex::lookup(r, "output:2_3", v), "table-controlled outlet has no plain state");
  CHECK(apex::lookup(r, "output:2_1:watt", v) && near(v, 120.5), "outlet watts");
  CHECK(apex::lookup(r, "output:2_1:amp", v) && v > 1.09 && v < 1.11, "outlet amps");
  CHECK(!apex::lookup(r, "output:2_2:watt", v), "no watts reported");
  CHECK(apex::lookup(r, "dose:d1:remaining", v) && near(v, 742.5), "dose remaining");
  CHECK(apex::lookup(r, "dose:d1:capacity", v) && v == 1000, "dose capacity");
  CHECK(!apex::lookup(r, "dose:d2:remaining", v), "not a DOS output");
  CHECK(apex::lookup(r, "module:5:waste", v) && near(v, 3.5), "Trident waste");
  CHECK(apex::lookup(r, "module:5:reagent_a", v) && v == 30, "Trident reagent A");
  CHECK(apex::lookup(r, "module:5:reagent_c", v) && v == 10, "Trident reagent C");
  CHECK(!apex::lookup(r, "module:6:waste", v), "module without levels");
  CHECK(!apex::lookup(r, "nonsense", v) && !apex::lookup(r, ":x", v) && !apex::lookup(r, "input:", v), "malformed ids");
  {
    JsonDocument flat; deserializeJson(flat, R"({"hostname":"Apex","inputs":[{"did":"base_Temp","value":78}]})");
    CHECK(apex::lookup(flat.as<JsonObjectConst>(), "input:base_Temp", v) && v == 78, "REST shape without istat");
  }

  {
    JsonDocument out; JsonArray a = out.to<JsonArray>();
    apex::list(r, a);
    bool temp = false, heater = false, rem = false, tri = false, watt = false;
    for (JsonObject o : a) {
      const char* id = o["id"];
      if (!strcmp(id, "input:base_Temp")) temp = near(o["value"].as<double>(), 79.2);
      if (!strcmp(id, "output:2_1")) heater = o["value"].as<double>() == 1 && !strcmp(o["name"], "Heater");
      if (!strcmp(id, "dose:d1:remaining")) rem = near(o["value"].as<double>(), 742.5);
      if (!strcmp(id, "module:5:reagent_a")) tri = near(o["value"].as<double>(), 30);
      if (!strcmp(id, "output:2_1:watt")) watt = true;
    }
    CHECK(temp && heater && rem && tri && watt, "browse list names the points a person can pick");
    JsonDocument none; JsonArray e = none.to<JsonArray>(); JsonDocument junk; deserializeJson(junk, "{}");
    apex::list(junk.as<JsonObjectConst>(), e);
    CHECK(e.size() == 0, "browse list of nothing is empty");
  }

  puts("aquarino");
  JsonDocument h; deserializeJson(h, R"({"CFG":{"pH":0},"VAL":{"Alkalinity":{"VL":8.12,"UNT":"dKH"}},"KPY":{"PH Health":{"vl":97,"unt":"%"},"CO2":{"vl":null}}})");
  JsonDocument p; deserializeJson(p, R"({"VL":7.71,"IST":"Undefined","LST":[1,2.5]})");
  CHECK(aquarino::lookup(h, "VAL.Alkalinity.VL", v) && near(v, 8.12), "KH value");
  CHECK(aquarino::lookup(h, "KPY.PH Health.vl", v) && v == 97, "name with a space");
  CHECK(!aquarino::lookup(h, "KPY.CO2.vl", v), "null");
  CHECK(!aquarino::lookup(h, "VAL.Alkalinity.UNT", v), "text is not a number");
  CHECK(!aquarino::lookup(h, "VAL.Nope.VL", v), "missing key");
  CHECK(aquarino::lookup(p, "VL", v) && near(v, 7.71), "top-level key");
  CHECK(aquarino::lookup(p, "LST.1", v) && near(v, 2.5), "array position");
  CHECK(!aquarino::lookup(p, "IST", v), "Undefined is not a number");
  CHECK(!aquarino::lookup(p, "VL..x", v) && !aquarino::lookup(p, "", v), "empty segment");
  char obj[16]; const char* key = nullptr;
  CHECK(aquarino::split("home:VAL.Alkalinity.VL", obj, sizeof obj, &key) && !strcmp(obj, "home") && !strcmp(key, "VAL.Alkalinity.VL"), "split");
  CHECK(aquarino::split("Out:KH", obj, sizeof obj, &key), "Out object allowed");
  CHECK(!aquarino::split("Graph:x", obj, sizeof obj, &key), "Graph is not allowed");
  CHECK(!aquarino::split("Log:x", obj, sizeof obj, &key), "Log is not allowed");
  CHECK(!aquarino::split("home:", obj, sizeof obj, &key) && !aquarino::split("home", obj, sizeof obj, &key), "needs a key");
  CHECK(!aquarino::split("home&obj=Log:x", obj, sizeof obj, &key), "no way to smuggle another request");

  puts(fails ? "FAILED" : "ALL PASS");
  return fails;
}
