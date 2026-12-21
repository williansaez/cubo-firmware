#include "aquarium_bottom_draw.h"

namespace aquarium
{
namespace
{
struct SpriteRow
{
    const char *rest;
    const char *alternate;

    constexpr SpriteRow(const char *rest, const char *alternate = nullptr)
        : rest(rest), alternate(alternate)
    {
    }
};

struct Sprite
{
    const SpriteRow *rows;
    const uint32_t *palette;
    int width;
    int height;
};

// Art faces right. Dots are transparent and digits index the palette from 1.
// Dark edge, emerald shades, lime highlight, cream glint, dark eye.
constexpr uint32_t crab_palette[] = {
    0x102c22, 0x20533a, 0x338759, 0x51bb6a,
    0xa4ef8c, 0xeffac6, 0x071a1a,
};
constexpr SpriteRow crab_rows[] = {
    {"..11111................"},
    {".1544441........11111.."},
    {"14543321.......1455541."},
    {".11..341.......14544431"},
    {"1344332111111111432.11.", "13443321111111114344211"},
    {".1334211445414131344331", ".1334211445414131344441"},
    {"..122145446774673144321"},
    {"....145444443333221221."},
    {"..1214443343333332111.."},
    {"..14313333333222211431.", ".14311333333322221431.."},
    {".1431.11222222111..1431", "1431..11222222111.1431."},
    {"1421.1241.....1431..143", "11.....1421.1421...1121"},
    {"11...11........111...11", "........111.11.......11"},
};
constexpr Sprite crab_sprite = {
    crab_rows, crab_palette, 23, sizeof(crab_rows) / sizeof(crab_rows[0])
};

// Wine edge, scarlet shades, warm legs, white stripe and antennae, dark eye.
constexpr uint32_t shrimp_palette[] = {
    0x421a29, 0x9f2334, 0xe94145, 0xff795a,
    0xffd3af, 0xfffbea, 0x161f23,
};
constexpr SpriteRow shrimp_rows[] = {
    {".........................6", ".......................66."},
    {".........................6", ".......................6.."},
    {"............6666.......66.", "............6666......66.."},
    {".........6666..666....66..", "............5...5666..66.."},
    {".................666.666..", "..................55666..."},
    {"............11111111666...", "............111111116....."},
    {".111.....1113366634311...."},
    {"14331..1134666643346771..."},
    {"134321134663334343357711.."},
    {"1663143333233353333332215."},
    {"1341332233333334222211.5..", "1341332233333334222211.56."},
    {".1211122222..2.21115.5....", ".1211122222.2.21111.5.45.."},
    {".........65...5.45..5.....", ".........56..54..5..6....."},
    {"........6.....6..6........", "..........6....6...6......"},
};
constexpr Sprite shrimp_sprite = {
    shrimp_rows, shrimp_palette, 26, sizeof(shrimp_rows) / sizeof(shrimp_rows[0])
};

// Brown edge and bands, sand and cream shell, shaded foot, pale feelers, dark eye.
constexpr uint32_t snail_palette[] = {
    0x382735, 0x945637, 0xc6945f, 0xf0c682,
    0xffe5ab, 0x9b9b89, 0xebe0bc, 0x172124,
};
constexpr SpriteRow snail_rows[] = {
    {".....11........"},
    {"....151........"},
    {"....1541......."},
    {"...124321...77.", "...124321....77"},
    {"...1544321.77.7", "...1544321..77."},
    {"..155432341.7.7", "..15543234177.7"},
    {".1432243221.777", ".14322432217677"},
    {".15443343318771"},
    {"134322322217871"},
    {".17666666777761"},
    {"..111666666111."},
};
constexpr Sprite snail_sprite = {
    snail_rows, snail_palette, 15, sizeof(snail_rows) / sizeof(snail_rows[0])
};

// Project cell edges with center sampling so reduced sprites stay crisp.
int scaleEdge(int edge, int source_size, int target_size)
{
    return (edge * target_size + (source_size - 1) / 2) / source_size;
}

void drawSprite(lv_draw_ctx_t *ctx, const lv_area_t &bounds, const Sprite &sprite,
                bool faces_right, bool alternate)
{
    const int width = lv_area_get_width(&bounds);
    const int height = lv_area_get_height(&bounds);
    lv_draw_rect_dsc_t brush;
    lv_draw_rect_dsc_init(&brush);
    brush.bg_opa = LV_OPA_COVER;

    for (int y = 0; y < sprite.height; ++y)
    {
        const int top = scaleEdge(y, sprite.height, height);
        const int bottom = scaleEdge(y + 1, sprite.height, height);
        if (top == bottom)
        {
            continue;
        }

        const SpriteRow &row = sprite.rows[y];
        const char *pixels = alternate && row.alternate ? row.alternate : row.rest;
        for (int start = 0; start < sprite.width;)
        {
            const char pixel = pixels[start];
            int end = start + 1;
            while (end < sprite.width && pixels[end] == pixel)
            {
                ++end;
            }

            if (pixel != '.')
            {
                const int left = scaleEdge(start, sprite.width, width);
                const int right = scaleEdge(end, sprite.width, width);
                if (left < right)
                {
                    const lv_area_t run = {
                        static_cast<lv_coord_t>(bounds.x1 + (faces_right ? left : width - right)),
                        static_cast<lv_coord_t>(bounds.y1 + top),
                        static_cast<lv_coord_t>(bounds.x1 + (faces_right ? right : width - left) - 1),
                        static_cast<lv_coord_t>(bounds.y1 + bottom - 1),
                    };
                    brush.bg_color = lv_color_hex(sprite.palette[pixel - '1']);
                    lv_draw_rect(ctx, &brush, &run);
                }
            }
            start = end;
        }
    }
}
}

void drawBottomDweller(lv_draw_ctx_t *ctx, const lv_area_t &bounds, BottomSpecies species,
                      bool faces_right, bool moving, uint32_t scene_ms)
{
    switch (species)
    {
    case BottomSpecies::EmeraldCrab:
        drawSprite(ctx, bounds, crab_sprite, faces_right, moving && (scene_ms / 160u) % 2u != 0);
        break;
    case BottomSpecies::CleanerShrimp:
        drawSprite(ctx, bounds, shrimp_sprite, faces_right, (scene_ms / (moving ? 140u : 420u)) % 2u != 0);
        break;
    case BottomSpecies::TrochusSnail:
        drawSprite(ctx, bounds, snail_sprite, faces_right, (scene_ms / (moving ? 300u : 620u)) % 2u != 0);
        break;
    case BottomSpecies::Count:
        break;
    }
}
}
