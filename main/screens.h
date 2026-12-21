#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "notices.h"

// Full-screen pictures. Each call draws `count` lines from line y0, in native RGB565.
void screen_info(const char *network, const char *ip, int signal, int y0, int count, uint16_t *out);
// Setup, step 1: the QR code that joins the cube's own network. Step 2: a phone is connected.
void screen_setup_join(const char *password, bool failed, int y0, int count, uint16_t *out);
void screen_setup_open(int y0, int count, uint16_t *out);
void screen_pair(int y0, int count, uint16_t *out);
void screen_code(const char *title, const char *digits, const char *note, int y0, int count, uint16_t *out);
// One notification. `corner` goes at the top right; lift moves the card up as it comes and goes; private hides the texts.
// With over, the card is black with a thin edge, near the top of the picture already in `out`; otherwise it is centered on black.
void screen_notice(const notice_t *n, const char *corner, int lift, bool private, bool over, int y0, int count, uint16_t *out);
// The song: rounds and shades the cover already in `out`, or an empty picture, and writes over it.
void screen_music(const char *title, const char *artist, bool cover, bool playing, float position, float duration, int y0, int count, uint16_t *out);
// The line being sung between its neighbors, over what is in `out`. rise: pixels still to move up.
void screen_words(const char *before, const char *now, const char *after, int rise, int y0, int count, uint16_t *out);
// Darkens what is in `out`: 32 keeps it, 0 is black.
void screen_dim(int light, int count, uint16_t *out);
void screen_message(const char *title, const char *detail, int y0, int count, uint16_t *out);
