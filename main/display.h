#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

// Starts the panel and the task that decides what to show.
void display_start(void);
esp_err_t display_error(void);
// Stops drawing for some seconds while the flash is being written; 0 resumes now.
void display_hold(int seconds);
void display_touch(int taps);  // quick touches in a row, or TAPS_LONG
int display_fps(void);
