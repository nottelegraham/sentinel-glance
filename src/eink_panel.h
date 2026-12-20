// Sentinel Glance: E-Ink panel (CrowPanel 4.2", UC8276 revision). Only built for BOARD_EINK.
#pragma once
#include <stdint.h>
void einkInit();
// buf: 8-bit RRRGGGBB pixels, w x h row by row. Anything darker than mid grey becomes black.
void einkPush(const uint8_t* buf, int w, int h, bool full);
