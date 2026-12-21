#pragma once
#include <stdint.h>

// Mixes a color into a pixel; a goes from 0 (keep) to 32 (replace).
static inline void pixel_mix(uint16_t *p, uint32_t a, uint32_t color) {
    uint32_t b = 32 - a, old = *p;
    *p = (((color & 0xF81F) * a + (old & 0xF81F) * b) >> 5 & 0xF81F) | (((color & 0x07E0) * a + (old & 0x07E0) * b) >> 5 & 0x07E0);
}
