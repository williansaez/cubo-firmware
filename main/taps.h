#pragma once
#include <stdbool.h>

#define TAPS_LONG -1
// Feed with the sensor's level every 10 ms. Returns the number of quick touches once they end,
// TAPS_LONG as soon as a touch lasts 0.6 s, or 0 when nothing happened.
int taps_feed(bool touched);
