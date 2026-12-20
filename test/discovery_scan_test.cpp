#include <cstdio>
#include <set>
#include <vector>
#include "../src/discovery_scan.h"

static int fails = 0;
#define CHECK(cond, name) do { if (cond) printf("  ok   %s\n", name); else { printf("  FAIL %s\n", name); fails++; } } while (0)

// Fake network: hosts in `open` accept at once, hosts in `slow` never answer, the rest refuse.
struct Fake {
  std::set<uint32_t> open, slow;
  uint32_t t = 0; int cancelAfter = -1; int ticks = 0; int exhaust = 0;
  std::vector<uint32_t> fdHost = std::vector<uint32_t>(4096);
  int next = 0, openFds = 0, maxOpen = 0;
  uint32_t now() const { return t; }
  bool connected() const { return cancelAfter < 0 || ticks < cancelAfter; }
  void yield() { t += 10; ticks++; }
  void close(int) { openFds--; }
  int connect(uint32_t h) {
    if (exhaust > 0) { exhaust--; return -2; }
    if (!open.count(h) && !slow.count(h)) return -1;
    int fd = next++; fdHost[fd] = h; openFds++; if (openFds > maxOpen) maxOpen = openFds; return fd;
  }
  discovery::PortState state(int fd) { return open.count(fdHost[fd]) ? discovery::PortState::Open : discovery::PortState::Pending; }
};

int main() {
  { Fake f; f.open = {5, 20, 99}; f.slow = {7};
    std::vector<uint32_t> found; int progress = 0;
    bool done = discovery::scanPorts<6>(1, 254, 50, 1000, f, [&](uint32_t h) { found.push_back(h); }, [&](uint32_t n) { progress = n; });
    CHECK(done && found.size() == 3, "finds every open address");
    CHECK(progress == 253, "counts every address but the skipped one");
    CHECK(f.maxOpen <= 6 && f.openFds == 0, "never more than six sockets, all closed at the end"); }
  { Fake f; f.open = {50, 60};
    std::vector<uint32_t> found;
    discovery::scanPorts<6>(1, 254, 50, 1000, f, [&](uint32_t h) { found.push_back(h); }, [&](uint32_t) {});
    CHECK(found.size() == 1 && found[0] == 60, "skips our own address"); }
  { Fake f; f.open = {200}; f.cancelAfter = 3;
    std::vector<uint32_t> found;
    bool done = discovery::scanPorts<6>(1, 254, 0, 1000, f, [&](uint32_t h) { found.push_back(h); }, [&](uint32_t) {});
    CHECK(!done && f.openFds == 0, "a network change stops the search and closes its sockets"); }
  { Fake f; f.open = {3}; f.exhaust = 5; int failures = 0; std::vector<uint32_t> found;
    bool done = discovery::scanPorts<2>(1, 10, 0, 1000, f, [&](uint32_t h) { found.push_back(h); }, [&](uint32_t) {}, [&](uint32_t) { failures++; });
    CHECK(done && found.size() == 1 && failures == 0, "short socket shortage is retried, not counted as closed"); }
  using discovery::ProbeResult; using discovery::classifyProbe;
  CHECK(classifyProbe(true, 200) == ProbeResult::Apex, "valid status is an Apex");
  CHECK(classifyProbe(false, 401) == ProbeResult::Login && classifyProbe(false, 403) == ProbeResult::Login, "a login prompt is reported, not assumed");
  CHECK(classifyProbe(false, 404) == ProbeResult::NotApex && classifyProbe(false, -104) == ProbeResult::NotApex, "a definite other answer is not an Apex");
  CHECK(classifyProbe(false, -1) == ProbeResult::Unverified && classifyProbe(false, 503) == ProbeResult::Unverified && classifyProbe(false, 429) == ProbeResult::Unverified, "no usable answer stays unverified");
  puts(fails ? "FAILED" : "ALL PASS");
  return fails ? 1 : 0;
}
