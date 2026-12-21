#pragma once
#include <stdbool.h>
#include "lyrics.h"

// The lyrics of the song being played, fetched from lrclib.net.
typedef struct {
    int line;       // -1 before the first
    int since_ms;   // how long this line has been on
    char before[LYRIC_LINE], now[LYRIC_LINE], after[LYRIC_LINE];
} words_t;

void words_init(void);
void words_clear(void);
bool words_fetch(const char *title, const char *artist, int seconds);  // blocks for a few seconds
bool words_ready(void);
bool words_get(int ms, words_t *out);
