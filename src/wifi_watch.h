// Sentinel Glance: decides when to retry a lost Wi-Fi connection. Plain C++, no radio calls, so test/wifi_watch_test.cpp
// can run it on a PC. part_net.h carries out what it asks for.
//
// Why this exists: the ESP32 Arduino library's own auto-reconnect gives up for good when the router ends the connection
// with "station leaving" (reason 8), which routers and mesh systems send when they restart or move a device to another
// node. Until v0.14.0 the Glance relied on that library and needed a restart. Now it keeps trying for as long as it takes.
#pragma once
#include <cstdint>

namespace wifiwatch {

enum Action : uint8_t { NONE = 0, RETRY, RESET };   // RETRY: join again. RESET: switch the radio off and on, then join.

constexpr uint32_t FIRST_RETRY_MS = 3000;       // after a drop
constexpr uint32_t BOOT_RETRY_MS = 12000;       // the join started at power-on gets this long
constexpr uint32_t RETRY_MS = 20000;            // long enough for a full scan, the handshake and an address
constexpr uint32_t GUEST_RETRY_MS = 60000;      // somebody is on the setup hotspot: a join attempt disturbs it, so go easy
constexpr int RESET_EVERY = 4;                  // every 4th attempt also restarts the radio

class Watch {
 public:
  // Call often. `up`: joined and has an address. `guest`: somebody is connected to the setup hotspot.
  Action tick(uint32_t now, bool up, bool guest) {
    if (up) { down_ = false; everUp_ = true; tries_ = 0; return NONE; }
    if (!down_) { down_ = true; downAt_ = lastTry_ = now; wait_ = everUp_ ? FIRST_RETRY_MS : BOOT_RETRY_MS; return NONE; }
    uint32_t wait = guest && wait_ < GUEST_RETRY_MS ? GUEST_RETRY_MS : wait_;
    if (uint32_t(now - lastTry_) < wait) return NONE;
    lastTry_ = now; wait_ = RETRY_MS; tries_++;
    return !guest && tries_ % RESET_EVERY == 0 ? RESET : RETRY;
  }
  bool everUp() const { return everUp_; }
  uint32_t downFor(uint32_t now) const { return down_ ? now - downAt_ : 0; }

 private:
  bool down_ = false, everUp_ = false;
  uint32_t downAt_ = 0, lastTry_ = 0, wait_ = 0;
  int tries_ = 0;
};

// The other failure: Wi-Fi says it is connected but nothing gets through. If things answered before and then every one of
// them goes quiet, join again. Waits 10 minutes, then 20, 40, 60, so a switched-off tank does not cause constant rejoining.
class Quiet {
 public:
  // `answers`: a counter that goes up with every good answer from anything. Returns true when it is time to rejoin.
  bool tick(uint32_t now, bool up, uint32_t answers) {
    if (!up || !answers) { since_ = now; return false; }
    if (answers != seen_) { seen_ = answers; since_ = now; wait_ = FIRST_MS; return false; }
    if (uint32_t(now - since_) < wait_) return false;
    since_ = now; wait_ = wait_ * 2 > MAX_MS ? MAX_MS : wait_ * 2;
    return true;
  }
  static constexpr uint32_t FIRST_MS = 600000, MAX_MS = 3600000;

 private:
  uint32_t seen_ = 0, since_ = 0, wait_ = FIRST_MS;
};

}  // namespace wifiwatch
