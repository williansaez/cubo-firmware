#include "text.h"
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include "pixel.h"

#define SIZE 240
#define ELLIPSIS 0x2026

static uint32_t next(const char **s) {
    const uint8_t *p = (const uint8_t *)*s;
    int extra = *p >= 0xF0 ? 3 : *p >= 0xE0 ? 2 : *p >= 0xC0 ? 1 : 0;
    uint32_t c = extra ? *p & (0x3F >> extra) : *p;
    for (p++; extra && (*p & 0xC0) == 0x80; extra--) c = c << 6 | (*p++ & 0x3F);
    *s = (const char *)p;
    return c;
}

static const glyph_t *find(const font_t *f, uint32_t code) {
    for (int lo = 0, hi = f->count - 1; lo <= hi;) {
        int m = (lo + hi) / 2;
        if (f->glyphs[m].code == code) return &f->glyphs[m];
        if (f->glyphs[m].code < code) lo = m + 1;
        else hi = m - 1;
    }
    return NULL;
}

static int advance(const font_t *f, uint32_t c) {
    const glyph_t *g = find(f, c);
    return g ? g->advance : f->space;  // unknown characters leave a gap
}

int text_width(const font_t *f, const char *s) {
    int w = 0;
    while (*s) w += advance(f, next(&s));
    return w;
}

static void put(const font_t *f, const glyph_t *g, int x, int y, uint16_t color, int y0, int count, uint16_t *out) {
    const uint8_t *bits = f->bits + g->at;
    for (int r = 0; r < g->h; r++) {
        int line = y + g->y + r - y0;
        if (line < 0 || line >= count) continue;
        for (int c = 0; c < g->w; c++) {
            int i = r * g->w + c, v = bits[i / 2] >> (i & 1) * 4 & 15, px = x + g->x + c;
            if (v && px >= 0 && px < SIZE) pixel_mix(&out[line * SIZE + px], (v * 32 + 7) / 15, color);
        }
    }
}

// Draws `len` bytes from the left edge x; when `cut`, keeps room for an ellipsis within `width` and adds it.
static void draw(const font_t *f, int x, int y, int width, const char *s, int len, bool cut, uint16_t color, int y0, int count, uint16_t *out) {
    if (y + f->line <= y0 || y >= y0 + count) return;
    int room = cut ? width - advance(f, ELLIPSIS) : 32767;
    for (const char *end = s + len; s < end && *s;) {
        uint32_t c = next(&s);
        const glyph_t *g = find(f, c);
        int a = g ? g->advance : f->space;
        if (a > room) break;
        if (g) put(f, g, x, y, color, y0, count, out);
        x += a;
        room -= a;
    }
    const glyph_t *g = cut ? find(f, ELLIPSIS) : NULL;
    if (g) put(f, g, x, y, color, y0, count, out);
}

void text_center(const font_t *f, int x, int y, int max, const char *s, uint16_t color, int y0, int count, uint16_t *out) {
    int w = text_width(f, s);
    draw(f, x - (w > max ? max : w) / 2, y, max, s, strlen(s), w > max, color, y0, count, out);
}

// Bytes of s that fit in one line, broken at a space when there is one.
static int fit(const font_t *f, int width, const char *s) {
    const char *p = s, *space = NULL;
    for (int w = 0; *p;) {
        const char *at = p;
        uint32_t c = next(&p);
        if (c == ' ') space = at;
        if ((w += advance(f, c)) > width) return space && space > s ? space - s : at > s ? at - s : p - s;
    }
    return p - s;
}

int text_lines(const font_t *f, int width, int lines, const char *s) {
    int n = 0;
    while (*s && n < lines) {
        s += fit(f, width, s);
        while (*s == ' ') s++;
        n++;
    }
    return n;
}

static int width_of(const font_t *f, const char *s, int len) {
    int w = 0;
    for (const char *end = s + len; s < end;) w += advance(f, next(&s));
    return w;
}

static void block(const font_t *f, int x, int y, int width, int lines, const char *s, bool centered, uint16_t color, int y0, int count, uint16_t *out) {
    for (int i = 0; i < lines && *s; i++, y += f->line) {
        int len = fit(f, width, s);
        if (i == lines - 1 && s[len]) {  // more text than lines: fill the last one and cut it
            draw(f, centered ? x - width / 2 : x, y, width, s, strlen(s), true, color, y0, count, out);
            return;
        }
        draw(f, centered ? x - width_of(f, s, len) / 2 : x, y, width, s, len, false, color, y0, count, out);
        s += len;
        while (*s == ' ') s++;
    }
}

void text_block(const font_t *f, int x, int y, int width, int lines, const char *s, uint16_t color, int y0, int count, uint16_t *out) {
    block(f, x, y, width, lines, s, false, color, y0, count, out);
}

void text_block_center(const font_t *f, int x, int y, int width, int lines, const char *s, uint16_t color, int y0, int count, uint16_t *out) {
    block(f, x, y, width, lines, s, true, color, y0, count, out);
}
