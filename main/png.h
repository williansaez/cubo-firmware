#pragma once
#include <stddef.h>
#include <stdint.h>

// Reads a PNG as it arrives (8 bits, RGB or RGBA, not interlaced, up to 240 x 240), one row at a time.
// Needs about 45 KB while open.
typedef struct png png_t;
typedef void (*png_row_t)(void *ctx, int y, int width, int height, const uint8_t *rgb, int step);  // step: bytes per pixel
png_t *png_open(png_row_t row, void *ctx);
int png_feed(png_t *p, const uint8_t *data, size_t n);  // 0 wants more, 1 finished, -1 cannot be read
void png_close(png_t *p);
