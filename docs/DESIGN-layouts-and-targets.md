# Sentinel Glance: configurable layouts and multiple display targets

Status: design draft for review. No firmware has changed yet.

## 1. Goal

One firmware family that finds GHL devices on the local network, reads them directly over Wi-Fi, and shows whatever the user chooses on a small display. A web app served by the device lets the user build the screens: pick a device, pick a value (a register or an API path), pick how it is drawn.

Rules that stay:
- Direct to the GHL device. No Sentinel Flash, no cloud.
- No Home Assistant integration: no MQTT, no auto-discovery entities.
- Read-only. The device never writes to a controller. The code path for the GHL API only builds `GET` lines.
- Light theme, consistent with the other Sentinel tools.
- Accuracy first: a value that was not read, or is stale, is shown as stale, never as a number.

## 2. Display targets

| Target | Screen | Input | Notes |
|---|---|---|---|
| `core2` (M5Stack Core2) | 320x240 landscape, color | touch | Current target. Glow back (NeoPixel), RTC, battery. |
| `aitrip28` (AITRIP 2.8" ESP32-S3) | 240x320 portrait, color | capacitive touch | Display and touch chips are NOT known yet (ILI9341V/FT6336G or ST7789/CST328 are both seen on this board family). Driver is written only after the chips are read off the board. |
| `crowpanel42` (Elecrow CrowPanel 4.2" e-paper) | 400x300, 1-bit | buttons, no touch found | ESP32-S3 N8R8, SSD1683. Slow refresh, no color, no animation. |

Each target is a PlatformIO environment with a small display driver. Everything above the driver (network, devices, layout, renderer, web app) is shared.

## 3. Layers

```
web app (served from the device)
   |  layout.json, sources, devices
layout engine ---- renderer (widgets -> 1-bit or 16-bit canvas) ---- display driver (per target)
   |
source table  <-- poller (one device per 30 s slot)
   |
device drivers:  ghl_api (P4, Mitras)   mini_ws (Mini, Light)   doser21 (Doser 2.1)
   |
discovery (mDNS, then subnet sweep) -> device registry (identity = serial / MAC, not IP)
```

Today `src/main.cpp` is one 1,500-line file with M5Unified calls throughout. Milestone 1 splits it with no behavior change.

## 4. Device drivers

| Driver | Devices | Transport | Status |
|---|---|---|---|
| `mini_ws` | ProfiLux Mini, Light (Wi-Fi) | binary frames, `ws://host/ws`, token from MAC and serial | Exists. Read-only. |
| `doser21` | Master Doser 2.1 (and 2.x) | raw TCP port 10001, one short connection per pump | Exists. May accept one client at a time: untested. |
| `ghl_api` | ProfiLux 4 / 4.1 / 4e and variants, Mitras LX7, LX7 IL, LX8 | GHL API plain-text GET over WebSocket `ws://host/ghl-api/` | New. From GHL API reference v1.1. |

### 4.1 `ghl_api` facts, from GHL's reference (v1.1: P4 7.52, LX7 1.22, LX8 2.05)
- Command `GET resource[index] feature[subindex]`, reply `ACK <value>` or `NACK (code)`. Indexes start at 0. Case-insensitive.
- WebSocket: text frames only, up to 25 clients. On connect the device sends two greeting lines (`client #x`, `server->count() #y`): skip them. Replies go to every connected client, and currently arrive twice: match replies to our own request and ignore the duplicate.
- TCP port 10002 serves one client at a time. We do not use it, so we never lock out GHL Connect.
- The API is off by default and off again after every firmware update. `NACK (-105)` = off. The device screen must say "GHL API is off on this controller: turn it on under System > GHL API (read-only is enough)".
- Read-only is enough. We never send `SET`.
- Identity: `GET SYSTEM SERIALNUMBER`, `GET SYSTEM FIRMWARE` (both text). Time: `GET SYSTEM UNIXTIME`.
- Values we can show (ProfiLux): `SENSOR[0..31] ACTVALUE[unit]`, `DESVALUE`, `DESCRIPTION` (names, 16 chars); `SWITCHCHANNEL[0..63] ACTSTATE`, `ACTCURRENT`; `DOSER[0..31] FILLLEVEL` and `CAPACITY` (mL); `LEVELSENSOR[0..15] ACTSTATE`; `FLOWSENSOR[0..3] ACTFLOW`; `KHDIRECTOR ACTVALUE`, `DESVALUE`; `IONDIRECTOR[0..4] ACTVALUE`; `ILLUMINATION[n] ACTBRIGHTNESS`, `MASTERBRIGHTNESS`.
- Mitras: `SENSOR ACTVALUE` (heat sink temperature only), `ILLUMINATION[n] ACTBRIGHTNESS`, `MASTERBRIGHTNESS`, `SYSTEM`. Light scenes, maintenance, feed pause, water change and thunderstorm are SET-only: nothing to read back, so they are not displayable.
- No documented alarm register. Alarm state comes from the sensor `DATARECORD` status mask (bit 8 = alarm, bit 9 = sensor error, bit 10 = communication error), level/flow states, and our own thresholds.
- Requirements: P4 firmware 7.31 or later (some features 7.52), Mitras LX7 1.14 or later (some 1.22), Wi-Fi module firmware 7141 or later.
- Not covered by the API (per GHL): ProfiLux Mini/Light, Doser 2.x/3.

### 4.2 Reads are always allow-listed
A source of kind `api` stores a path such as `SENSOR[0] ACTVALUE[0]`. The firmware and the web app both check it against a GET-only allow-list built from the table above. Anything else is rejected at save time and again before sending.

## 5. Sources

A source is one readable value:

```json
{ "id": "s1", "device": "d1", "kind": "api",  "path": "SENSOR[0] ACTVALUE[1]", "label": "Display tank", "unit": "F", "decimals": 1, "scale": 1 }
{ "id": "s2", "device": "d2", "kind": "reg",  "reg": 10000, "scale": 100, "decimals": 2, "unit": "", "label": "pH" }
{ "id": "s3", "device": "d3", "kind": "pump", "pump": 1, "capacityML": 5000, "label": "Pump 1" }
```

- `reg` is the existing Mini/Light register read (value / scale).
- `pump` is the existing Doser 2.1 read. Container size is entered by the user (the 2.1 does not report it). For `api` dosers, `CAPACITY` is read from the controller: no manual entry.
- Names: when a device supports `DESCRIPTION`, the web app offers the controller's own name as the default label.
- Several sources on the same device are batched into one slot.

## 6. Layout (schema v2)

A layout is a list of screens. Each screen has one grid per display profile, so one saved setup drives all three displays.

Grid cells are 40 px: `core2` 8x6, `aitrip28` 6x8, `crowpanel42` 10x7 (20 px margin top and bottom).

```json
{
  "version": 2,
  "screens": [
    { "id": "home", "title": "Reef",
      "profiles": {
        "core2":       [ { "w": "number", "src": "s1", "x": 0, "y": 0, "cw": 4, "ch": 3 },
                         { "w": "number", "src": "s2", "x": 4, "y": 0, "cw": 4, "ch": 3 } ],
        "aitrip28":    [ { "w": "number", "src": "s1", "x": 0, "y": 0, "cw": 6, "ch": 3 } ],
        "crowpanel42": [ { "w": "number", "src": "s1", "x": 0, "y": 0, "cw": 5, "ch": 4 } ]
      } }
  ],
  "thresholds": { "s1": { "low": 76, "high": 80 } },
  "rotateSec": 10
}
```

Widgets: `number` (big value, label, unit), `dot` (state), `bar` (doser or fill percent), `spark` (small history graph), `alarms` (list), `clock`, `text`. Touch targets on color displays open a detail graph, as today. On e-paper, buttons page between screens.

Per-profile rules (the renderer, not the user, enforces these):
- Color profiles: alarm = red tile, stale = grey with age.
- E-paper: no color. Alarm = inverted tile (white on black) with a heavy border. Stale = hatched value with age. No animation.
- E-paper refreshes only when a displayed value changes, plus a periodic full refresh to clear ghosting. Partial-refresh behaviour on this panel is unverified: to be tested on hardware.

## 7. Storage and migration

- Layout lives in a file on the device flash (LittleFS), not in the NVS blob: it will outgrow NVS's size limit. Device list and Wi-Fi stay in the existing config.
- First boot after the update converts the old four tiles (`TileCfg`) into schema v2 sources and a `core2` home screen with the same look, so existing users lose nothing.
- Export and import the whole layout as one JSON file from the web app.
- History (7 days at 1 minute, 90 days at 15 minutes) is currently keyed by tile. It moves to keyed-by-source for `spark` widgets, with a fixed cap on sources that record history (memory budget to be measured, not guessed).

## 8. Web app

Served by the device, phone first, works on a laptop and in a car browser. Tabs:
1. **Screens**: live preview of the chosen display profile (renders the same layout JSON in the browser), drag to place, resize, per-profile layouts, undo.
2. **Sources**: add a value. Pick a device, then browse the register catalog (Mini/Light) or the GHL API resources (P4, Mitras), or type a register or path. "Read now" shows the live value before saving. Registers with only a name and no verified meaning are tagged "unverified".
3. **Devices**: discovered devices with model, firmware, API on or off, and which driver applies. Manual add. A device is remembered by serial or MAC.
4. **Display**: brightness, rotation, night mode, alarm light, rotate interval, per profile.
5. **System**: Wi-Fi, time zone, firmware update (GitHub or .bin upload, as today), history download, layout export and import.

The register catalog (about 1,340 Mini/Light registers) ships compressed in flash and is loaded by the page on demand.

## 9. Discovery

1. mDNS first. A Mini's status JSON reports `NetworkServices.mDNS.ws = 80`, so it probably advertises itself. The service type string is unverified: check with `dns-sd -B _ws._tcp` before relying on it.
2. Fallback: sweep the device's own /24 for port 80, call `/api_wifi/v1/status` on responders. For a P4, whether the Wi-Fi module answers that status call is unverified: if it does not, open `ws://host/ghl-api/` and send `GET SYSTEM SERIALNUMBER`.
3. Doser 2.1: fingerprint by the unauthenticated web page (HTTP 401, "Ralink HTTPD", realm "A11"), then one brief port 10001 check of two pump fields. A Mini also answers on 10001, so the two-field check is required.
4. Skip or tag Sentinel Flash bridges (status JSON DeviceName "Sentinel Flash", zeroed MAC).
5. Sweeping is opt-in and rate limited. It never runs on a loop.

Product ID is used only to pick a driver, and any unknown ID is shown as "unknown device". Only IDs 23, 24, 25 and 50 are verified against real hardware.

## 10. Build and test plan

Milestones, each buildable and flashable on its own:
1. Split `main.cpp` into modules; add `[env:core2]` parity check. No behavior change.
2. Layout v2: schema, migration, renderer, new web editor, Core2.
3. `ghl_api` driver for P4 and Mitras, with a mock server for host tests.
4. Discovery.
5. `aitrip28` target (after the chips are identified).
6. `crowpanel42` target.

Tests: host-side unit tests for the codecs (the repo already has `test/codec_test.cpp`), layout schema validation, the GET allow-list, and the migration. The web preview is also the renderer's reference output.

## 11. Ecosystems, setup and builds

### 11.1 Setup must be easy
Everyday setup is a wizard. The layout editor (section 8) sits behind a "Customize" button.

1. **Reach the setup page.** With no Wi-Fi the Glance opens its own hotspot and the page is at `192.168.8.1` (exists today). After it joins Wi-Fi the page answers at a fixed name (`glance.local`, proposed) and the display shows the address and a QR code. The page is served by the device, so it needs no internet.
2. **Join Wi-Fi.** Scan, pick, password.
3. **"What do you want to watch?"** Tick one or more ecosystems: GHL, Apex, Aquarino KH (HYDROS later).
4. **Find devices.** Scan for the ticked ecosystems, list what was found (name, model, firmware, what it can show), tick the ones to use. Manual add stays available.
5. **First screen.** The Glance builds a sensible screen per display from the ticked devices: the obvious values (temperature, pH, KH, doser fill, alarms). Nothing to configure to get a working display.

### 11.2 Ecosystems are plug-ins on one shared platform
- Shared: layout engine, renderer, display drivers, web app shell, Wi-Fi, OTA, discovery framework, history.
- Per ecosystem: a driver (how to find and read it), a value catalog (what can be shown), and default screens.
- The web app loads only the catalogs of the ecosystems that were ticked, so the page stays small.

| Ecosystem | Driver status |
|---|---|
| GHL | Mini/Light and Doser 2.1 exist. ProfiLux 4 / Mitras via the official API: planned (section 4). |
| Apex | Protocol known, from the `sentinel-alarm` firmware (`ApexClient`). Two routes: `GET /cgi-bin/status.json` (older firmware; open, or HTTP Basic with the local login), and for REST firmware `POST /rest/login` (the only POST) returning a session cookie, then `GET /rest/status`. Read inputs, outputs and, with a login, module data (Trident and DOS levels in mL). The identity check wants `inputs` or `outputs` arrays plus a hostname or serial. Point ids follow `input:<did>` and `output:<did>`. Large setups need an ESP32-S3 with 16 MB flash and 8 MB PSRAM, so the combined build targets the N16R8 boards. The local login is typed on the setup page, kept on the device only, and never shown again. |
| Aquarino KH | Protocol known, from `PROTOCOL.md` in the Sentinel KH repo. Plain HTTP, no login: `GET /data.json?obj=<name>` with `header`, `home` (KH value, high/low, trend), `auto` (running, last, next, progress, error), `status` (probe mV, noise, levels, network) and `ph`. Reads only; Glance never sends `/command`. The device serves one request at a time and answers 503 when busy, so requests are serial, spaced apart and retried. Tests run every few hours, so a 60 s poll is plenty. Identity comes from `header` (firmware, host name) and mDNS is on. |
| HYDROS | Later. Needs extra hardware (no local data from CoralVue). |

### 11.3 Builds
- One PlatformIO environment per board (`core2`, `aitrip28`, `crowpanel42`), and per board a combined firmware with every ecosystem driver plus trimmed single-ecosystem builds (GHL-only, Apex-only, Aquarino-only) for boards where the combined one does not fit.
- The setup wizard only offers ecosystems the installed firmware contains.
- Releases carry every combination as separate files.

### 11.4 Space (measured where possible)
- Core2 partition table (read from an older local build of this project): two update slots of 6.25 MB each, plus a 3.38 MB LittleFS area for history, layout and catalogs.
- That older build's `firmware.bin` is 1,355,648 bytes (1.29 MB, about 22% of a slot). It predates v0.5.0 (the source was about 1,250 lines against 1,536 today), so today's build is somewhat larger. The current size is not available: GitHub shows no releases and its build logs need a login. The first CI run after the next push gives the real number.
- CrowPanel 4.2": 8 MB flash. The standard 8 MB ESP32 partition layout gives smaller update slots (about 3.2 MB each, typical, not read from this board). Combined builds may not fit there.
- The 3.38 MB LittleFS area on the Core2 is shared by history logs, the layout and the value catalogs. A budget for each is needed before the catalogs grow.

## 12. Open items (not verified)

- P4 and Mitras behaviour has not been tested against real hardware. No ProfiLux 4 register has been read over Wi-Fi yet by this project.
- mDNS service type for the Mini and any P4 behaviour of the status endpoint.
- Doser 2.1 single-client limit, and pumps 2 to 5 fill-level codes.
- AITRIP display and touch chips; CrowPanel partial-refresh behaviour and button map.
- Flash and RAM headroom on the Core2 with the web app, catalogs and history together (see 11.4: current firmware size not yet measured).
- Apex and Aquarino KH drivers: protocols are known from existing firmware and docs (section 11) but neither has been run from the Glance firmware yet; Apex REST field names and the Aquarino `status` fields need a live check on the real devices.
- `glance.local` (mDNS responder) on each board, and the setup flow on a phone joining the hotspot (captive portal behaviour differs between phones).
