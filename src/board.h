// Sentinel Glance: which board this firmware is built for.
//   core2   : M5Stack Core2 (default)
//   eink    : Elecrow CrowPanel ESP32-S3 4.2" E-Ink (build flag -DBOARD_EINK)
//   aitrip  : AITRIP ESP32-S3 2.8" touchscreen module (build flag -DBOARD_AITRIP)
//   e32r35t : LCDWIKI E32R35T 3.5" touchscreen, classic ESP32 (build flag -DBOARD_E32R35T)
#pragma once
#ifdef BOARD_AITRIP
#include "board_aitrip.h"
#elif defined(BOARD_EINK)
#include "board_eink.h"
#elif defined(BOARD_E32R35T)
#include "board_e32r35t.h"
#else
#include <M5Unified.h>
#endif
