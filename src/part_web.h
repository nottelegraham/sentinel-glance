// Sentinel Glance: Wi-Fi access point, GitHub update, setup web server.
// Included once by main.cpp. Verbatim move out of main.cpp, no code change: the first step toward separate
// modules and per-display targets (see docs/DESIGN-layouts-and-targets.md).
#pragma once
// Network task: Wi-Fi, setup web server, controller polling
// ==========================================================================================

static void startAP(bool automatic) {
  if (apActive) return;
  WiFi.mode(cfg.ssid[0] ? WIFI_AP_STA : WIFI_AP);
  WiFi.softAPConfig(AP_IP, AP_IP, IPAddress(255, 255, 255, 0));
  WiFi.softAP(apName);
  dns.start(53, "*", AP_IP);
  apActive = true; apAuto = automatic;
}

static void stopAP() {
  if (!apActive) return;
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  apActive = false; apAuto = false;
}

volatile bool apRequest = false;   // set by the UI's "Start setup hotspot" button

// ---------- OTA: GitHub release check and install, verified TLS ----------
static void otaSetStatus(const char* fmt, ...) {
  Lock l; va_list ap; va_start(ap, fmt); vsnprintf(otaStatus, sizeof otaStatus, fmt, ap); va_end(ap);
}

// Reads the latest release's tag and its firmware.bin download URL.
static void otaCheckGithub() {
  otaSetStatus("Checking GitHub...");
  WiFiClientSecure tls; tls.setCACert(OTA_CA_PEM);
  HTTPClient http;
  String url = String("https://api.github.com/repos/") + GITHUB_REPO + "/releases/latest";
  if (!http.begin(tls, url)) { otaSetStatus("Check failed: bad URL"); return; }
  http.setUserAgent(String("sentinel-glance/") + FW_VERSION);
  http.addHeader("Accept", "application/vnd.github+json");
  http.setTimeout(10000);
  int code = http.GET();
  if (code != 200) { http.end(); otaSetStatus(code == 404 ? "No release published yet" : "Check failed (HTTP %d)", code); return; }
  JsonDocument filter;
  filter["tag_name"] = true;
  filter["assets"][0]["name"] = true;
  filter["assets"][0]["browser_download_url"] = true;
  JsonDocument d;
  DeserializationError e = deserializeJson(d, http.getStream(), DeserializationOption::Filter(filter));
  http.end();
  if (e) { otaSetStatus("Check failed: bad reply"); return; }
  const char* tag = d["tag_name"] | "";
  const char* bin = "";
  for (JsonObject a : d["assets"].as<JsonArray>()) if (strcmp(a["name"] | "", FW_ASSET) == 0) bin = a["browser_download_url"] | "";
  Lock l;
  strlcpy(otaLatest, tag, sizeof otaLatest);
  strlcpy(otaUrl, bin, sizeof otaUrl);
  if (!bin[0]) snprintf(otaStatus, sizeof otaStatus, "Release %s has no %s", tag, FW_ASSET);
  else if (versionNewer(tag, FW_VERSION)) snprintf(otaStatus, sizeof otaStatus, "Update %s available", tag);
  else snprintf(otaStatus, sizeof otaStatus, "Up to date (latest %s)", tag);
}

static void flushFine();
static void otaInstallGithub() {
  char url[200]; { Lock l; strlcpy(url, otaUrl, sizeof url); }
  if (!url[0]) { otaSetStatus("Check for an update first"); return; }
  otaSetStatus("Downloading...");
  WiFiClientSecure tls; tls.setCACert(OTA_CA_PEM);
  httpUpdate.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);   // github.com → release-assets host
  httpUpdate.rebootOnUpdate(false);
  httpUpdate.onProgress([](int cur, int total) { if (total > 0) otaProgress = (int)(cur * 100LL / total); });
  otaProgress = 0;
  t_httpUpdate_return r = httpUpdate.update(tls, url);
  otaProgress = -1;
  if (r == HTTP_UPDATE_OK) { otaSetStatus("Installed. Restarting..."); flushFine(); delay(1500); ESP.restart(); }
  otaSetStatus("Update failed: %s", httpUpdate.getLastErrorString().c_str());
}

// The TLS handshake to GitHub is long, CPU-heavy work. On the network task (core 0) it starved the idle task for over
// 5 s and the watchdog restarted the Core2 two minutes after every boot. It runs in its own task on core 1 instead.
static volatile bool otaBusy = false;
static void otaTaskBody(void* mode) {
  if ((intptr_t)mode == 0) otaCheckGithub(); else otaInstallGithub();
  otaBusy = false;
  vTaskDelete(nullptr);
}
static void otaRun(int mode) {
  if (otaBusy) return;
  otaBusy = true;
  if (xTaskCreatePinnedToCore(otaTaskBody, "ota", 20480, (void*)(intptr_t)mode, 0, nullptr, 1) != pdPASS) {
    otaBusy = false; otaSetStatus("Not enough memory to check now");
  }
}

static void sendJson(JsonDocument& d, int code = 200) {
  String s; serializeJson(d, s);
  server.send(code, "application/json", s);
}

static void setupWeb() {
  server.on("/", HTTP_GET, [] { server.send_P(200, "text/html", SETUP_PAGE); });
  server.on("/api/config", HTTP_GET, [] {
    JsonDocument d;
    { Lock l; configToJson(cfg, d, false); }
    sendJson(d);
  });
  server.on("/api/config", HTTP_POST, [] {
    JsonDocument in;
    if (deserializeJson(in, server.arg("plain")) != DeserializationError::Ok) { server.send(400, "text/plain", "bad json"); return; }
    bool wifiChanged;
    {
      Lock l;
      char oldSsid[33], oldPass[65];
      bool oldPower = cfg.powerFromBack;
      TileCfg oldTiles[NUM_TILES]; memcpy(oldTiles, cfg.tile, sizeof oldTiles);
      strlcpy(oldSsid, cfg.ssid, sizeof oldSsid); strlcpy(oldPass, cfg.pass, sizeof oldPass);
      configFromJson(cfg, in);
      wifiChanged = strcmp(oldSsid, cfg.ssid) || strcmp(oldPass, cfg.pass) || oldPower != cfg.powerFromBack;
      if (cfg.powerFromBack && !oldPower) M5.Power.setExtOutput(false);   // stop driving pin 28 right away
      for (int t = 0; t < NUM_TILES; t++)   // a tile pointed at a different reading starts a fresh history
        if (oldTiles[t].device != cfg.tile[t].device || oldTiles[t].preset != cfg.tile[t].preset || oldTiles[t].reg != cfg.tile[t].reg)
          if (!layoutActive) clearTileHistory(t);
      saveConfig(cfg);
    }
    reconfigure = true; haPollNow = true; haResolved[0] = 0;
    JsonDocument out; out["ok"] = true; out["reboot"] = wifiChanged;
    sendJson(out);
    if (wifiChanged) rebootPending = true;
  });
  server.on("/api/ota", HTTP_GET, [] {
    JsonDocument d;
    { Lock l;
      d["version"] = FW_VERSION; d["latest"] = otaLatest; d["status"] = otaStatus; d["progress"] = otaProgress;
      d["available"] = otaLatest[0] && otaUrl[0] && versionNewer(otaLatest, FW_VERSION); d["repo"] = GITHUB_REPO; }
    sendJson(d);
  });
  server.on("/api/ha", HTTP_GET, [] {
    JsonDocument d;
    { Lock l;
      d["status"] = haStatus; d["on"] = cfg.haOn; d["tokenSet"] = cfg.haToken[0] != 0;
      d["ageSec"] = haValsAt ? (int)((millis() - haValsAt) / 1000) : -1; d["history"] = haHaveHist;
      d["via"] = haUseIp ? "ip" : "name"; }
    sendJson(d);
  });
  server.on("/api/ha/now", HTTP_POST, [] { haPollNow = true; server.send(202, "application/json", "{\"ok\":true}"); });
  server.on("/api/ota/check", HTTP_POST, [] { otaCheckReq = true; server.send(202, "application/json", "{\"ok\":true}"); });
  server.on("/api/ota/install", HTTP_POST, [] { otaInstallReq = true; server.send(202, "application/json", "{\"ok\":true}"); });
  // Firmware upload from the setup page: multipart POST of a .bin built for this board.
  server.on("/api/ota/upload", HTTP_POST, [] {
    bool ok = !Update.hasError();
    server.send(ok ? 200 : 500, "application/json", ok ? "{\"ok\":true}" : "{\"ok\":false}");
    if (ok) { otaSetStatus("Installed. Restarting..."); rebootPending = true; }
  }, [] {
    HTTPUpload& u = server.upload();
    if (u.status == UPLOAD_FILE_START) {
      otaSetStatus("Receiving %s", u.filename.c_str());
      if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) otaSetStatus("Update failed: %s", Update.errorString());
    } else if (u.status == UPLOAD_FILE_WRITE) {
      if (Update.isRunning() && Update.write(u.buf, u.currentSize) != u.currentSize) otaSetStatus("Update failed: %s", Update.errorString());
    } else if (u.status == UPLOAD_FILE_END) {
      if (!Update.end(true)) otaSetStatus("Update failed: %s", Update.errorString());   // checks the image before switching
      otaProgress = -1;
    } else if (u.status == UPLOAD_FILE_ABORTED) { Update.abort(); otaProgress = -1; otaSetStatus("Upload aborted"); }
  });
  server.on("/api/scan", HTTP_GET, [] {
    int n = WiFi.scanNetworks();
    JsonDocument d; JsonArray a = d.to<JsonArray>();
    for (int i = 0; i < n; i++) {
      String s = WiFi.SSID(i);
      if (s.isEmpty()) continue;
      bool dup = false;
      for (JsonVariant v : a) if (s == v.as<const char*>()) { dup = true; break; }
      if (!dup) a.add(s);
    }
    WiFi.scanDelete();
    sendJson(d);
  });
  server.on("/api/history.csv", HTTP_GET, [] {   // ?r=7d (1-minute rows) or ?r=90d (15-minute rows)
    bool coarse = server.arg("r") == "90d";
    server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server.sendHeader("Content-Disposition", coarse ? "attachment; filename=glance_90d.csv" : "attachment; filename=glance_7d.csv");
    server.send(200, "text/csv", "");
    String out = "time";
    int ncol = NUM_TILES;
    { Lock l; if (layoutActive) ncol = lay.nSources; for (int t = 0; t < ncol; t++) { out += ","; out += layoutActive ? lay.src[t].label : cfg.tile[t].label; } }
    out += "\n";
    int len = coarse ? COARSE_LEN : FINE_LEN;
    int32_t last; { Lock l; last = coarse ? coarseLast : fineLast; }
    for (int32_t w = last - len + 1; last >= 0 && w <= last; w++) {
      float v[NH]; bool any = false;
      { Lock l; for (int t = 0; t < ncol; t++) { v[t] = ringGet(coarse ? coarseH : fineH, len, last, t, w); any |= !isnan(v[t]); } }
      if (!any) continue;
      time_t ts = (time_t)w * (coarse ? 900 : 60);
      tm lt; localtime_r(&ts, &lt);
      char b[24]; strftime(b, sizeof b, "%Y-%m-%d %H:%M", &lt);
      out += b;
      for (int t = 0; t < ncol; t++) { out += ","; if (!isnan(v[t])) out += String(v[t], 3); }
      out += "\n";
      if (out.length() > 2048) { server.sendContent(out); out = ""; }
    }
    if (out.length()) server.sendContent(out);
    server.sendContent("");
  });
  // ---- screen layout (the web editor at /editor reads and writes these) ----
  server.on("/editor", HTTP_GET, [] { server.send_P(200, "text/html", EDITOR_PAGE); });
  server.on("/api/apex/points", HTTP_GET, [] {   // ?d=1..6: the Apex's pickable points, for the editor's browse list
    int d = server.hasArg("d") ? server.arg("d").toInt() - 1 : -1;
    if (d < 0 || d >= MAX_DEVICES) { server.send(400, "application/json", "{\"error\":\"bad controller\"}"); return; }
    String pts; char why[32] = "";
    if (!apexBrowse(d, pts, why, sizeof why)) { String e = String("{\"error\":\"") + why + "\"}"; server.send(502, "application/json", e); return; }
    server.send(200, "application/json", pts);
  });
  server.on("/api/layout", HTTP_GET, [] {
    layout::Layout* n = new layout::Layout();
    bool active = layoutActive;
    if (active) { Lock l; *n = lay; } else layoutFromTiles(*n);
    JsonDocument d; layout::toJson(*n, d);
    delete n;
    server.sendHeader("X-Layout-Active", active ? "1" : "0");
    sendJson(d);
  });
  server.on("/api/layout", HTTP_POST, [] {
    JsonDocument in;
    if (deserializeJson(in, server.arg("plain")) != DeserializationError::Ok) { server.send(400, "application/json", "{\"ok\":false,\"error\":\"bad JSON\"}"); return; }
    char err[96] = "";
    JsonDocument out;
    bool ok = layoutSet(in.as<JsonVariantConst>(), err, sizeof err);
    out["ok"] = ok;
    if (!ok) out["error"] = err;
    sendJson(out, ok ? 200 : 400);
  });
  server.on("/api/layout/reset", HTTP_POST, [] { layoutReset(); server.send(200, "application/json", "{\"ok\":true}"); });
  server.on("/api/layout/live", HTTP_GET, [] {   // what each source reads right now, for the editor's preview
    static const char* STAT[] = {"ok", "low", "high", "alarm", "stale", "nodata"};
    JsonDocument d; JsonArray a = d["sources"].to<JsonArray>();
    {
      Lock l;
      uint32_t now = millis();
      for (int i = 0; layoutActive && i < lay.nSources; i++) {
        const layout::Source& s = lay.src[i];
        int di = devIndexFromId(s.device);
        bool have = srcState[i].valid;
        char v[16]; layout::formatValue(s, have, srcState[i].raw, v, sizeof v);
        layout::Status st = layout::statusFor(s, have, srcState[i].raw, di >= 0 ? (uint32_t)dev[di].alarm : 0, have ? (now - srcState[i].at) / 1000 : 0);
        JsonObject o = a.add<JsonObject>();
        o["id"] = s.id; o["value"] = v; o["status"] = STAT[st];
      }
    }
    d["active"] = layoutActive;
    sendJson(d);
  });
  server.on("/api/status", HTTP_GET, [] {   // read-only JSON for Home Assistant or curl
    JsonDocument d;
    {
      Lock l;
#if defined(BOARD_AITRIP) || defined(BOARD_EINK) || defined(BOARD_E32R35T)
      d["touch"]["n"] = M5.Touch.touches; d["touch"]["x"] = M5.Touch.lastRawX(); d["touch"]["y"] = M5.Touch.lastRawY();
#endif
      JsonArray t = d["tiles"].to<JsonArray>();
      for (int i = 0; i < NUM_TILES; i++) {
        JsonObject o = t.add<JsonObject>();
        o["label"] = cfg.tile[i].label;
        if (tileState[i].valid) o["value"] = tileState[i].value; else o["value"] = nullptr;
        o["unit"] = tileSpec(cfg.tile[i]).unit;
      }
      JsonArray c = d["controllers"].to<JsonArray>();
      for (int i = 0; i < MAX_DEVICES; i++) {
        if (!devUsed(cfg.dev[i])) continue;
        JsonObject o = c.add<JsonObject>();
        o["name"] = cfg.dev[i].name; o["host"] = cfg.dev[i].host; o["type"] = cfg.dev[i].type == DEV_DOSER ? "doser" : (cfg.dev[i].type == DEV_GHLAPI ? "ghl-api" : "profilux");
        o["product"] = dev[i].product;
        o["online"] = dev[i].everReplied && millis() - dev[i].lastReply < staleMs;
        o["alarm"] = dev[i].alarm; o["leak"] = dev[i].leak; o["firmware"] = dev[i].firmware;
      }
    }
    sendJson(d);
  });
  server.onNotFound([] {
    if (apActive) { server.sendHeader("Location", "http://192.168.8.1/"); server.send(302, "text/plain", ""); }
    else server.send(404, "text/plain", "not found");
  });
  server.begin();
}

