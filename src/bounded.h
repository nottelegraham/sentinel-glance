// Sentinel Glance: size and time limits for reading a controller's answer.
// Ported from Sentinel Alarm 1.9.4 (ConnectionPolicy.h, Memory.h, BoundedJson.h). Portable: the tests build it on a PC.
#pragma once
#include <ArduinoJson.h>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#ifdef ARDUINO
#include <Arduino.h>
#if defined(ESP32) && defined(BOARD_HAS_PSRAM)
#include <esp_heap_caps.h>
#endif
#endif

namespace bounded {

// Stops a read after a set time or number of bytes, however slowly the other side trickles data.
class ReadBudget {
 public:
  ReadBudget(uint32_t start, uint32_t duration, uint32_t maximum) : start_(start), duration_(duration), maximum_(maximum) {}
  bool alive(uint32_t now) const { return uint32_t(now - start_) < duration_; }
  bool consume(uint32_t bytes) {
    if (bytes > maximum_ - consumed_) return false;
    consumed_ += bytes;
    return true;
  }
 private:
  uint32_t start_, duration_, maximum_, consumed_ = 0;
};

// Large, short-lived buffers come from the Core2's PSRAM when there is some.
inline bool hasPsram() {
#if defined(ARDUINO) && defined(ESP32) && defined(BOARD_HAS_PSRAM)
  return psramFound();
#else
  return false;
#endif
}
inline size_t largeFree() {
#ifdef ARDUINO
#if defined(ESP32) && defined(BOARD_HAS_PSRAM)
  if (hasPsram()) return ESP.getFreePsram();
#endif
  return ESP.getFreeHeap();
#else
  return 1024 * 1024;
#endif
}
inline void* largeMalloc(size_t size) {
#if defined(ARDUINO) && defined(ESP32) && defined(BOARD_HAS_PSRAM)
  if (hasPsram()) { if (void* p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)) return p; }
#endif
  return std::malloc(size);
}
inline void* largeRealloc(void* p, size_t size) {
#if defined(ARDUINO) && defined(ESP32) && defined(BOARD_HAS_PSRAM)
  if (hasPsram()) { return heap_caps_realloc(p, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
#endif
  return std::realloc(p, size);
}

// Largest answer accepted from a controller.
inline size_t maxResponse() { return hasPsram() ? 512 * 1024 : 96 * 1024; }
// JSON memory for one routine poll.
inline size_t jsonLimit() {
  if (hasPsram()) return std::min(size_t(1024 * 1024), largeFree() / 4);
#ifdef ARDUINO
  return std::min(size_t(64 * 1024), size_t(ESP.getFreeHeap() / 3));
#else
  return 64 * 1024;
#endif
}

// ArduinoJson normally grows until malloc fails. This refuses past a limit so the Glance keeps room for Wi-Fi and its screen.
class BoundedAllocator : public ArduinoJson::Allocator {
 public:
  explicit BoundedAllocator(size_t limit) : limit_(limit) {}
  void* allocate(size_t size) override {
    if (size > limit_ - used_) return nullptr;
    Header* h = static_cast<Header*>(largeMalloc(sizeof(Header) + size));
    if (!h) return nullptr;
    h->size = size; used_ += size; return h + 1;
  }
  void deallocate(void* p) override {
    if (!p) return;
    Header* h = static_cast<Header*>(p) - 1; used_ -= h->size; std::free(h);
  }
  void* reallocate(void* p, size_t size) override {
    if (!p) return allocate(size);
    Header* old = static_cast<Header*>(p) - 1;
    const size_t previous = old->size;
    if (size > limit_ - (used_ - previous)) return nullptr;
    Header* h = static_cast<Header*>(largeRealloc(old, sizeof(Header) + size));
    if (!h) return nullptr;
    used_ = used_ - previous + size; h->size = size; return h + 1;
  }
  size_t used() const { return used_; }
 private:
  struct alignas(std::max_align_t) Header { size_t size; };
  size_t limit_, used_ = 0;
};

// A JSON document whose memory is capped. Allocate with new; the allocator is built first.
struct BoundedDoc {
  BoundedAllocator alloc;
  JsonDocument doc;
  explicit BoundedDoc(size_t limit = jsonLimit()) : alloc(limit), doc(&alloc) {}
};

}  // namespace bounded
