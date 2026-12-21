#include "png.h"
#include <stdlib.h>
#include <string.h>
#include "miniz.h"

#define MAX_SIDE 240

struct png {
    png_row_t row;
    void *ctx;
    int state;                     // 1 finished, -1 broken
    uint8_t head[8], info[13];
    unsigned got, left, crc, type;  // progress inside the current chunk
    int width, height, step, y;
    unsigned filled;                // bytes of the current row, with its filter byte
    unsigned out;                   // position in the dictionary
    uint8_t now[1 + MAX_SIDE * 4], before[1 + MAX_SIDE * 4];
    tinfl_decompressor *inflate;    // apart from the rest: memory rarely has 45 KB in one piece
    uint8_t *dict;
};

png_t *png_open(png_row_t row, void *ctx) {
    png_t *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    p->dict = malloc(TINFL_LZ_DICT_SIZE);
    p->inflate = malloc(sizeof *p->inflate);
    if (!p->dict || !p->inflate) {
        png_close(p);
        return NULL;
    }
    p->row = row, p->ctx = ctx;
    tinfl_init(p->inflate);
    return p;
}

void png_close(png_t *p) {
    if (!p) return;
    free(p->inflate);
    free(p->dict);
    free(p);
}

static unsigned be32(const uint8_t *b) { return (unsigned)b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3]; }

static int start_image(png_t *p) {
    static const uint8_t plain[] = {0, 0, 0};  // compression, filter, interlace
    unsigned w = be32(p->info), h = be32(p->info + 4);
    p->step = p->info[9] == 2 ? 3 : p->info[9] == 6 ? 4 : 0;
    if (!w || !h || w > MAX_SIDE || h > MAX_SIDE || p->info[8] != 8 || !p->step || memcmp(p->info + 10, plain, 3)) return -1;
    p->width = w, p->height = h;
    return 0;
}

static int finish_row(png_t *p) {
    int n = p->width * p->step, s = p->step;
    uint8_t *a = p->now + 1, *b = p->before + 1;
    switch (p->now[0]) {
    case 0: break;
    case 1: for (int i = s; i < n; i++) a[i] += a[i - s]; break;
    case 2: for (int i = 0; i < n; i++) a[i] += b[i]; break;
    case 3: for (int i = 0; i < n; i++) a[i] += ((i < s ? 0 : a[i - s]) + b[i]) / 2; break;
    case 4:
        for (int i = 0; i < n; i++) {
            int l = i < s ? 0 : a[i - s], u = b[i], c = i < s ? 0 : b[i - s], e = l + u - c;
            int dl = abs(e - l), du = abs(e - u), dc = abs(e - c);
            a[i] += dl <= du && dl <= dc ? l : du <= dc ? u : c;
        }
        break;
    default: return -1;
    }
    p->row(p->ctx, p->y++, p->width, p->height, a, s);
    memcpy(p->before, p->now, n + 1);
    p->filled = 0;
    return 0;
}

static int unpack(png_t *p, const uint8_t *data, size_t n) {
    while (p->y < p->height) {
        size_t in = n, room = TINFL_LZ_DICT_SIZE - p->out;
        tinfl_status s = tinfl_decompress(p->inflate, data, &in, p->dict, p->dict + p->out, &room, TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_HAS_MORE_INPUT);
        if (s < 0) return -1;
        data += in, n -= in;
        const uint8_t *q = p->dict + p->out;
        p->out = (p->out + room) & (TINFL_LZ_DICT_SIZE - 1);
        unsigned whole = 1 + p->width * p->step;
        for (size_t k = room; k && p->y < p->height;) {
            unsigned take = whole - p->filled < k ? whole - p->filled : k;
            memcpy(p->now + p->filled, q, take);
            q += take, k -= take, p->filled += take;
            if (p->filled == whole && finish_row(p)) return -1;
        }
        if (p->y >= p->height) return 1;
        if (s == TINFL_STATUS_DONE) return -1;  // ended before the last row
        if (!n && s != TINFL_STATUS_HAS_MORE_OUTPUT) return 0;
    }
    return 1;
}

int png_feed(png_t *p, const uint8_t *d, size_t n) {
    static const uint8_t mark[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 26, '\n'};
    enum { HEAD = 0, IHDR = 0x49484452, IDAT = 0x49444154, IEND = 0x49454E44 };
    static const unsigned SIGNATURE = 1;
    if (!p->type && !p->width && !p->got && !p->crc && !p->left) p->type = SIGNATURE;
    while (n && !p->state) {
        if (p->crc) {
            unsigned k = p->crc < n ? p->crc : n;
            d += k, n -= k, p->crc -= k;
        } else if (p->type == SIGNATURE || !p->type) {
            p->head[p->got++] = *d++, n--;
            if (p->got < 8) continue;
            p->got = 0;
            if (p->type == SIGNATURE) {
                if (memcmp(p->head, mark, 8)) p->state = -1;
                p->type = HEAD, p->crc = 0;
                p->filled = 0;
                p->left = 0;
                p->width = p->width ? p->width : -1;  // the signature is behind us
                continue;
            }
            p->left = be32(p->head), p->type = be32(p->head + 4);
            if (p->type == IEND || (p->type == IDAT && p->width <= 0) || (p->type == IHDR && p->left != 13)) p->state = -1;
            if (!p->left) p->type = HEAD, p->crc = 4;
        } else {
            unsigned k = p->left < n ? p->left : n;
            if (p->type == IHDR) {
                memcpy(p->info + 13 - p->left, d, k);
                if (k == p->left && start_image(p)) p->state = -1;
            } else if (p->type == IDAT) {
                p->state = unpack(p, d, k);
            }
            d += k, n -= k, p->left -= k;
            if (!p->left) p->type = HEAD, p->crc = 4;
        }
    }
    return p->state;
}
