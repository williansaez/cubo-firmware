#include "words.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static SemaphoreHandle_t lock;
static lyrics_t *current;

void words_init(void) { lock = xSemaphoreCreateMutex(); }

static void replace(lyrics_t *l) {
    xSemaphoreTake(lock, portMAX_DELAY);
    lyrics_free(current);
    current = l;
    xSemaphoreGive(lock);
}

void words_clear(void) { replace(NULL); }

bool words_ready(void) { return current != NULL; }

bool words_get(int ms, words_t *out) {
    xSemaphoreTake(lock, portMAX_DELAY);
    bool ok = current != NULL;
    if (ok) {
        int i = out->line = lyrics_at(current, ms);
        out->since_ms = i < 0 ? ms : ms - lyrics_time(current, i);
        strlcpy(out->before, lyrics_line(current, i - 1), LYRIC_LINE);
        strlcpy(out->now, lyrics_line(current, i), LYRIC_LINE);
        strlcpy(out->after, lyrics_line(current, i + 1), LYRIC_LINE);
    }
    xSemaphoreGive(lock);
    return ok;
}

static char *escape(char *out, const char *end, const char *in) {
    for (; *in && out + 4 < end; in++) {
        char c = *in;
        if ((c >= '0' && c <= '9') || ((c | 32) >= 'a' && (c | 32) <= 'z')) *out++ = c;
        else out += sprintf(out, "%%%02X", (unsigned char)c);
    }
    *out = 0;
    return out;
}

static bool ask(const char *title, const char *artist, int seconds) {
    bool found = false;
    char *url = malloc(640), *b = NULL;
    lyrics_t *l = NULL;
    if (url) {
        char *p = url + sprintf(url, "https://lrclib.net/api/get?track_name="), *end = url + 600;
        p = escape(p, end, title);
        p += sprintf(p, "&artist_name=");
        p = escape(p, end, artist);
        if (seconds) sprintf(p, "&duration=%d", seconds);
        esp_http_client_config_t c = {.url = url, .crt_bundle_attach = esp_crt_bundle_attach, .timeout_ms = 7000, .user_agent = "cubo/1.0", .buffer_size = 1024, .buffer_size_tx = 900};
        esp_http_client_handle_t h = esp_http_client_init(&c);
        if (h && esp_http_client_open(h, 0) == ESP_OK && esp_http_client_fetch_headers(h) >= 0 && esp_http_client_get_status_code(h) == 200 && (b = malloc(1024)) && (l = lyrics_new())) {  // only now: the handshake needs all the room
            for (int n, total = 0; total < 120000 && (n = esp_http_client_read(h, b, 1024)) > 0; total += n) lyrics_feed(l, b, n);
            found = lyrics_end(l);
        }
        if (h) esp_http_client_cleanup(h);
    }
    free(url);
    free(b);
    if (found) replace(l);
    else lyrics_free(l);
    return found;
}

static void cut(char *s, const char *const marks[]) {
    for (int i = 0; marks[i]; i++) {
        char *p = strstr(s, marks[i]);
        if (p && p > s) *p = 0;
    }
}

bool words_fetch(const char *title, const char *artist, int seconds) {
    char t[96], a[72];
    if (heap_caps_get_free_size(MALLOC_CAP_8BIT) < 55000 || !title[0] || !artist[0]) return false;
    if (ask(title, artist, seconds)) return true;
    // Once more without "(feat. ...)", "- Remastered" and the guests.
    strlcpy(t, title, sizeof t), strlcpy(a, artist, sizeof a);
    cut(t, (const char *const[]){" (", " [", " - ", NULL});
    cut(a, (const char *const[]){" & ", ", ", " feat", NULL});
    return (strcmp(t, title) || strcmp(a, artist)) && ask(t, a, 0);
}
