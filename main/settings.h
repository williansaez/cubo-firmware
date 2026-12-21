#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

typedef struct { uint8_t bright, night_bright, night_on, night_from, night_to, zone, texts, stay, new_apps, words; } settings_t;  // brightness 1-100, hours 0-23, texts 0 hides messages,
// stay: seconds a notification stays on the glass, 0 until touched
typedef struct { char ssid[33], pass[64]; } network_t;

extern settings_t settings;
void settings_load(void);
esp_err_t settings_save(const settings_t *s);  // rejects values out of range
int settings_zones(const char *const **names);
bool settings_is_night(int hour);

// Two networks are kept: a new one goes first; `keep` is the slot of the one that works, which stays as a spare.
int networks_get(network_t out[2]);
esp_err_t networks_add(const char *ssid, const char *pass, int keep);

void key_get(char out[64]);  // password of the web panel
esp_err_t key_set(const char *key);
