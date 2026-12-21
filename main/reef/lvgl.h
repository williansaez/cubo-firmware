// The few LVGL calls the reef needs, drawn straight into rows of 240 RGB565 pixels.
#pragma once
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

typedef int16_t lv_coord_t;
typedef uint8_t lv_opa_t;
typedef struct { uint16_t full; } lv_color_t;
typedef struct { lv_coord_t x, y; } lv_point_t;
typedef struct { lv_coord_t x1, y1, x2, y2; } lv_area_t;
typedef struct { void *buf; const lv_area_t *buf_area, *clip_area; } lv_draw_ctx_t;
typedef struct { lv_color_t bg_color, border_color; lv_opa_t bg_opa, border_opa; int radius, border_width; } lv_draw_rect_dsc_t;
typedef struct { lv_color_t color; int width, round_end; } lv_draw_line_dsc_t;
typedef struct { int unused; } lv_draw_img_dsc_t;
typedef struct { struct { uint8_t cf; uint16_t w, h; } header; uint32_t data_size; const uint8_t *data; } lv_img_dsc_t;

enum { LV_OPA_TRANSP = 0, LV_OPA_40 = 102, LV_OPA_70 = 178, LV_OPA_COVER = 255 };
enum { LV_IMG_CF_INDEXED_4BIT = 9, LV_RADIUS_CIRCLE = 0x7FFF, LV_TRIGO_SIN_MAX = 32767 };

static inline int lv_trigo_sin(int degrees) { return (int)(sinf(degrees * 0.01745329f) * LV_TRIGO_SIN_MAX); }
static inline lv_color_t lv_color_hex(uint32_t c) {
    lv_color_t o = {(uint16_t)((c >> 8 & 0xF800) | (c >> 5 & 0x07E0) | (c >> 3 & 0x1F))};
    return o;
}
static inline lv_color_t lv_color_mix(lv_color_t a, lv_color_t b, lv_opa_t opa) {
    uint32_t k = (opa + 4) >> 3, i = 32 - k;
    lv_color_t o = {(uint16_t)((((a.full & 0xF81F) * k + (b.full & 0xF81F) * i) >> 5 & 0xF81F) | (((a.full & 0x07E0) * k + (b.full & 0x07E0) * i) >> 5 & 0x07E0))};
    return o;
}
static inline int lv_area_get_width(const lv_area_t *a) { return a->x2 - a->x1 + 1; }
static inline int lv_area_get_height(const lv_area_t *a) { return a->y2 - a->y1 + 1; }
static inline void lv_area_set(lv_area_t *a, int x1, int y1, int x2, int y2) { a->x1 = x1, a->y1 = y1, a->x2 = x2, a->y2 = y2; }
static inline bool _lv_area_intersect(lv_area_t *out, const lv_area_t *a, const lv_area_t *b) {
    lv_area_set(out, a->x1 > b->x1 ? a->x1 : b->x1, a->y1 > b->y1 ? a->y1 : b->y1, a->x2 < b->x2 ? a->x2 : b->x2, a->y2 < b->y2 ? a->y2 : b->y2);
    return out->x1 <= out->x2 && out->y1 <= out->y2;
}
static inline bool _lv_area_is_on(const lv_area_t *a, const lv_area_t *b) {
    lv_area_t t;
    return _lv_area_intersect(&t, a, b);
}

#ifdef __cplusplus
static inline void lv_draw_rect_dsc_init(lv_draw_rect_dsc_t *d) { *d = {}, d->bg_opa = d->border_opa = LV_OPA_COVER; }
static inline void lv_draw_line_dsc_init(lv_draw_line_dsc_t *d) { *d = {}, d->width = 1; }
static inline void lv_draw_img_dsc_init(lv_draw_img_dsc_t *d) { *d = {}; }
void lv_draw_rect(lv_draw_ctx_t *ctx, const lv_draw_rect_dsc_t *d, const lv_area_t *a);
void lv_draw_line(lv_draw_ctx_t *ctx, const lv_draw_line_dsc_t *d, const lv_point_t *a, const lv_point_t *b);
void lv_draw_img(lv_draw_ctx_t *ctx, const lv_draw_img_dsc_t *d, const lv_area_t *a, const lv_img_dsc_t *image);
#endif
