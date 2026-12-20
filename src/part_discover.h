// Sentinel Glance: find Neptune Apex and Aquarino KH units on the local network. Included once by main.cpp, after part_poll.h.
// The search (ported from Sentinel Alarm 1.9.4): sweep the local /24 for web servers, six sockets at a time, then ask each
// open server whether it is an Apex (/cgi-bin/status.json) or an Aquarino (/data.json?obj=header). Read-only GETs only.
#pragma once
#include <lwip/sockets.h>
#include <vector>
#include "discovery_scan.h"

struct DiscFound { char host[16]; char kind; char name[24]; };   // kind: 'A' Apex, 'Q' Aquarino, 'L' answers with a login prompt
struct DiscState {
  volatile int state = 0;                  // 0 idle, 1 running, 2 finished, 3 stopped early
  volatile int checked = 0, total = 0;
  char range[24] = "";
  DiscFound res[16]; int nres = 0;          // guarded by Lock
  uint32_t startedAt = 0;
} disc;
constexpr uint32_t DISC_BUDGET_MS = 180000, DISC_CONNECT_MS = 1000;

static uint32_t discToHost(IPAddress a) { return (uint32_t(a[0]) << 24) | (uint32_t(a[1]) << 16) | (uint32_t(a[2]) << 8) | a[3]; }
static void discIpText(uint32_t h, char* out, size_t n) { snprintf(out, n, "%u.%u.%u.%u", (unsigned)(h >> 24), (unsigned)((h >> 16) & 255), (unsigned)((h >> 8) & 255), (unsigned)(h & 255)); }

struct DiscTransport {
  uint32_t ip, mask;
  uint32_t now() const { return millis(); }
  bool connected() const {
    return WiFi.status() == WL_CONNECTED && uint32_t(millis() - disc.startedAt) < DISC_BUDGET_MS &&
           discToHost(WiFi.localIP()) == ip && discToHost(WiFi.subnetMask()) == mask;
  }
  void yield() const { vTaskDelay(pdMS_TO_TICKS(10)); }
  void close(int fd) const { lwip_close(fd); }
  int connect(uint32_t host) const {
    int fd = lwip_socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd < 0) return -2;
    if (lwip_fcntl(fd, F_SETFL, lwip_fcntl(fd, F_GETFL, 0) | O_NONBLOCK) < 0) { lwip_close(fd); return -2; }
    sockaddr_in a{};
    a.sin_family = AF_INET; a.sin_port = htons(80); a.sin_addr.s_addr = htonl(host);
    int rc = lwip_connect(fd, (sockaddr*)&a, sizeof a);
    if (rc == 0 || errno == EINPROGRESS) return fd;
    int err = errno;
    lwip_close(fd);
    return (err == ENOMEM || err == ENOBUFS || err == EMFILE || err == ENFILE) ? -2 : -1;
  }
  discovery::PortState state(int fd) const {
    fd_set w; FD_ZERO(&w); FD_SET(fd, &w);
    timeval tv{0, 0};
    int rc = lwip_select(fd + 1, nullptr, &w, nullptr, &tv);
    if (rc < 0) return discovery::PortState::Closed;
    if (!rc) return discovery::PortState::Pending;
    int err = 0; socklen_t len = sizeof err;
    if (lwip_getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) < 0) return discovery::PortState::Closed;
    return err == 0 ? discovery::PortState::Open : discovery::PortState::Closed;
  }
};

// Is the server at `ip` an Apex? Fills `name` from its hostname when it says one.
static discovery::ProbeResult discProbeApex(const char* ip, char* name, size_t nn) {
  bounded::BoundedDoc* bd = new bounded::BoundedDoc(48 * 1024);
  bool parsed, big;
  int code = apexRequest(ip, "/cgi-bin/status.json", AX_OPEN, "", "", String(), bd->doc, parsed, big);
  bool found = false;
  if (code == 200 && parsed) {
    JsonObjectConst root = bd->doc.as<JsonObjectConst>();
    JsonObjectConst b = root["istat"].is<JsonObjectConst>() ? root["istat"].as<JsonObjectConst>() : root;
    found = b["inputs"].is<JsonArrayConst>() || b["outputs"].is<JsonArrayConst>();
    if (found) strlcpy(name, b["hostname"] | "Apex", nn);
    else code = discovery::kInvalidStatusCode;
  } else if (code == 200) code = big ? HTTP_TOO_LARGE : discovery::kInvalidStatusCode;
  delete bd;
  return discovery::classifyProbe(found, code);
}

// Is the server at `ip` an Aquarino KH? Its header object carries HOST and FIR.
static bool discProbeAquarino(const char* ip, char* name, size_t nn) {
  JsonDocument d;
  if (!aquarinoGet(ip, "header", d)) return false;
  if (!d["HOST"].is<const char*>() || d["FIR"].isNull()) return false;
  strlcpy(name, d["HOST"].as<const char*>(), nn);
  return true;
}

static void discoverTask(void*) {
  uint32_t ip = discToHost(WiFi.localIP()), mask = discToHost(WiFi.subnetMask());
  int prefix = __builtin_popcount(mask);
  if (prefix < 22 || prefix > 30) { prefix = 24; mask = 0xFFFFFF00u; }
  uint32_t net = ip & mask, first = net + 1, last = (net | ~mask) - 1;
  { Lock l; snprintf(disc.range, sizeof disc.range, "%u.%u.%u.%u/%d", (unsigned)(net >> 24), (unsigned)((net >> 16) & 255), (unsigned)((net >> 8) & 255), (unsigned)(net & 255), prefix);
    disc.total = last - first; disc.checked = 0; }
  DiscTransport io{discToHost(WiFi.localIP()), discToHost(WiFi.subnetMask())};
  std::vector<uint32_t> open; open.reserve(64);
  bool done = discovery::scanPorts<6>(first, last, ip, DISC_CONNECT_MS, io,
      [&](uint32_t h) { if (open.size() < 64) open.push_back(h); },
      [&](uint32_t n) { disc.checked = n; });
  bool stopped = !done;
  for (uint32_t h : open) {
    if (stopped || !io.connected()) { stopped = true; break; }
    char ipt[16]; discIpText(h, ipt, sizeof ipt);
    char name[24] = ""; char kind = 0;
    discovery::ProbeResult r = discProbeApex(ipt, name, sizeof name);
    if (r == discovery::ProbeResult::Apex) kind = 'A';
    else if (r == discovery::ProbeResult::Login) { kind = 'L'; strlcpy(name, "needs a login", sizeof name); }
    else if (discProbeAquarino(ipt, name, sizeof name)) kind = 'Q';
    if (!kind) continue;
    Lock l;
    if (disc.nres < 16) { DiscFound& f = disc.res[disc.nres++]; strlcpy(f.host, ipt, sizeof f.host); f.kind = kind; strlcpy(f.name, name, sizeof f.name); }
  }
  disc.state = stopped ? 3 : 2;
  vTaskDelete(nullptr);
}

static bool discoverStart() {
  if (disc.state == 1 || WiFi.status() != WL_CONNECTED) return false;
  { Lock l; disc.nres = 0; disc.checked = 0; disc.total = 0; disc.range[0] = 0; }
  disc.startedAt = millis(); disc.state = 1;
  if (xTaskCreate(discoverTask, "discover", 12288, nullptr, 1, nullptr) != pdPASS) { disc.state = 0; return false; }
  return true;
}
