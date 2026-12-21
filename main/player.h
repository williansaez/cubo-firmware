#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

// Music playing on a computer: the cube acts as a network remote of the Music app.
typedef struct {
    bool on, playing;
    float position, duration;  // seconds
    unsigned serial;           // grows when the picture must change
    int cover;                 // for player_cover_lines, or -1
    char title[96], artist[72];
} music_t;

enum { PLAYER_NONE, PLAYER_SEARCHING, PLAYER_LINKED };  // no computer paired, paired but not found, in contact

esp_err_t player_start(void);
void player_get(music_t *out);
int player_link(void);
void player_command(int c);  // 1 play or pause, 2 next, 3 previous
bool player_cover_lines(int cover, int y, int count, uint16_t *out);

void player_pair(bool on);   // shows up in the Music app for five minutes
int player_code(void);       // four digits to type there, or -1
// Called when the Music app sends the typed code, mixed with our key. Fills the answer when it is right.
bool player_paired(const char *proof, uint8_t answer[8]);
void player_forget(void);
