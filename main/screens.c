#include "screens.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "assets.h"
#include "pixel.h"

#define SIZE 240
#define WHITE 0xFFFF
#define SOFT 0xAD75
#define DIM 0x4A69
#define ACCENT 0x5F2F  // green
#define WARN 0xFD6B
#define AT y0, count, out

static void start(int count, uint16_t *out) { memset(out, 0, SIZE * count * sizeof *out); }

static void box(int x, int y, int w, int h, uint16_t color, int y0, int count, uint16_t *out) {
    for (int r = y > y0 ? y : y0; r < y + h && r < y0 + count; r++)
        for (int c = x < 0 ? 0 : x; c < x + w && c < SIZE; c++) out[(r - y0) * SIZE + c] = color;
}

void screen_info(const char *network, const char *ip, int signal, int y0, int count, uint16_t *out) {
    int bars = signal > -60 ? 4 : signal > -68 ? 3 : signal > -76 ? 2 : 1;
    start(count, out);
    if (!ip[0]) {
        text_center(&font_text, 120, 76, 220, "Sem Wi-Fi", WARN, AT);
        text_center(&font_small, 120, 116, 220, "Segure o topo para", SOFT, AT);
        text_center(&font_small, 120, 138, 220, "configurar", SOFT, AT);
        return;
    }
    for (int i = 0; i < 4; i++) box(94 + i * 14, 58 - i * 9, 9, 10 + i * 9, i < bars ? ACCENT : DIM, AT);
    text_center(&font_text, 120, 82, 224, network, WHITE, AT);
    text_center(&font_small, 120, 124, 224, "Abra no navegador", SOFT, AT);
    text_center(&font_text, 120, 146, 236, ip, ACCENT, AT);
    text_center(&font_small, 120, 192, 236, "Segure: trocar o Wi-Fi", DIM, AT);
}

void screen_setup_join(const char *password, bool failed, int y0, int count, uint16_t *out) {
    enum { DOT = 4, SIDE = (QR_SIZE + 6) * DOT, LEFT = (SIZE - SIDE) / 2, TOP = 34 };
    char s[40];
    start(count, out);
    text_center(&font_text, 120, 2, 236, failed ? "Não conectou" : "Vamos ao Wi-Fi", failed ? WARN : WHITE, AT);
    box(LEFT, TOP, SIDE, SIDE, WHITE, AT);
    for (int r = 0; r < QR_SIZE; r++)
        for (int c = 0; c < QR_SIZE; c++)
            if (qr_rows[r] >> c & 1) box(LEFT + (c + 3) * DOT, TOP + (r + 3) * DOT, DOT, DOT, 0, AT);
    text_center(&font_small, 120, TOP + SIDE + 4, 236, "Use a câmera ou a rede Cubo", SOFT, AT);
    snprintf(s, sizeof s, "senha %s", password);
    text_center(&font_small, 120, TOP + SIDE + 25, 236, s, WHITE, AT);
}

void screen_setup_open(int y0, int count, uint16_t *out) {
    start(count, out);
    text_center(&font_text, 120, 40, 236, "Celular conectado", ACCENT, AT);
    text_center(&font_small, 120, 88, 236, "Escolha o seu Wi-Fi na", SOFT, AT);
    text_center(&font_small, 120, 110, 236, "página que abriu", SOFT, AT);
    text_center(&font_small, 120, 150, 236, "Não abriu? Vá para", SOFT, AT);
    text_center(&font_text, 120, 172, 236, "192.168.4.1", WHITE, AT);
}

void screen_pair(int y0, int count, uint16_t *out) {
    start(count, out);
    text_center(&font_text, 120, 24, 236, "Ligar o iPhone", ACCENT, AT);
    text_center(&font_small, 120, 74, 236, "No iPhone, abra", SOFT, AT);
    text_center(&font_text, 120, 96, 236, "Ajustes, Bluetooth", WHITE, AT);
    text_center(&font_small, 120, 142, 236, "e toque em", SOFT, AT);
    text_center(&font_text, 120, 164, 236, "Cubo", WHITE, AT);
}

void screen_code(const char *title, const char *digits, const char *note, int y0, int count, uint16_t *out) {
    start(count, out);
    text_center(&font_text, 120, 36, 236, title, ACCENT, AT);
    text_center(&font_code, 120, 84, 240, digits, WHITE, AT);
    text_center(&font_small, 120, 168, 236, note, SOFT, AT);
}

void screen_message(const char *title, const char *detail, int y0, int count, uint16_t *out) {
    start(count, out);
    text_center(&font_text, 120, 82, 236, title, WHITE, AT);
    text_center(&font_small, 120, 122, 236, detail, SOFT, AT);
}

void screen_dim(int light, int count, uint16_t *out) {
    for (int i = 0; i < SIZE * count; i++) out[i] = ((out[i] & 0xF81F) * light >> 5 & 0xF81F) | ((out[i] & 0x07E0) * light >> 5 & 0x07E0);
}

static void round_box(int x, int y, int w, int h, int r, uint16_t color, int y0, int count, uint16_t *out) {
    for (int row = y > y0 ? y : y0; row < y + h && row < y0 + count; row++) {
        int from_edge = row - y < y + h - 1 - row ? row - y : y + h - 1 - row;
        float d = r - from_edge - 0.5f, in = from_edge < r ? r - sqrtf(r * r - d * d) : 0;
        uint16_t *o = out + (row - y0) * SIZE;
        int first = (int)in;
        uint32_t edge = (first + 1 - in) * 32;
        pixel_mix(&o[x + first], edge, color);
        pixel_mix(&o[x + w - 1 - first], edge, color);
        for (int c = first + 1; c < w - 1 - first; c++) o[x + c] = color;
    }
}

void screen_music(const char *title, const char *artist, bool cover, bool playing, float position, float duration, int y0, int count, uint16_t *out) {
    enum { CORNER = 20, FADE = 118 };
    for (int i = 0; cover && i < count; i++) {
        int y = y0 + i, edge = y < SIZE - 1 - y ? y : SIZE - 1 - y;
        uint16_t *o = out + i * SIZE;
        if (y > FADE) {  // fades to black, which is clear in the prism
            float k = 1 - (float)(y - FADE) / 70;
            uint32_t a = 32 * (k > 0.12f ? k : 0.12f);
            for (int x = 0; x < SIZE; x++) o[x] = ((o[x] & 0xF81F) * a >> 5 & 0xF81F) | ((o[x] & 0x07E0) * a >> 5 & 0x07E0);
        }
        if (edge < CORNER) {
            float d = CORNER - edge - 0.5f;
            int in = CORNER - sqrtf(CORNER * CORNER - d * d);
            memset(o, 0, in * 2);
            memset(o + SIZE - in, 0, in * 2);
        }
    }
    int top = cover ? 168 : 88, w = duration > 0 ? (int)(208 * fminf(1, position / duration)) : 0;
    if (!cover) start(count, out);
    text_center(&font_text, 120, top, 220, title, WHITE, AT);
    text_center(&font_small, 120, top + 31, 220, artist, 0xD6BA, AT);
    box(16, 229, 208, 4, DIM, AT);
    box(16, 229, w, 4, WHITE, AT);
    if (playing) return;
    int cy = cover ? 64 : 12;
    round_box(88, cy, 64, 64, 32, 0x18C3, AT);
    box(107, cy + 18, 9, 28, WHITE, AT);
    box(124, cy + 18, 9, 28, WHITE, AT);
}

void screen_words(const char *before, const char *now, const char *after, int rise, int y0, int count, uint16_t *out) {
    enum { WIDE = 224, MIDDLE = 108, GAP = 12 };
    if (!now[0]) now = "…";  // only instruments
    int rows = text_lines(&font_text, WIDE, 4, now), h = rows * font_text.line, top = MIDDLE - h / 2 + rise;
    int above = text_lines(&font_small, WIDE, 2, before);
    text_block_center(&font_small, 120, top - GAP - above * font_small.line, WIDE, 2, before, DIM, AT);
    text_block_center(&font_text, 120, top, WIDE, 4, now, WHITE, AT);
    text_block_center(&font_small, 120, top + h + GAP, WIDE, 2, after, 0x8C71, AT);
}

static uint16_t app_color(const char *name) {
    static const uint16_t colors[] = {0x2E8B, 0x0C3F, 0xFC80, 0xF9AA, 0x8A9F, 0x0D55, 0xD2BF};
    static const struct { const char *name; uint8_t color; } known[] = {{"WhatsApp", 0}, {"Mensagens", 0}, {"Telefone", 0}, {"Messages", 0}, {"FaceTime", 0}, {"Mail", 1}, {"Calendário", 3}, {"Instagram", 6}, {"Telegram", 1}, {"Lembretes", 2}};
    uint32_t h = 5381;
    for (unsigned i = 0; i < sizeof known / sizeof *known; i++) if (!strcmp(known[i].name, name)) return colors[known[i].color];
    while (*name) h = h * 33 + (uint8_t)*name++;
    return colors[h % (sizeof colors / sizeof *colors)];
}

void screen_notice(const notice_t *n, const char *corner, int lift, bool private, bool over, int y0, int count, uint16_t *out) {
    enum { X = 6, W = 228, PAD = 14, ICON = 34, INNER = W - 2 * PAD };
    const char *title = n->title[0] && !private ? n->title : n->category == NOTICE_CALL ? "Ligação" : "Nova notificação", *text = private ? "" : n->text;
    char letter[5] = "";
    int rows = text_lines(&font_text, INNER, 2, title), most = (over ? 4 : 6) - rows, lines = text_lines(&font_small, INNER, most, text);
    int h = PAD + ICON + 8 + rows * font_text.line + (lines ? 4 + lines * font_small.line : 0) + PAD, y = (over ? 8 : (SIZE - h) / 2) - lift;
    if (!over) start(count, out);
    if (over) {  // black is clear in the prism, so the text floats alone; a thin edge shows where the card is
        round_box(X, y, W, h, 24, 0x528A, AT);
        round_box(X + 1, y + 1, W - 2, h - 2, 23, 0, AT);
    } else {
        round_box(X, y, W, h, 24, 0x31A7, AT);
    }
    round_box(X + PAD, y + PAD, ICON, ICON, 9, app_color(n->app), AT);
    int bytes = (uint8_t)n->app[0] >= 0xE0 ? 3 : (uint8_t)n->app[0] >= 0xC0 ? 2 : 1;
    memcpy(letter, n->app, bytes);
    text_center(&font_text, X + PAD + ICON / 2, y + PAD + (ICON - font_text.line) / 2, ICON, letter, WHITE, AT);
    int cw = text_width(&font_small, corner), top = y + PAD + (ICON - font_small.line) / 2;
    text_block(&font_small, X + PAD + ICON + 9, top, INNER - ICON - 15 - cw, 1, n->app, WHITE, AT);
    text_block(&font_small, X + W - PAD - cw, top, cw + 1, 1, corner, SOFT, AT);
    text_block(&font_text, X + PAD, y + PAD + ICON + 8, INNER, 2, title, WHITE, AT);
    text_block(&font_small, X + PAD, y + PAD + ICON + 12 + rows * font_text.line, INNER, most, text, 0xDEFB, AT);
}
