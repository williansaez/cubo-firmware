#pragma once
#include <stdbool.h>

// A new image boots once on trial; it becomes permanent only after it gets online.
void guard_begin(void);    // first thing at boot: any reset from here on returns to the previous image
void guard_load(void);     // after nvs is ready
void guard_confirm(void);  // the network works
bool guard_confirmed(void);
