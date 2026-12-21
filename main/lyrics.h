#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LYRIC_LINE 160
// Timed lyrics of one song.
typedef struct lyrics lyrics_t;

lyrics_t *lyrics_new(void);
void lyrics_free(lyrics_t *l);
void lyrics_feed(lyrics_t *l, const char *json, size_t n);  // the service's answer, in pieces of any size
bool lyrics_end(lyrics_t *l);                               // true when there are timed lines
int lyrics_at(const lyrics_t *l, int ms);                   // line being sung, -1 before the first
int lyrics_time(const lyrics_t *l, int line);               // when it starts, in ms
const char *lyrics_line(const lyrics_t *l, int line);       // "" outside the song
