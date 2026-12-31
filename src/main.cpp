// Sentinel Glance: four-tile at-a-glance display for GHL ProfiLux controllers (Mini, Light Wi-Fi, ProfiLux 4)
// and GHL Master Doser 2.1, up to six devices.
// Hardware: M5Stack Core2, AITRIP ESP32-S3 2.8" touchscreen, LCDWIKI E32R35T 3.5" touchscreen or CrowPanel 4.2" E-Ink (see board.h), plus a NeoPixel alarm light inside the back (G25) or on Port A (G32 / G33).
// Read-only: the Glance only sends register READ requests. It never writes to a controller.
//
//   Home      : clock, hamburger menu, alarm bell, four tiles. Tap a tile for its graph.
//   Detail    : 1 h / 6 h / 24 h history, min / max / average, limit lines.
//   Menu      : Alarms, Settings, Network & setup, About.
//   Setup page: http://<glance-ip>/  (or 192.168.8.1 on the "Glance-xxxx" hotspot)
//   Updates   : upload a firmware .bin on the setup page, or install the latest GitHub release from it.

#include "board.h"
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <HTTPClient.h>
#include <WebSocketsClient.h>
#include <Adafruit_NeoPixel.h>
#include <esp_sntp.h>
#include <LittleFS.h>
#include <Update.h>
#include <HTTPUpdate.h>
#include <WiFiClientSecure.h>
#include <math.h>
#include "ghl_codec.h"
#include "config.h"
#include "webpage.h"
#include "editorpage.h"
#include "ota_certs.h"
#include "wifi_watch.h"

static const char* FW_VERSION = "0.14.0";
static const char* GITHUB_REPO = "nottelegraham/sentinel-glance";   // releases carry firmware.bin
#ifdef BOARD_AITRIP
static const char* FW_ASSET = "firmware-aitrip.bin";
#elif defined(BOARD_EINK)
static const char* FW_ASSET = "firmware-eink.bin";
#elif defined(BOARD_E32R35T)
static const char* FW_ASSET = "firmware-e32r35t.bin";
#else
static const char* FW_ASSET = "firmware.bin";
#endif

// ---------- timing ----------
// One controller is read per 30 s slot, in turn across the enabled controllers.
// Two controllers → each is read once a minute; six → every 3 minutes.
constexpr uint32_t SLOT_MS = 30000;
constexpr uint32_t SLOT_SEND_WINDOW_MS = 15000;   // a slot waits this long for its socket, then gives up
constexpr uint32_t REPLY_TIMEOUT_MS = 15000;
// Offline after 3 missed turns, at least 3 minutes. Set from the number of enabled controllers.
volatile uint32_t staleMs = 180000, reidentifyMs = 300000;
constexpr uint32_t BACKOFF_MS[] = {2000, 5000, 10000, 15000, 30000};

// ---------- glow: NeoPixel(s) on Port A (G32 or G33) or the M5GO Bottom2 (G25) ----------
Adafruit_NeoPixel glow(1, 32, NEO_GRB + NEO_KHZ800);
int glowPinNow = -1, glowCountNow = 0;

// ---------- shared state (guarded by mtx) ----------
SemaphoreHandle_t mtx;
struct Lock { Lock() { xSemaphoreTake(mtx, portMAX_DELAY); } ~Lock() { xSemaphoreGive(mtx); } };

Config cfg;
volatile bool reconfigure = false, rebootPending = false;

struct DevState {
  bool haveToken = false;
  uint8_t token[8];
  int product = -1, firmware = -1;
  bool wsUp = false, waiting = false, everReplied = false;
  uint32_t lastReply = 0, lastRequest = 0, nextAttempt = 0, identityAt = 0;
  int backoff = 0;
  int alarm = 0, leak = 0, rssi = 0;
  char status[40] = "starting";
};
DevState dev[MAX_DEVICES];
WebSocketsClient ws[MAX_DEVICES];

struct TileState { bool valid = false; float value = NAN; uint32_t at = 0; };
TileState tileState[NUM_TILES];
struct PumpState { bool valid = false; int32_t ml = 0; uint32_t at = 0; };
PumpState pumpState[MAX_DEVICES][NUM_PUMPS];

static void recalcStale() {   // caller holds the lock
  int n = 0;
  for (int i = 0; i < MAX_DEVICES; i++) n += devUsed(cfg.dev[i]);
  staleMs = std::max<uint32_t>(180000, (uint32_t)std::max(n, 1) * SLOT_MS * 3);
  reidentifyMs = staleMs + 120000;
}

// OTA state for the setup page and About screen
volatile bool otaCheckReq = false, otaInstallReq = false;
char otaLatest[24] = "", otaStatus[64] = "", otaUrl[200] = "";
volatile int otaProgress = -1;   // percent while installing

// network status for the UI
volatile bool apActive = false, apAuto = false, staUp = false;
char apName[24];
char ipText[20] = "";
volatile int staRssi = 0;
volatile uint32_t answers = 0;   // goes up with every good answer from anything on the network (see wifi_watch.h)

WebServer server(80);
DNSServer dns;
const IPAddress AP_IP(192, 168, 8, 1);

// ---------- helpers ----------
static uint16_t C(uint32_t rgb) {   // 0xRRGGBB → RGB565
  return ((rgb >> 8) & 0xF800) | ((rgb >> 5) & 0x07E0) | ((rgb >> 3) & 0x001F);
}

static int64_t daysFromCivil(int y, unsigned m, unsigned d) {   // UTC date → days since 1970-01-01
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int64_t)doe - 719468;
}

static bool timeValid() { return time(nullptr) > 1704067200; }   // after 2024-01-01

// "v0.5.1" > "0.5.0"? Compares up to three numeric parts; a leading "v" is ignored.
static bool versionNewer(const char* a, const char* b) {
  int x[3] = {0}, y[3] = {0};
  if (*a == 'v' || *a == 'V') a++;
  if (*b == 'v' || *b == 'V') b++;
  sscanf(a, "%d.%d.%d", &x[0], &x[1], &x[2]);
  sscanf(b, "%d.%d.%d", &y[0], &y[1], &y[2]);
  for (int k = 0; k < 3; k++) if (x[k] != y[k]) return x[k] > y[k];
  return false;
}

static void rtcToSystem() {
  auto dt = M5.Rtc.getDateTime();
  if (dt.date.year < 2024) return;
  time_t t = (time_t)(daysFromCivil(dt.date.year, dt.date.month, dt.date.date) * 86400LL +
                      dt.time.hours * 3600 + dt.time.minutes * 60 + dt.time.seconds);
  timeval tv{t, 0};
  settimeofday(&tv, nullptr);
}

static void systemToRtc() {
  time_t now = time(nullptr);
  tm u; gmtime_r(&now, &u);
  m5::rtc_datetime_t dt;
  dt.date.year = u.tm_year + 1900; dt.date.month = u.tm_mon + 1; dt.date.date = u.tm_mday; dt.date.weekDay = u.tm_wday;
  dt.time.hours = u.tm_hour; dt.time.minutes = u.tm_min; dt.time.seconds = u.tm_sec;
  M5.Rtc.setDateTime(dt);
}

#include "part_history.h"   // 7-day and 90-day history (ring buffers, flash logs)
#include "part_layout.h"   // saved screen layout (sources and screens) in LittleFS
#include "part_poll.h"   // Neptune Apex and Aquarino KH readers
#include "part_ha.h"   // Home Assistant reader for the two-page dashboard
#include "part_web.h"   // Wi-Fi access point, GitHub update, setup web server
#include "part_net.h"   // controller identity, polling, doser reads, network task
#include "part_ui_core2.h"   // Core2 display: drawing, screens, touch input, alarm glow
#include "part_ha_ui.h"   // two-page Home Assistant dashboard
#ifdef BOARD_EINK
#include "part_quanta.h"   // Quanta Controller reader for E-Ink page 3
#include "part_eink_ui.h"   // E-Ink version of the dashboard, roller input and refresh plan
#endif
// ==========================================================================================

void setup() {
  mtx = xSemaphoreCreateMutex();
  loadConfig(cfg);   // before M5.begin: the power input decides the M-Bus 5 V direction

  auto mc = M5.config();
  // USB-C: the Core2 drives 5 V out on M-Bus pin 28 (feeds the Jewel).
  // Power from the back: pin 28 is an input; the Core2 must NOT drive it.
  mc.output_power = !cfg.powerFromBack;
  M5.begin(mc);
  M5.Power.setExtOutput(!cfg.powerFromBack);
  M5.Speaker.setVolume(140);

  for (int t = 0; t < NH; t++) {   // ~1.2 MB of history in PSRAM
    fineH[t] = (float*)ps_malloc(FINE_LEN * sizeof(float));
    coarseH[t] = (float*)ps_malloc(COARSE_LEN * sizeof(float));
    for (int k = 0; k < FINE_LEN; k++) fineH[t][k] = NAN;
    for (int k = 0; k < COARSE_LEN; k++) coarseH[t][k] = NAN;
    qSum[t] = 0; qCnt[t] = 0;
  }
  gbuf = (float*)ps_malloc(max(FINE_LEN, COARSE_LEN) * sizeof(float));

  uint64_t efuse = ESP.getEfuseMac();   // bytes LSB-first: last two MAC bytes are 4 and 5
  snprintf(apName, sizeof apName, "Glance-%02X%02X", (unsigned)((efuse >> 32) & 0xFF), (unsigned)((efuse >> 40) & 0xFF));

  setenv("TZ", cfg.tz, 1); tzset();
  rtcToSystem();


#ifdef BOARD_EINK
  Serial.begin(115200);
  cv.setColorDepth(8);
  cv.setPsram(false);
  cv.createSprite(EK_W, EK_H);
  einkInit();
  einkUiInit();
#elif defined(BOARD_E32R35T)
  if (!cv.begin()) Serial.println("[no memory for the screen buffer]");
#else
  cv.setColorDepth(16);
  cv.setPsram(true);
  cv.createSprite(320, 240);
#endif

  xTaskCreatePinnedToCore(netTask, "net", 12288, nullptr, 1, nullptr, 0);
  xTaskCreatePinnedToCore(haTask, "ha", 10240, nullptr, 1, nullptr, 1);
#ifdef BOARD_EINK
  xTaskCreatePinnedToCore(quantaTask, "quanta", 8192, nullptr, 1, nullptr, 1);
#endif
}

static uint32_t swallowUntil = 0;   // the touch that wakes the screen at night does nothing else

#ifdef BOARD_EINK
void loop() {
  { static uint32_t lastAt = 0; uint32_t at = netWhereAt;
    if (at && (uint32_t)(millis() - at) > 4000 && at != lastAt) { lastAt = at; Serial.printf("[net stuck 4 s in: %s]\n", (const char*)netWhere); } }
  einkLoop();
}
#else
void loop() {
  {   // a stuck network task: say where, once per stall
    static uint32_t lastAt = 0;
    uint32_t at = netWhereAt;
    if (at && (uint32_t)(millis() - at) > 4000 && at != lastAt) { lastAt = at; Serial.printf("[net stuck 4 s in: %s]\n", (const char*)netWhere); }
  }
  M5.update();
  takeSnapshot();
  evaluateAlarms();

  if (alarmCount > prevAlarmCount && sc.beep) {
    M5.Speaker.tone(2800, 120); delay(170); M5.Speaker.tone(2800, 120);
  }
  prevAlarmCount = alarmCount;

  // Night: dim or blank the screen between nightStart and nightEnd. A touch wakes it for a
  // minute (that touch isn't passed to the UI); an alarm brings it to full brightness.
  static uint32_t wakeUntil = 0;
  bool night = false;
  if (sc.nightMode && timeValid() && sc.nightStart != sc.nightEnd) {
    time_t tnow = time(nullptr); tm lt; localtime_r(&tnow, &lt);
    int h = lt.tm_hour;
    night = sc.nightStart < sc.nightEnd ? (h >= sc.nightStart && h < sc.nightEnd)
                                        : (h >= sc.nightStart || h < sc.nightEnd);
  }
  bool awake = (int32_t)(wakeUntil - millis()) > 0;
  bool resting = night && !awake && alarmCount == 0;

  static int lastBright = -1;
  const uint8_t bright[] = {50, 110, 180, 255};
  int want = resting ? (sc.nightMode == 1 ? 12 : 0) : bright[sc.brightness];
  if (want != lastBright) { lastBright = want; M5.Display.setBrightness(want); }
  if (resting && screen != HOME && screen != SETUP) screen = HOME;   // fall back to Home overnight

  bool setupOnly = apActive && !staUp && !sc.ssid[0];
  if (setupOnly) screen = SETUP; else if (screen == SETUP) screen = HOME;

  auto td = M5.Touch.getDetail();
  bool anyPress = td.wasPressed() || M5.BtnA.wasPressed() || M5.BtnB.wasPressed() || M5.BtnC.wasPressed();
  if (resting && anyPress) { wakeUntil = millis() + 60000; touchAt = millis(); swallowUntil = millis() + 400; }
  if (night && awake && anyPress) wakeUntil = millis() + 60000;
  if (td.wasClicked() && (int32_t)(swallowUntil - millis()) <= 0) { touchAt = millis(); tap(td.x, td.y); }

  bool btnAUsed = false;   // A already opened the menu this frame: do not also treat it as Back
  if (screen == HOME && haDashActive() && (int32_t)(swallowUntil - millis()) <= 0) {   // dashboard: A = menu, B = page 1, C = page 2, swipe = other page
    if (M5.BtnA.wasClicked()) { screen = MENU; btnAUsed = true; touchAt = millis(); }
    if (M5.BtnB.wasClicked()) { haPage = 0; touchAt = millis(); }
    if (M5.BtnC.wasClicked()) { haPage = 1; touchAt = millis(); }
#if defined(BOARD_AITRIP) || defined(BOARD_E32R35T)   // no screen buttons on these boards: home: swipe right = settings, swipe left = page 2; page 2: swipe right = back to home
    if (td.wasFlicked() && abs(td.distanceX()) > 40 && abs(td.distanceX()) > abs(td.distanceY())) {
      if (td.distanceX() > 0) { if (haPage) haPage = 0; else { screen = MENU; btnAUsed = true; } } else haPage = 1;
      touchAt = millis();
    }
#else
    if (td.wasFlicked() && abs(td.distanceX()) > 40 && abs(td.distanceX()) > abs(td.distanceY())) { haPage ^= 1; touchAt = millis(); }
#endif
  }
  else if (screen != HOME && screen != SETUP && haDashActive() && (int32_t)(swallowUntil - millis()) <= 0) {   // from any other screen: B = page 1, C = page 2
    if (M5.BtnB.wasClicked()) { haPage = 0; screen = HOME; touchAt = millis(); }
    if (M5.BtnC.wasClicked()) { haPage = 1; screen = HOME; touchAt = millis(); }
  }
  // Home alternates tiles / doser page every rotateSec; a touch pauses it for a minute
  uint32_t nowMs = millis();
  if (!doserCount) homePage = 0;
  else if (screen == HOME && sc.rotateSec && nowMs - touchAt > 60000 && nowMs - pageAt >= sc.rotateSec * 1000UL) {
    homePage ^= 1; pageAt = nowMs;
  }
  if (M5.BtnA.wasClicked() && !btnAUsed && (int32_t)(swallowUntil - millis()) <= 0 && screen != HOME && screen != SETUP)
    screen = (screen == DETAIL || screen == MENU) ? HOME : (screen == ALARMS ? alarmsFrom : MENU);

#ifdef BOARD_E32R35T
  if (M5.Boot.wasClicked()) { screen = HOME; haPage = 0; homePage = 0; touchAt = millis(); }
#endif

  auto paint = [] {
  cv.fillScreen(C(COL_BG));
#ifdef BOARD_E32R35T
  if (M5.Touch.calOn) { drawTouchSetup(); return; }
#endif
  switch (screen) {
    case HOME: drawHome(); break;
    case DETAIL: drawDetail(); break;
    case MENU: drawMenu(); break;
    case ALARMS: drawAlarms(); break;
    case SETTINGS: drawSettings(); break;
    case SETTINGS2: drawSettings2(); break;
    case NETWORK: drawNetwork(); break;
    case ABOUT: drawAbout(); break;
    case SETUP: drawSetup(); break;
  }
#ifdef BOARD_E32R35T
  if (!M5.Touch.calibrated) drawTouchHint();
#endif
  };
#ifdef BOARD_E32R35T   // a frame takes a while here (16 strips), so draw twice a second and right after a touch
  static uint32_t paintedAt = 0, resentAt = 0;
  static bool wasCal = false;
  bool act = anyPress || td.wasClicked() || td.wasFlicked() || M5.Boot.wasClicked() || M5.Touch.calOn != wasCal;
  if (millis() - resentAt >= 60000) { resentAt = millis(); cv.resendAll(); }   // in case electrical noise upset the screen
  if (act || millis() - paintedAt >= 500) {
    paintedAt = millis(); wasCal = M5.Touch.calOn;
    cv.frame(paint, [] { M5.Touch.sample(); });
  }
#else
  paint();
  cv.pushSprite(0, 0);
#endif

  updateGlow();
  delay(30);
}
#endif
