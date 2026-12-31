// Just enough Arduino for touch_e35_test.cpp on a PC.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
using std::max; using std::min;
extern uint32_t fakeMs;
inline uint32_t millis() { return fakeMs; }
#define constrain(v, lo, hi) ((v) < (lo) ? (lo) : ((v) > (hi) ? (hi) : (v)))
