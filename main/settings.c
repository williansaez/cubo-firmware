#include "settings.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "nvs.h"
#include "secret.h"

settings_t settings = {.bright = 70, .night_bright = 15, .night_on = 1, .night_from = 23, .night_to = 7, .zone = 0, .texts = 1, .stay = 8, .new_apps = 1, .words = 1};

static const char *const zone_names[] = {"Lisboa", "Londres", "Madri / Paris", "São Paulo", "UTC"};
static const char *const zone_rules[] = {"WET0WEST,M3.5.0/1,M10.5.0", "GMT0BST,M3.5.0/1,M10.5.0", "CET-1CEST,M3.5.0,M10.5.0/3", "<-03>3", "UTC0"};
#define ZONES (sizeof zone_names / sizeof *zone_names)

static bool valid(const settings_t *s) {
    return s->bright >= 1 && s->bright <= 100 && s->night_bright >= 1 && s->night_bright <= 100 && s->night_on <= 1 && s->night_from < 24 && s->night_to < 24 && s->zone < ZONES && s->texts <= 1 && (!s->stay || s->stay >= 3) && s->new_apps <= 1 && s->words <= 1;
}

static void use_zone(void) {
    setenv("TZ", zone_rules[settings.zone], 1);
    tzset();
}

static esp_err_t write(const char *const names[], const void *const values[], int n, size_t blob) {
    nvs_handle_t h;
    esp_err_t e = nvs_open("cubo", NVS_READWRITE, &h);
    if (e != ESP_OK) return e;
    for (int i = 0; i < n && e == ESP_OK; i++) e = blob ? nvs_set_blob(h, names[i], values[i], blob) : nvs_set_str(h, names[i], values[i]);
    if (e == ESP_OK) e = nvs_commit(h);
    nvs_close(h);
    return e;
}

static bool read(const char *name, char *out, size_t size) {
    nvs_handle_t h;
    *out = 0;
    if (nvs_open("cubo", NVS_READONLY, &h) != ESP_OK) return false;
    bool ok = nvs_get_str(h, name, out, &size) == ESP_OK;
    nvs_close(h);
    return ok;
}

void settings_load(void) {
    nvs_handle_t h;
    settings_t s = settings;  // fields added later keep their defaults
    size_t n = sizeof s;
    if (nvs_open("cubo", NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_blob(h, "set", &s, &n) == ESP_OK && n <= sizeof s && valid(&s)) settings = s;
        nvs_close(h);
    }
    use_zone();
#ifdef WIFI_SSID  // only the first core image carries a network; later ones find it stored
    char ssid[33];
    if (!read("ssid", ssid, sizeof ssid)) networks_add(WIFI_SSID, WIFI_PASS, 0);
#endif
}

esp_err_t settings_save(const settings_t *s) {
    if (!valid(s)) return ESP_ERR_INVALID_ARG;
    settings = *s;
    use_zone();
    return write((const char *const[]){"set"}, (const void *const[]){s}, 1, sizeof *s);
}

int settings_zones(const char *const **names) {
    *names = zone_names;
    return ZONES;
}

bool settings_is_night(int hour) {
    int from = settings.night_from, to = settings.night_to;
    if (!settings.night_on || from == to) return false;
    return from < to ? hour >= from && hour < to : hour >= from || hour < to;
}

int networks_get(network_t out[2]) {
    if (!read("ssid", out[0].ssid, sizeof out[0].ssid) || !out[0].ssid[0]) return 0;
    read("pass", out[0].pass, sizeof out[0].pass);
    if (!read("ssid2", out[1].ssid, sizeof out[1].ssid) || !out[1].ssid[0]) return 1;
    read("pass2", out[1].pass, sizeof out[1].pass);
    return 2;
}

esp_err_t networks_add(const char *ssid, const char *pass, int keep) {
    network_t old[2];
    size_t p = strlen(pass);
    if (!*ssid || strlen(ssid) > 32 || (p && (p < 8 || p > 63))) return ESP_ERR_INVALID_ARG;
    int n = networks_get(old);
    if (keep >= n) keep = 0;
    // Entering the working network again leaves no useful spare: the other one stays.
    if (n > 1 && !strcmp(old[keep].ssid, ssid) && !strcmp(old[keep].pass, pass)) keep ^= 1;
    if (!n) return write((const char *const[]){"ssid", "pass"}, (const void *const[]){ssid, pass}, 2, 0);
    return write((const char *const[]){"ssid2", "pass2", "ssid", "pass"}, (const void *const[]){old[keep].ssid, old[keep].pass, ssid, pass}, 4, 0);
}

void key_get(char out[64]) {
    if (!read("key", out, 64) || !*out) strcpy(out, AP_PASS);
}

esp_err_t key_set(const char *key) {
    size_t n = strlen(key);
    if (n < 8 || n > 40) return ESP_ERR_INVALID_ARG;
    for (const char *c = key; *c; c++) if (*c < 33 || *c > 126) return ESP_ERR_INVALID_ARG;
    return write((const char *const[]){"key"}, (const void *const[]){key}, 1, 0);
}
