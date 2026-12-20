// Sentinel Glance: E-Ink panel (CrowPanel 4.2", UC8276 revision). Only built for BOARD_EINK.
#pragma once
#include <stdint.h>
void einkInit();
// buf: 8-bit RRRGGGBB pixels, w x h row by row. Anything darker than mid grey becomes black.
void einkPush(const uint8_t* buf, int w, int h, bool full);
// Deep sleep: panel powered off, wakes after us microseconds or when a roller pin (bit mask) goes low.
void einkDeepSleep(uint64_t us, uint64_t wakeMask);
void einkWakePinsRelease();   // after a wake: give the roller pins back to normal use
uint32_t einkWakeMask();      // which roller pins woke us (bit n = GPIO n)
