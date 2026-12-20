// Sentinel Glance: which board this firmware is built for.
//   core2   : M5Stack Core2 (default)
//   aitrip  : AITRIP ESP32-S3 2.8" touchscreen module (build flag -DBOARD_AITRIP)
#pragma once
#ifdef BOARD_AITRIP
#include "board_aitrip.h"
#else
#include <M5Unified.h>
#endif
