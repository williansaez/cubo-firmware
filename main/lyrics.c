#include "lyrics.h"
#include <stdlib.h>
#include <string.h>
#include "notices.h"

#define LINES 160
#define TEXT 6144

struct lyrics {
    int count, used;
    int match, state;           // letters of the key already seen; where we are in the value
    unsigned code;
    int digits;
    int len;
    char raw[LYRIC_LINE * 2];
    struct line { int ms; uint16_t at; } *line;
    char *text;
};
enum { SEARCHING, VALUE, ESCAPE, UNICODE, FINISHED };

lyrics_t *lyrics_new(void) {
    lyrics_t *l = calloc(1, sizeof *l);
    if (!l) return NULL;
    l->line = malloc(LINES * sizeof *l->line);
    l->text = malloc(TEXT);
    if (l->line && l->text) return l;
    lyrics_free(l);
    return NULL;
}

void lyrics_free(lyrics_t *l) {
    if (!l) return;
    free(l->line);
    free(l->text);
    free(l);
}

// "[mm:ss.xx]" at p; returns what follows it, or NULL.
static const char *stamp(const char *p, int *ms) {
    char *end;
    if (*p != '[' || p[1] < '0' || p[1] > '9') return NULL;
    long m = strtol(p + 1, &end, 10);
    if (*end != ':' || m > 600) return NULL;
    double s = strtod(end + 1, &end);
    if (*end != ']' || !(s >= 0 && s < 61)) return NULL;
    *ms = m * 60000 + (int)(s * 1000 + 0.5);
    return end + 1;
}

static void add_line(lyrics_t *l) {
    int ms[4], n = 0;
    const char *p = l->raw, *after;
    char clean[LYRIC_LINE];
    l->raw[l->len] = 0;
    l->len = 0;
    while (n < 4 && (after = stamp(p, &ms[n]))) p = after, n++;  // a repeated line may carry several times
    if (!n) return;
    notices_clean(clean, sizeof clean, (const uint8_t *)p, strlen(p));
    int size = strlen(clean) + 1;
    if (l->used + size > TEXT) return;
    memcpy(l->text + l->used, clean, size);
    for (int i = 0; i < n && l->count < LINES; i++) {
        int k = l->count++;
        for (; k > 0 && l->line[k - 1].ms > ms[i]; k--) l->line[k] = l->line[k - 1];  // keeps the order
        l->line[k].ms = ms[i], l->line[k].at = l->used;
    }
    l->used += size;
}

static void put(lyrics_t *l, char c) {
    if (c == '\n') add_line(l);
    else if (l->len < (int)sizeof l->raw - 1) l->raw[l->len++] = c;
}

static void put_code(lyrics_t *l, unsigned c) {
    if (c >= 0xD800 && c < 0xE000) return;  // halves of emoji
    if (c < 0x80) {
        put(l, c);
    } else if (c < 0x800) {
        put(l, 0xC0 | c >> 6), put(l, 0x80 | (c & 63));
    } else {
        put(l, 0xE0 | c >> 12), put(l, 0x80 | (c >> 6 & 63)), put(l, 0x80 | (c & 63));
    }
}

void lyrics_feed(lyrics_t *l, const char *s, size_t n) {
    static const char key[] = "\"syncedLyrics\":\"";
    for (; n; n--) {
        char c = *s++;
        switch (l->state) {
        case SEARCHING:
            if (c == key[l->match]) l->match++;
            else l->match = c == key[0];
            if (!key[l->match]) l->state = VALUE;
            break;
        case VALUE:
            if (c == '"') add_line(l), l->state = FINISHED;
            else if (c == '\\') l->state = ESCAPE;
            else put(l, c);
            break;
        case ESCAPE:
            l->state = VALUE;
            if (c == 'u') l->state = UNICODE, l->code = l->digits = 0;
            else put(l, c == 'n' ? '\n' : c == 'r' || c == 't' || c == 'b' || c == 'f' ? ' ' : c);
            break;
        case UNICODE:
            l->code = l->code << 4 | ((c >= '0' && c <= '9' ? c - '0' : (c | 32) - 'a' + 10) & 15);
            if (++l->digits == 4) put_code(l, l->code), l->state = VALUE;
            break;
        default:
            return;
        }
    }
}

bool lyrics_end(lyrics_t *l) {
    if (l->state != FINISHED || l->count < 2) return false;
    void *p = realloc(l->line, l->count * sizeof *l->line), *q = realloc(l->text, l->used);  // gives back what this song does not need
    if (p) l->line = p;
    if (q) l->text = q;
    return true;
}

int lyrics_at(const lyrics_t *l, int ms) {
    int lo = 0, hi = l->count;
    while (lo < hi) {
        int m = (lo + hi) / 2;
        if (l->line[m].ms <= ms) lo = m + 1;
        else hi = m;
    }
    return lo - 1;
}

int lyrics_time(const lyrics_t *l, int i) { return i >= 0 && i < l->count ? l->line[i].ms : 0; }

const char *lyrics_line(const lyrics_t *l, int i) { return i >= 0 && i < l->count ? l->text + l->line[i].at : ""; }
