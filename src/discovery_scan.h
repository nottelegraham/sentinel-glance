// Sentinel Glance: find web servers on the local network. Ported from Sentinel Alarm 1.9.4 (DiscoveryScan.h).
// Portable scheduling only; the transport owns the sockets, so the tests drive it with a fake.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace discovery {

enum class PortState { Pending, Closed, Open };

// Platform-independent scheduling; transport owns all socket operations.
// Slots are refilled independently, without waiting for a whole batch.
template <size_t N, class Transport, class Found, class Progress, class ResourceFailure>
bool scanPorts(uint32_t first, uint32_t last, uint32_t skip,
               uint32_t timeoutMs, Transport& io, Found found, Progress progress, ResourceFailure resourceFailure) {
  static_assert(N > 0, "discovery needs at least one socket slot");
  struct Slot { int fd = -1; bool assigned = false; uint32_t host = 0, started = 0; } slots[N];
  uint32_t next = first, done = 0;
  bool exhausted = first > last;
  bool completed = false;
  for (;;) {
    if (!io.connected()) break;
    bool active = false;
    for (auto& slot : slots) {
      if (!slot.assigned && !exhausted) {
        uint32_t host = next;
        if (next == last) exhausted = true;
        else ++next;
        if (host == skip) continue;
        slot.host = host;
        slot.started = io.now();
        slot.assigned = true;
      }
      if (slot.assigned && slot.fd < 0) {
        slot.fd = io.connect(slot.host);
        // -2 means temporary local socket/resource exhaustion, not a closed
        // remote port. Retain this address until resources recover or time out.
        if (slot.fd == -2 && uint32_t(io.now() - slot.started) < timeoutMs) {
          active = true;
          continue;
        }
        if (slot.fd < 0) {
          if (slot.fd == -2) resourceFailure(slot.host);
          slot.assigned = false;
          progress(++done);
          continue;
        }
        slot.started = io.now();
      }
      if (slot.fd < 0) continue;
      PortState state = io.state(slot.fd);
      if (state != PortState::Pending || uint32_t(io.now() - slot.started) >= timeoutMs) {
        io.close(slot.fd);
        slot.fd = -1;
        slot.assigned = false;
        progress(++done);
        if (state == PortState::Open) found(slot.host);
      } else {
        active = true;
      }
    }
    if (exhausted && !active) { completed = true; break; }
    io.yield();
  }
  for (auto& slot : slots) if (slot.fd >= 0) io.close(slot.fd);
  return completed;
}

// What one web server's answer to the probe means (Apex: /cgi-bin/status.json).
//   Apex        valid Apex status
//   Login       HTTP 401/403: asks for a login. Many devices do this, so it is
//               reported for the user to check, never treated as an Apex.
//   NotApex     a definite answer that isn't Apex status (404, a web page,
//               other JSON...). Resolved: nothing more to learn.
//   Unverified  no usable answer (timeout, dropped connection, server error,
//               response too large to read). Unresolved: it might be an Apex.
enum class ProbeResult { Apex, Login, NotApex, Unverified };   // the same classes are used for an Aquarino probe

constexpr int kInvalidStatusCode = -104;   // matches apextransport::kInvalidStatus

inline ProbeResult classifyProbe(bool found, int code) {
  if (found) return ProbeResult::Apex;
  if (code == 401 || code == 403) return ProbeResult::Login;
  if (code == kInvalidStatusCode) return ProbeResult::NotApex;
  if (code > 0 && code < 500 && code != 408 && code != 429) return ProbeResult::NotApex;
  return ProbeResult::Unverified;
}

template <size_t N, class Transport, class Found, class Progress>
bool scanPorts(uint32_t first, uint32_t last, uint32_t skip,
               uint32_t timeoutMs, Transport& io, Found found, Progress progress) {
  return scanPorts<N>(first, last, skip, timeoutMs, io, found, progress, [](uint32_t) {});
}

}  // namespace discovery
