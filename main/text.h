#pragma once
#include <stdint.h>

typedef struct { uint16_t code; uint16_t at; uint8_t w, h; int8_t x, y; uint8_t advance; } glyph_t;
typedef struct { const glyph_t *glyphs; uint16_t count; uint8_t space, line; const uint8_t *bits; } font_t;
extern const font_t font_small, font_text, font_code;

int text_width(const font_t *f, const char *utf8);
// Draws centered on x, with the top of the line at y, onto `count` lines from line y0 of a 240 x 240 picture.
// Text wider than `max` is cut with an ellipsis.
// Text from the left edge x, broken between words to fit `width`, at most `lines` lines. text_lines tells how many it takes.
void text_block(const font_t *f, int x, int y, int width, int lines, const char *utf8, uint16_t color, int y0, int count, uint16_t *out);
// The same, each line centered on x.
void text_block_center(const font_t *f, int x, int y, int width, int lines, const char *utf8, uint16_t color, int y0, int count, uint16_t *out);
int text_lines(const font_t *f, int width, int lines, const char *utf8);
void text_center(const font_t *f, int x, int y, int max, const char *utf8, uint16_t color, int y0, int count, uint16_t *out);
