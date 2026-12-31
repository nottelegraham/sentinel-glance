// Sentinel Glance: controller identity, polling, doser reads, network task.
// Included once by main.cpp. Verbatim move out of main.cpp, no code change: the first step toward separate
// modules and per-display targets (see docs/DESIGN-layouts-and-targets.md).
#pragma once
// GET /api_wifi/v1/status → token. Blocking (≤ ~6 s).
static bool fetchIdentity(int i, const char* host) {
  BudgetClient client(10000, 16 * 1024);   // HTTPClient alone waits for ever if Wi-Fi drops halfway through an answer
  HTTPClient http;
  http.setConnectTimeout(4000);
  http.setTimeout(5000);
  String url = String("http://") + host + "/api_wifi/v1/status";
  if (!http.begin(client, url)) return false;
  int code = http.GET();
  if (code != 200) { http.end(); snprintf(dev[i].status, sizeof dev[i].status, code < 0 ? "no answer" : "status HTTP %d", code); return false; }
  String body;
  int got = readBudgetBody(http, client, body);
  http.end();
  if (got != 200) { strlcpy(dev[i].status, "answer cut off", 40); return false; }
  JsonDocument d;
  if (deserializeJson(d, body) != DeserializationError::Ok) { strlcpy(dev[i].status, "bad status JSON", 40); return false; }
  JsonObject cd = d["ConnectedDevice"];
  const char* mac = cd["MACaddress"] | "";
  uint32_t serial = cd["Serialnumber"] | 0u;
  uint8_t tok[8];
  if (!serial || !ghl::deriveToken(mac, serial, tok)) { strlcpy(dev[i].status, "no MAC/serial", 40); return false; }
  Lock l;
  memcpy(dev[i].token, tok, 8);
  dev[i].product = cd["ProductID"] | -1;
  dev[i].firmware = cd["FirmwareVersion"] | -1;
  dev[i].haveToken = true;
  dev[i].identityAt = millis();
  strlcpy(dev[i].status, "connecting", 40);
  return true;
}

static void onWs(int i, WStype_t type, uint8_t* p, size_t len) {
  DevState& d = dev[i];
  switch (type) {
    case WStype_CONNECTED: { Lock l; d.wsUp = true; d.waiting = false; d.lastRequest = 0; strlcpy(d.status, "connected", 40); } break;
    case WStype_DISCONNECTED: { Lock l; d.wsUp = false; d.waiting = false; if (d.haveToken) strlcpy(d.status, "reconnecting", 40); } break;
    case WStype_BIN: {
      Lock l;
      uint32_t now = millis();
      int n = ghl::parseRead(p, len, d.token, [&](uint16_t id, int32_t v) {
        if (id == ghl::REG_ALARM) d.alarm = v;
        else if (id == ghl::REG_LEAK) d.leak = v;
        else if (id == ghl::REG_RSSI) d.rssi = v;
        for (int t = 0; t < NUM_TILES; t++) {
          if (cfg.tile[t].device != i) continue;
          TileSpec s = tileSpec(cfg.tile[t]);
          if (s.reg == id) { tileState[t].value = v / s.divisor; tileState[t].valid = true; tileState[t].at = now; }
        }
        if (layoutActive) {
          for (int k = 0; k < lay.nSources; k++) {
            const layout::Source& ls = lay.src[k];
            if (ls.kind == layout::K_REG && ls.reg == id && devIndexFromId(ls.device) == i) {
              srcState[k].raw = v; srcState[k].valid = true; srcState[k].at = now;
            }
          }
        }
      });
      if (n >= 0) {
        d.waiting = false; d.lastReply = now; d.everReplied = true; answers++; d.backoff = 0;
        snprintf(d.status, sizeof d.status, "ok");
      }
    } break;
    default: break;
  }
}

// ---------- GHL API devices (ProfiLux 4, Mitras): one text GET at a time over ws://host/ghl-api/ ----------
// Read-only. Every command comes from ghlapi::buildGet(), which only builds allow-listed GETs.
WebSocketsClient wsApi[MAX_DEVICES];
struct ApiRun {
  bool started = false, up = false, waiting = false;
  int inflight = -1;      // layout source awaited
  int next = -1;          // layout source to ask next, -1 = idle until the next cycle
  uint32_t sentAt = 0, cycleAt = 0;
  int timeouts = 0;
};
ApiRun apiRun[MAX_DEVICES];
constexpr uint32_t API_CYCLE_MS = 15000, API_REPLY_MS = 5000;

// Next layout source of kind api on device i after `from`, or -1. Caller holds the lock.
static int nextApiSource(int i, int from) {
  for (int k = from + 1; k < lay.nSources; k++)
    if (lay.src[k].kind == layout::K_API && devIndexFromId(lay.src[k].device) == i) return k;
  return -1;
}

static void onWsApi(int i, WStype_t type, uint8_t* p, size_t len) {
  ApiRun& a = apiRun[i];
  switch (type) {
    case WStype_CONNECTED: { a.up = true; a.waiting = false; a.next = -1; a.cycleAt = 0; a.timeouts = 0; Lock l; strlcpy(dev[i].status, "connected", 40); } break;
    case WStype_DISCONNECTED: { a.up = false; a.waiting = false; Lock l; if (a.started) strlcpy(dev[i].status, "reconnecting", 40); } break;
    case WStype_TEXT: {
      char line[100];
      if (len == 0 || len >= sizeof line) break;
      memcpy(line, p, len); line[len] = 0;
      ghlapi::Reply r;
      ghlapi::parseReply(line, r);
      ghlapi::Outcome o = ghlapi::classify(r);
      if (o == ghlapi::Outcome::Ignore || !a.waiting) break;
      Lock l;
      uint32_t now = millis();
      int k = a.inflight;
      if (o == ghlapi::Outcome::Value) {
        if (k >= 0 && k < lay.nSources) { srcState[k].raw = r.num; srcState[k].valid = true; srcState[k].at = now; }
        dev[i].lastReply = now; dev[i].everReplied = true; answers++; dev[i].backoff = 0; strlcpy(dev[i].status, "ok", 40);
      } else if (o == ghlapi::Outcome::ApiOff) {
        if (k >= 0 && k < lay.nSources) srcState[k].valid = false;
        snprintf(dev[i].status, sizeof dev[i].status, "%s", ghlapi::nackText(-105));
      } else {   // this one value failed; the controller itself answered
        if (k >= 0 && k < lay.nSources) srcState[k].valid = false;
        dev[i].lastReply = now; dev[i].everReplied = true; answers++;
        snprintf(dev[i].status, sizeof dev[i].status, "%s", r.kind == ghlapi::Kind::Nack ? ghlapi::nackText(r.code) : "unexpected reply");
      }
      a.waiting = false; a.timeouts = 0;
      a.next = nextApiSource(i, k);
    } break;
    default: break;
  }
}

static void apiDevice(int i) {
  ApiRun& a = apiRun[i];
  char host[40]; bool want;
  { Lock l; strlcpy(host, cfg.dev[i].host, 40); want = devUsed(cfg.dev[i]) && cfg.dev[i].type == DEV_GHLAPI; }
  if (!want) { if (a.started) { wsApi[i].disconnect(); a = ApiRun(); } return; }
  if (!a.started) {
    wsApi[i].begin(host, 80, ghlapi::WS_PATH);
    wsApi[i].setReconnectInterval(5000);
    a.started = true;
    Lock l; strlcpy(dev[i].status, "connecting", 40);
  }
  wsApi[i].loop();
  if (!a.up) return;
  uint32_t now = millis();
  if (a.waiting && now - a.sentAt > API_REPLY_MS) {
    a.waiting = false; a.next = -1; a.timeouts++;
    { Lock l; strlcpy(dev[i].status, "no reply", 40); if (a.inflight >= 0 && a.inflight < lay.nSources) srcState[a.inflight].valid = false; }
    if (a.timeouts >= 3) { a.timeouts = 0; wsApi[i].disconnect(); }   // reconnects by itself
    return;
  }
  if (a.waiting) return;
  char cmd[64] = "";
  int k = -1;
  {
    Lock l;
    if (a.next < 0 && layoutActive && (a.cycleAt == 0 || now - a.cycleAt >= API_CYCLE_MS)) { a.next = nextApiSource(i, -1); a.cycleAt = now; }
    k = a.next;
    if (k >= 0 && (!layoutActive || k >= lay.nSources || !ghlapi::buildGet(lay.src[k].path, cmd, sizeof cmd))) { a.next = k >= 0 && k < lay.nSources ? nextApiSource(i, k) : -1; k = -1; }
  }
  if (k < 0) return;
  wsApi[i].sendTXT(cmd);
  a.inflight = k; a.waiting = true; a.sentAt = now; a.next = -1;
}

static void resetDevice(int i) {
  wsApi[i].disconnect();
  apiRun[i] = ApiRun();
  ws[i].disconnect();
  Lock l;
  dev[i].haveToken = false; dev[i].wsUp = false; dev[i].waiting = false; dev[i].nextAttempt = 0; dev[i].backoff = 0;
  for (int t = 0; t < NUM_TILES; t++) if (cfg.tile[t].device == i) tileState[t] = TileState();
  for (int k = 0; k < layout::MAX_SOURCES; k++)
    if (k < lay.nSources && devIndexFromId(lay.src[k].device) == i) srcState[k] = SrcState();
}

static void pumpDevice(int i) {
  DevState& d = dev[i];
  char host[40]; bool enabled;
  { Lock l; strlcpy(host, cfg.dev[i].host, 40); enabled = cfg.dev[i].enabled && host[0]; }
  if (!enabled) { if (d.haveToken) resetDevice(i); strlcpy(d.status, "disabled", 40); return; }
  bool notGhl; { Lock l; notGhl = cfg.dev[i].type != DEV_PROFILUX; }
  if (notGhl) { if (d.haveToken) resetDevice(i); return; }   // doser: readDoser(); GHL API: apiDevice(); Apex and Aquarino: part_poll.h
  uint32_t now = millis();

  if (!d.haveToken) {
    if (now < d.nextAttempt) return;
    if (fetchIdentity(i, host)) {
      ws[i].begin(host, 80, "/ws");
      ws[i].setReconnectInterval(5000);
    } else {
      d.nextAttempt = millis() + BACKOFF_MS[min(d.backoff, 4)];
      d.backoff++;
    }
    return;
  }

  ws[i].loop();
  now = millis();

  if (d.waiting && now - d.lastRequest > REPLY_TIMEOUT_MS) {       // watchdog: drop and reconnect
    strlcpy(d.status, "no reply, reconnecting", 40);
    d.waiting = false;
    ws[i].disconnect();
  }

  uint32_t last = d.everReplied ? d.lastReply : d.identityAt;
  if (now - last > reidentifyMs && now - d.identityAt > reidentifyMs) {   // start over from the status endpoint
    resetDevice(i);
    strlcpy(d.status, "re-identifying", 40);
  }
}

// One batched read: alarm, leak, and every register a tile on this controller uses.
static bool sendRead(int i) {
  DevState& d = dev[i];
  if (!d.haveToken || !d.wsUp || d.waiting) return false;
  uint32_t now = millis();
  {
    uint16_t regs[2 + NUM_TILES + layout::MAX_SOURCES]; uint8_t n = 0;
    regs[n++] = ghl::REG_ALARM; regs[n++] = ghl::REG_LEAK;
    {
      Lock l;
      for (int t = 0; t < NUM_TILES; t++) {
        if (cfg.tile[t].device != i || isPumpPreset(cfg.tile[t].preset)) continue;
        uint16_t r = tileSpec(cfg.tile[t]).reg;
        bool dup = false;
        for (int k = 0; k < n; k++) dup |= regs[k] == r;
        if (!dup) regs[n++] = r;
      }
      if (layoutActive) {
        for (int k = 0; k < lay.nSources; k++) {
          const layout::Source& ls = lay.src[k];
          if (ls.kind != layout::K_REG || devIndexFromId(ls.device) != i) continue;
          bool dup = false;
          for (int q = 0; q < n; q++) dup |= regs[q] == ls.reg;
          if (!dup) regs[n++] = ls.reg;
        }
      }
    }
    uint8_t frame[96];
    size_t len = ghl::buildRead(d.token, regs, n, frame);
    ws[i].sendBIN(frame, len);
    d.waiting = true; d.lastRequest = now;
  }
  return true;
}

// ---------- Doser 2.1: one short TCP connection per pump, read-only ----------
static bool readDoserPump(const char* host, int pump, int32_t* ml) {
  const doser::Pump& p = doser::PUMP[pump - 1];
  for (int attempt = 0; attempt < 2; attempt++) {
    WiFiClient c;
    int r = 0;
    if (c.connect(host, doser::PORT, 3000)) {
      c.write(p.req, doser::REQ_LEN);
      uint8_t buf[256]; size_t n = 0;
      uint32_t t0 = millis();
      while (millis() - t0 < 3000 && n < sizeof buf) {
        int a = c.available();
        if (a > 0) {
          n += c.read(buf + n, min((size_t)a, sizeof buf - n));
          r = doser::decode(buf, n, p.field, ml);
          if (r) break;
        } else if (!c.connected()) break;
        else delay(10);
      }
      c.stop();
    }
    if (r == 1) return true;
    delay(350);
  }
  return false;
}

// Reads every pump that a tile on this doser shows, then closes. Called on the doser's slot.
static void readDoser(int i) {
  char host[40]; int pumps[doser::PUMPS]; int np = 0;
  {
    Lock l;
    strlcpy(host, cfg.dev[i].host, 40);
    for (int p = 1; p <= doser::PUMPS; p++) {          // pumps shown on the Doser page or on a tile
      bool want = cfg.dev[i].pump[p - 1].show;
      for (int t = 0; t < NUM_TILES; t++)
        want |= cfg.tile[t].device == i && isPumpPreset(cfg.tile[t].preset) && cfg.tile[t].reg == p;
      if (layoutActive)
        for (int k = 0; k < lay.nSources; k++)
          want |= lay.src[k].kind == layout::K_PUMP && lay.src[k].pump == p && devIndexFromId(lay.src[k].device) == i;
      if (want) pumps[np++] = p;
    }
  }
  if (!np) { Lock l; strlcpy(dev[i].status, "no pumps selected", 40); return; }
  int ok = 0;
  for (int k = 0; k < np; k++) {
    int32_t ml;
    if (!readDoserPump(host, pumps[k], &ml)) continue;
    ok++;
    Lock l;
    uint32_t now = millis();
    PumpState& ps = pumpState[i][pumps[k] - 1];
    ps.ml = ml; ps.valid = true; ps.at = now;
    if (layoutActive) {
      for (int q = 0; q < lay.nSources; q++) {
        const layout::Source& ls = lay.src[q];
        if (ls.kind == layout::K_PUMP && ls.pump == pumps[k] && devIndexFromId(ls.device) == i) {
          srcState[q].raw = ml; srcState[q].valid = true; srcState[q].at = now;
        }
      }
    }
    for (int t = 0; t < NUM_TILES; t++) {
      const TileCfg& c = cfg.tile[t];
      if (c.device == i && isPumpPreset(c.preset) && c.reg == pumps[k]) {
        tileState[t].value = ml / tileSpec(c).divisor; tileState[t].valid = true; tileState[t].at = now;
      }
    }
  }
  Lock l;
  if (ok) { dev[i].lastReply = millis(); dev[i].everReplied = true; answers++; strlcpy(dev[i].status, "ok", 40); }
  else strlcpy(dev[i].status, "no answer on 10001", 40);
}

// Where the network task is right now. If it stays in one place for 4 s, loop() prints it, so a hang can be located.
static volatile const char* netWhere = "start";
static volatile uint32_t netWhereAt = 0;
#define NW(x) do { netWhere = (x); netWhereAt = millis(); } while (0)
// Joins the saved network again. `fullReset` also switches the radio off and on, which is what a power cycle does for Wi-Fi.
static void wifiRejoin(const char* ssid, const char* pass, bool fullReset) {
  Serial.printf("[wifi: %s]\n", fullReset ? "radio restart and rejoin" : "rejoin");
  bool ap = apActive, autoAp = apAuto;
  if (fullReset) {
    if (ap) stopAP();
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    delay(200);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
  } else {
    WiFi.disconnect();
    delay(100);
  }
  WiFi.begin(ssid, pass);
  if (fullReset && ap) startAP(autoAp);
}

// Back on Wi-Fi after an outage: sockets from before it are dead even if they still look open, so start fresh ones now.
static void freshSockets() {
  for (int i = 0; i < MAX_DEVICES; i++) {
    ws[i].disconnect();
    wsApi[i].disconnect();
    Lock l;
    dev[i].waiting = false; dev[i].nextAttempt = 0; dev[i].backoff = 0;
  }
  haPollNow = true;
}

static void netTask(void*) {
  for (int i = 0; i < MAX_DEVICES; i++)
  {
    ws[i].onEvent([i](WStype_t type, uint8_t* p, size_t len) { onWs(i, type, p, len); });
    wsApi[i].onEvent([i](WStype_t type, uint8_t* p, size_t len) { onWsApi(i, type, p, len); });
  }

  WiFi.persistent(false);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(false);   // wifi_watch.h does it: the library gives up for good after some disconnects

  char ssid[33], pass[65], tz[48];
  { Lock l; strlcpy(ssid, cfg.ssid, 33); strlcpy(pass, cfg.pass, 65); strlcpy(tz, cfg.tz, 48); recalcStale(); }
  if (ssid[0]) { WiFi.mode(WIFI_STA); WiFi.begin(ssid, pass); }
  else startAP(false);
  setupWeb();
  historyBegin();
  layoutBegin();

  wifiwatch::Watch watch;
  wifiwatch::Quiet quiet;
  uint32_t staSince = 0, lastRtcWrite = 0;
  bool ntpStarted = false;
  int slotDev = -1; uint32_t slotStart = 0, nextSlot = 0; bool slotSent = true;

  for (;;) {
    uint32_t now = millis();
    if (apActive) dns.processNextRequest();
    NW("web"); server.handleClient();

    if (rebootPending) { flushFine(); delay(1500); ESP.restart(); }
    if (apRequest) { apRequest = false; startAP(false); }

    bool up = WiFi.status() == WL_CONNECTED;
    if (up && !staUp) {
      staSince = now; snprintf(ipText, sizeof ipText, "%s", WiFi.localIP().toString().c_str());
      if (watch.everUp()) { Serial.printf("[wifi: back after %lu s]\n", (unsigned long)(watch.downFor(now) / 1000)); NW("freshSockets"); freshSockets(); }
    }
    staUp = up;
    if (ssid[0]) {
      wifiwatch::Action act = watch.tick(now, up, apActive && WiFi.softAPgetStationNum() > 0);
      if (act != wifiwatch::NONE) { NW("wifiRejoin"); wifiRejoin(ssid, pass, act == wifiwatch::RESET); }
      if (quiet.tick(now, up, answers)) { Serial.println("[wifi: connected but nothing answers, rejoining]"); WiFi.disconnect(); }   // the watch joins again 3 s later
    }
    if (up) staRssi = WiFi.RSSI();

    // No Wi-Fi: open the setup hotspot too, 30 s after power-on, or 5 min into an outage once it has worked (the hotspot
    // shares the radio and slows the way back, and most outages are just the router restarting)
    if (ssid[0] && !up && !apActive && watch.downFor(now) > (watch.everUp() ? 300000u : 30000u)) startAP(true);
    // Auto-opened hotspot closes once Wi-Fi has been up a minute and nobody is on it
    if (apActive && apAuto && up && now - staSince > 60000 && WiFi.softAPgetStationNum() == 0) stopAP();

    if (up && !ntpStarted) { configTzTime(tz, "pool.ntp.org", "time.nist.gov"); ntpStarted = true; }
    if (ntpStarted && sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED && now - lastRtcWrite > 3600000UL) {
      systemToRtc(); lastRtcWrite = now;
    }

    if (reconfigure) {
      reconfigure = false;
      { Lock l; strlcpy(tz, cfg.tz, 48); recalcStale(); }
      setenv("TZ", tz, 1); tzset();
      for (int i = 0; i < MAX_DEVICES; i++) resetDevice(i);
    }

    // OTA: on request from the setup page, and a daily check (first one 2 min after Wi-Fi comes up)
    static uint32_t nextOtaCheck = 0;
    if (up && !nextOtaCheck) nextOtaCheck = now + 120000;
    bool daily; { Lock l; daily = cfg.otaCheck; }
    if (up && (otaCheckReq || (daily && nextOtaCheck && (int32_t)(now - nextOtaCheck) >= 0))) {
      otaCheckReq = false; nextOtaCheck = millis() + 86400000UL;
      NW("otaCheck"); otaRun(0);
    }
    if (up && otaInstallReq) { otaInstallReq = false; otaRun(1); }

    if (up) {
      for (int i = 0; i < MAX_DEVICES; i++) {
        NW("pumpDevice"); pumpDevice(i); NW("apiDevice"); apiDevice(i);
        NW("apexDevice"); apexDevice(i); NW("aquarinoDevice"); aquarinoDevice(i);
      }
      NW("slot");

      // Slot scheduler: every 30 s hand the turn to the next enabled controller.
      now = millis();
      if ((int32_t)(now - nextSlot) >= 0) {
        int pick = -1;
        for (int k = 1; k <= MAX_DEVICES; k++) {
          int c = (slotDev + k + MAX_DEVICES) % MAX_DEVICES;
          bool en; { Lock l; en = devUsed(cfg.dev[c]) && cfg.dev[c].type <= DEV_DOSER; }
          if (en) { pick = c; break; }
        }
        slotDev = pick; slotStart = now; slotSent = pick < 0; nextSlot = now + SLOT_MS;
      }
      // Send as soon as the controller's socket is up, within the first 15 s of its slot.
      if (!slotSent) {
        bool isDoser; { Lock l; isDoser = cfg.dev[slotDev].type == DEV_DOSER; }
        if (isDoser) { NW("readDoser"); readDoser(slotDev); slotSent = true; }
        else if (now - slotStart < SLOT_SEND_WINDOW_MS && sendRead(slotDev)) slotSent = true;
      }
    }

    NW("history"); historyTick();   // one point per minute per tile (NaN when there's no fresh reading)
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}

