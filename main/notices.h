#pragma once
#include <stdbool.h>
#include <stdint.h>

#define NOTICES 8
enum { NOTICE_CALL = 1 };  // category number used by the iPhone

typedef struct {
    uint32_t uid;
    uint8_t category;
    char app[28], title[64], text[240];
} notice_t;

void notices_init(void);
void notices_add(const notice_t *n);       // newest first; the oldest falls off
void notices_remove(uint32_t uid);         // read or cleared on the phone
void notices_clear(void);
int notices_count(void);
bool notices_get(int i, notice_t *out);    // 0 is the newest
bool notices_has(uint32_t uid);
unsigned notices_serial(void);             // grows with every new notice
// Copies text for the screen: drops emoji, turns line breaks into spaces, never cuts a letter in half.
void notices_clean(char *out, int size, const uint8_t *in, int len);
