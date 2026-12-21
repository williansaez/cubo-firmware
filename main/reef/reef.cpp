// Reef from HoloCubic Cyber Aquarium (github.com/6xdax/holocubic-cyber-aquarium), GPL-3.0, see LICENSE.
// Changed for this cube: no LVGL (see lvgl.h), no motion sensor or menus, and the tank feeds and restocks itself.
#include "../reef.h"
#include "aquarium_model.h"
#include "aquarium_bottom_draw.h"
#include "aquarium_fish_draw.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iterator>

extern "C" const lv_img_dsc_t aquarium_reef;
extern "C" const lv_img_dsc_t aquarium_foreground_rocks;

static lv_color_t *row(lv_draw_ctx_t *ctx, int y)
{
    return static_cast<lv_color_t *>(ctx->buf) + (y - ctx->clip_area->y1) * aquarium::width;
}

static void blend(lv_draw_ctx_t *ctx, int x, int y, lv_color_t color, int opa)
{
    const lv_area_t &c = *ctx->clip_area;
    if (opa <= 0 || x < c.x1 || x > c.x2 || y < c.y1 || y > c.y2) return;
    lv_color_t *p = row(ctx, y) + x;
    *p = opa >= 255 ? color : lv_color_mix(color, *p, opa);
}

// How much of the pixel is inside a rounded box, 0 to 1.
static float inside(float x, float y, const lv_area_t &a, float radius)
{
    const float cx = std::min(std::max(x, a.x1 + radius), a.x2 + 1 - radius);
    const float cy = std::min(std::max(y, a.y1 + radius), a.y2 + 1 - radius);
    const float d = radius + 0.5f - std::sqrt((x - cx) * (x - cx) + (y - cy) * (y - cy));
    return std::min(1.0f, std::max(0.0f, d));
}

void lv_draw_rect(lv_draw_ctx_t *ctx, const lv_draw_rect_dsc_t *d, const lv_area_t *a)
{
    lv_area_t v;
    if (!_lv_area_intersect(&v, a, ctx->clip_area)) return;
    if (d->radius == 0)
    {
        if (d->bg_opa == LV_OPA_COVER)
        {
            for (int y = v.y1; y <= v.y2; ++y) std::fill(row(ctx, y) + v.x1, row(ctx, y) + v.x2 + 1, d->bg_color);
            return;
        }
        for (int y = v.y1; y <= v.y2; ++y)
            for (int x = v.x1; x <= v.x2; ++x) blend(ctx, x, y, d->bg_color, d->bg_opa);
        return;
    }
    const float radius = std::min<float>(d->radius, std::min(lv_area_get_width(a), lv_area_get_height(a)) * 0.5f);
    const float w = d->border_width;
    const lv_area_t hole = {static_cast<lv_coord_t>(a->x1 + w), static_cast<lv_coord_t>(a->y1 + w),
                            static_cast<lv_coord_t>(a->x2 - w), static_cast<lv_coord_t>(a->y2 - w)};
    const bool hollow = w > 0 && hole.x1 <= hole.x2 && hole.y1 <= hole.y2;
    for (int y = v.y1; y <= v.y2; ++y)
        for (int x = v.x1; x <= v.x2; ++x)
        {
            const float in = inside(x + 0.5f, y + 0.5f, *a, radius);
            if (w > 0) blend(ctx, x, y, d->border_color, (in - (hollow ? inside(x + 0.5f, y + 0.5f, hole, std::max(0.0f, radius - w)) : 0)) * d->border_opa);
            else blend(ctx, x, y, d->bg_color, in * d->bg_opa);
        }
}

void lv_draw_line(lv_draw_ctx_t *ctx, const lv_draw_line_dsc_t *d, const lv_point_t *a, const lv_point_t *b)
{
    const float half = d->width * 0.5f;
    const int pad = d->width / 2 + 1;
    const lv_area_t box = {static_cast<lv_coord_t>(std::min(a->x, b->x) - pad), static_cast<lv_coord_t>(std::min(a->y, b->y) - pad),
                           static_cast<lv_coord_t>(std::max(a->x, b->x) + pad), static_cast<lv_coord_t>(std::max(a->y, b->y) + pad)};
    lv_area_t v;
    if (!_lv_area_intersect(&v, &box, ctx->clip_area)) return;
    const float dx = b->x - a->x, dy = b->y - a->y, length = dx * dx + dy * dy, inverse = length > 0 ? 1 / length : 0;
    for (int y = v.y1; y <= v.y2; ++y)
        for (int x = v.x1; x <= v.x2; ++x)
        {
            const float t = std::min(1.0f, std::max(0.0f, ((x - a->x) * dx + (y - a->y) * dy) * inverse));
            const float ex = x - a->x - t * dx, ey = y - a->y - t * dy;
            blend(ctx, x, y, d->color, std::min(1.0f, half + 0.5f - std::sqrt(ex * ex + ey * ey)) * 255);
        }
}

// Four bits per pixel; index zero is clear.
void lv_draw_img(lv_draw_ctx_t *ctx, const lv_draw_img_dsc_t *, const lv_area_t *a, const lv_img_dsc_t *image)
{
    lv_area_t v;
    if (!_lv_area_intersect(&v, a, ctx->clip_area)) return;
    const int stride = (image->header.w + 1) / 2;
    lv_color_t palette[16];
    for (int i = 0; i < 16; ++i)
    {
        const uint8_t *p = image->data + i * 4;
        palette[i] = lv_color_hex(p[2] << 16 | p[1] << 8 | p[0]);
    }
    for (int y = v.y1; y <= v.y2; ++y)
    {
        const uint8_t *data = image->data + 64 + (y - a->y1) * stride;
        lv_color_t *out = row(ctx, y);
        for (int x = v.x1; x <= v.x2; ++x)
        {
            const int col = x - a->x1;
            const int index = col & 1 ? data[col / 2] & 15 : data[col / 2] >> 4;
            if (index) out[x] = palette[index];
        }
    }
}

namespace
{
constexpr int sprite_width = 15;
constexpr int sprite_height = 9;
constexpr unsigned species_count = static_cast<unsigned>(aquarium::Species::Count);
const char fish_sprites[][sprite_height][sprite_width + 1] = {
    {
        "       fff     ",
        "      fbddff   ",
        "f   fbddddddf  ",
        "ff fbbddddwdff ",
        "fffbdddllldeddf",
        "ff fbbdddddddf ",
        "f   fbdddddf   ",
        "      fffff    ",
        "               ",
    },
    {
        "      ffff     ",
        "    fbbdddf    ",
        "f  fbdllllbdf  ",
        "fffbdddddddwdff",
        "fffbddldddddedf",
        "fffbddlllllddbf",
        "f  fbbbbddddbf ",
        "    fffffbbf   ",
        "      f  f     ",
    },
    {
        "       ff      ",
        "      fdf      ",
        "     fddff     ",
        "f   fbbdddf    ",
        "ff fbdldddddff ",
        "fffbdlbdldwddff",
        "ff fbdlddddedf ",
        "f   fbbdddfff  ",
        "     ff  ff    ",
    },
    {
        "      fffff    ",
        "     fbllddff  ",
        "a   fddldddddf ",
        "aaafbddldddwddf",
        "aaabddddddddedf",
        "aaafbbdddddddf ",
        "a    fbbdddf   ",
        "       ffff    ",
        "               ",
    },
    {
        "      ffffff   ",
        "    fflllddff  ",
        "a  fdllddaaadd ",
        "aafdddddadaawdf",
        "aaabddddddddedf",
        "aafbbddddddddf ",
        "a  fbbddbddf   ",
        "    ffbbbff    ",
        "      fff      ",
    },
    {
        "      ffffff   ",
        "    fbbbbbddf  ",
        "a  fbbdddddddf ",
        "aafbbdddbbdddff",
        "aaabdddbbbddwed",
        "aafbbddddbdddf ",
        "a  fbbddddddf  ",
        "    ffbbdfff   ",
        "      ffff     ",
    },
    {
        "          a    ",
        "         af    ",
        "        afd    ",
        "aa   affdddfff ",
        "aaafabddlllldwf",
        "aaafabddllllled",
        "aa   fbbddddf  ",
        "      fff      ",
        "               ",
    },
    {
        "      ffff     ",
        "    ffllllff   ",
        "f   fdldddddf  ",
        "ffaaddddddwdfff",
        "fffadddddddedd ",
        "ffaabddddddddf ",
        "f   fbbdddbff  ",
        "      ffffa    ",
        "         f     ",
    },
    {
        "       faaff   ",
        "     fddbdff   ",
        "a   fdbldbddf  ",
        "aaafdbldbddwed ",
        "aaabdbddbddedf ",
        "aaafdbddbddddf ",
        "a   fbbdbbbff  ",
        "     faaff     ",
        "               ",
    },
    {
        "     ffffff    ",
        "    fllllldfff ",
        "a   fbddddddddf",
        "aafabddddddwddf",
        "aafabddddddedd ",
        "aafabbbddddddf ",
        "a    fbbbbfff  ",
        "       fff     ",
        "               ",
    },
    {
        "       fffff   ",
        "     fdbllbff  ",
        "a   fdllbdlldf ",
        "aafadlddbdwdff ",
        "afbdlldbddeddf ",
        "aafadldbdlldbf ",
        "a   fdbdllbff  ",
        "      fffbff   ",
        "               ",
    },
    {
        "   ffffff      ",
        "  fdlldddddf   ",
        "aflldldlddldfff",
        "aadlldlddldlwdd",
        "aadbbddldddedda",
        "afbbllldlldldda",
        "  fbbfffffbbf  ",
        "     ffff  fa  ",
        "               ",
    },
    {
        "       fffff   ",
        "     bfllllff  ",
        "a   fdbdldbbdf ",
        "aafdbldlddbwdf ",
        "aaabdldldddedf ",
        "aafdbdldldddff ",
        "a  fbdlddddf   ",
        "    ffbddff    ",
        "      ffff     ",
    },
};
static_assert(sizeof(fish_sprites) / sizeof(fish_sprites[0]) == species_count,
              "Each selectable fish needs a sprite");

struct FishPalette
{
    uint32_t fin;
    uint32_t shadow;
    uint32_t body;
    uint32_t light;
    uint32_t accent;
};

const FishPalette fish_palettes[] = {
    {0x197496, 0x147b8d, 0x1bbed3, 0x88f5e8, 0},
    {0x965025, 0xad6538, 0xf0a44f, 0xffdc93, 0},
    {0x574c9f, 0x7857aa, 0xac7ae1, 0xe5b4fa, 0},
    {0x1930a4, 0x234bbb, 0x367dfe, 0x6cc5ff, 0xffdb38},
    {0xd39b14, 0xd69a18, 0xf8d236, 0xffed80, 0xe97a1e},
    {0x153789, 0x142242, 0x3165ee, 0x89adff, 0xffdf35},
    {0xe07559, 0xf05b48, 0xefbbb0, 0xfff1e5, 0xf83943},
    {0xb82237, 0xb82a42, 0xf24048, 0xff8d79, 0xff654b},
    {0x268a58, 0x16493e, 0x4ad477, 0xb9f992, 0xe96848},
    {0xad329b, 0x871978, 0xee4cbd, 0xff9be9, 0x9b54e4},
    {0x728497, 0x23313f, 0x3c4c5b, 0xecf7f8, 0x98adbc},
    {0x65768d, 0x77869c, 0xa6b9ca, 0xe3f4f3, 0x9faab6},
    {0xa0aaa7, 0x2e3741, 0xe8eedb, 0xf9fff3, 0xf3b847},
};
static_assert(sizeof(fish_palettes) / sizeof(fish_palettes[0]) == species_count,
              "Each selectable fish needs a palette");

aquarium::Tank tank;
aquarium::FishTurn fish_turns[aquarium::fish_capacity];
uint32_t scene_time;
uint32_t bubble_seed;

void drawBlock(lv_draw_ctx_t *ctx, lv_draw_rect_dsc_t &brush, uint32_t color,
               int x, int y, int width, int height)
{
    brush.bg_color = lv_color_hex(color);
    const lv_area_t rect = {static_cast<lv_coord_t>(x), static_cast<lv_coord_t>(y),
                            static_cast<lv_coord_t>(x + width - 1),
                            static_cast<lv_coord_t>(y + height - 1)};
    lv_draw_rect(ctx, &brush, &rect);
}

uint32_t fishColor(char pixel, const FishPalette &palette)
{
    switch (pixel)
    {
    case 'f':
        return palette.fin;
    case 'b':
        return palette.shadow;
    case 'l':
        return palette.light;
    case 'a':
        return palette.accent;
    case 'e':
        return 0x080e17;
    case 'w':
        return 0xf5fffb;
    default:
        return palette.body;
    }
}

void drawFishSprite(lv_draw_ctx_t *ctx, lv_draw_rect_dsc_t &brush, aquarium::Species species,
                    const lv_area_t &bounds, bool faces_right)
{
    if (!_lv_area_is_on(&bounds, ctx->clip_area))
    {
        return;
    }

    const unsigned species_index = static_cast<unsigned>(species);
    const int fish_width = lv_area_get_width(&bounds);
    const int fish_height = lv_area_get_height(&bounds);
    bool eye_drawn = false;
    for (int row = 0; row < sprite_height; ++row)
    {
        const int y = row * fish_height / sprite_height;
        const int height = (row + 1) * fish_height / sprite_height - y;
        if (height == 0)
        {
            continue;
        }
        const char *pixels = fish_sprites[species_index][row];
        for (int col = 0; col < sprite_width;)
        {
            const char pixel = pixels[col];
            int end = col + 1;
            while (end < sprite_width && pixels[end] == pixel)
            {
                ++end;
            }
            if (pixel != ' ')
            {
                const int start_x = col * fish_width / sprite_width;
                const int end_x = end * fish_width / sprite_width;
                const int x = faces_right ? start_x : fish_width - end_x;
                const int width = end_x - start_x;
                if (width > 0)
                {
                    drawBlock(ctx, brush, fishColor(pixel, fish_palettes[species_index]),
                              bounds.x1 + x, bounds.y1 + y, width, height);
                    eye_drawn |= pixel == 'e';
                }
            }
            col = end;
        }
    }

    // A narrow sprite may lose its eye when a source row or column scales to zero.
    if (!eye_drawn && fish_width >= 2)
    {
        for (int row = 0; row < sprite_height; ++row)
        {
            const char *pixels = fish_sprites[species_index][row];
            const char *eye = std::strchr(pixels, 'e');
            if (eye != nullptr)
            {
                const int col = static_cast<int>(eye - pixels);
                const int pupil_x = std::max(1, (2 * col + 1) * fish_width / (2 * sprite_width));
                const int x = bounds.x1 + (faces_right ? pupil_x : fish_width - 1 - pupil_x);
                const int y = bounds.y1 + (2 * row + 1) * fish_height / (2 * sprite_height);
                const auto &palette = fish_palettes[species_index];
                drawBlock(ctx, brush, fishColor('w', palette), x + (faces_right ? -1 : 1), y, 1, 1);
                drawBlock(ctx, brush, fishColor('e', palette), x, y, 1, 1);
                break;
            }
        }
    }
}

void drawTurnedPixelFish(lv_draw_ctx_t *ctx, lv_draw_rect_dsc_t &brush, aquarium::Species species,
                         const lv_area_t &bounds, const lv_area_t &area, const aquarium::FishPose &pose)
{
    const unsigned index = static_cast<unsigned>(species);
    const auto &sprite = fish_sprites[index];
    const auto &palette = fish_palettes[index];
    const auto projection = aquarium::projectFish(bounds, area, pose);
    if (!_lv_area_is_on(&projection.area, ctx->clip_area))
    {
        return;
    }

    const lv_opa_t opacity = brush.bg_opa;
    aquarium::drawProjectedFish(ctx, projection, sprite_width, sprite_height, 0,
        [&](int x, int y, lv_color_t &destination) {
            const char pixel = sprite[y][x];
            if (pixel != ' ')
            {
                const lv_color_t color = lv_color_hex(fishColor(pixel, palette));
                destination = opacity == LV_OPA_COVER ? color : lv_color_mix(color, destination, opacity);
            }
        });

    // Place the eye consistently across LVGL buffer strips at sprite sizes too small to sample it reliably.
    if ((projection.width < sprite_width || projection.height < sprite_height) && pose.width_percent >= 65)
    {
        for (int y = 0; y < sprite_height; ++y)
        {
            const char *eye = std::strchr(sprite[y], 'e');
            if (eye != nullptr)
            {
                const int x = static_cast<int>(eye - sprite[y]);
                const auto pupil = projection.projectTexel(x, y, sprite_width, sprite_height);
                const auto highlight = projection.projectTexel(x - 1, y, sprite_width, sprite_height);
                if (highlight.x != pupil.x || highlight.y != pupil.y)
                {
                    drawBlock(ctx, brush, fishColor('w', palette), highlight.x, highlight.y, 1, 1);
                }
                drawBlock(ctx, brush, fishColor('e', palette), pupil.x, pupil.y, 1, 1);
                break;
            }
        }
    }
}

void updateFishTurns(uint32_t elapsed_ms)
{
    for (unsigned index = 0; index < aquarium::fish_capacity; ++index)
    {
        fish_turns[index].update(tank.fish[index], elapsed_ms);
    }
}

void resetFishTurns()
{
    for (auto &turn : fish_turns)
    {
        turn = {};
    }
    updateFishTurns(0);
}

void drawFish(lv_draw_ctx_t *ctx, lv_draw_rect_dsc_t &brush, const lv_area_t &area, unsigned index)
{
    const aquarium::Fish &fish = tank.fish[index];
    if (fish.life == aquarium::FishLife::Empty)
    {
        return;
    }
    const int width = fish.pixelWidth();
    const int height = fish.pixelHeight();
    const bool dying = fish.life == aquarium::FishLife::Dying;
    constexpr unsigned bob_period_ms = 960;
    const unsigned bob_angle = ((scene_time + index * 137U) % bob_period_ms) * 360U / bob_period_ms;
    const float bob = dying ? 0.0f : lv_trigo_sin(bob_angle) * (1.0f / LV_TRIGO_SIN_MAX);
    const int left = std::max<int>(area.x1, std::min<int>(area.x2 - width + 1,
                                    area.x1 + static_cast<int>(fish.x + 0.5f) - width / 2));
    const int top = std::max<int>(area.y1, std::min<int>(area.y2 - height + 1,
                                   area.y1 + static_cast<int>(fish.y + bob + 0.5f) - height / 2));
    lv_area_t bounds;
    lv_area_set(&bounds, left, top, left + width - 1, top + height - 1);
    brush.bg_opa = dying ? static_cast<lv_opa_t>(LV_OPA_COVER * fish.dying_seconds / aquarium::death_animation_seconds)
                         : static_cast<lv_opa_t>(LV_OPA_COVER);
    const auto pose = fish_turns[index].pose(fish.faces_right);
    if (pose.level())
    {
        drawFishSprite(ctx, brush, fish.species, bounds, pose.faces_right);
    }
    else
    {
        drawTurnedPixelFish(ctx, brush, fish.species, bounds, area, pose);
    }
}

void drawSeaweed(lv_draw_ctx_t *ctx, lv_draw_rect_dsc_t &brush, const lv_area_t &area, bool foreground)
{
    for (unsigned index = 0; index < aquarium::seaweed_count; ++index)
    {
        const aquarium::HabitatPatch &frond = tank.habitat[index];
        if (frond.foreground != foreground)
        {
            continue;
        }
        if (frond.rootOnly())
        {
            drawBlock(ctx, brush, foreground ? 0x38795a : 0x2c5e48,
                      area.x1 + frond.x, area.y1 + frond.base_y + 1, 3, 2);
            continue;
        }
        const int segments = frond.segments();
        const bool fan_leaf = frond.species == aquarium::HabitatSpecies::SeaLettuce;
        const bool beaded_leaf = frond.species == aquarium::HabitatSpecies::Halimeda;
        const int cycle = static_cast<int>((scene_time / 145 + index * 3) % 16);
        const int sway = cycle < 8 ? cycle - 4 : 12 - cycle;
        for (int step = 0; step < segments; ++step)
        {
            const int bend = static_cast<int>(frond.lean * frond.growth * step / segments) +
                             sway * step * step / (segments * segments);
            const int x = area.x1 + frond.x + bend;
            const int y = area.y1 + frond.base_y - step * aquarium::seaweed_segment_height;
            const uint32_t color = step < segments / 2 ? (foreground ? 0x21604a : 0x163a35)
                                                       : (foreground ? 0x3b9e63 : 0x287359);
            const int stem_height = segments == 1 && frond.growth < 0.12f ? 3 : 5;
            drawBlock(ctx, brush, color, x, y, 3, stem_height);
            if (step % 2 != 0 || (beaded_leaf && segments > 1))
            {
                const bool left = (step / 2 + index) % 2 == 0;
                const int leaf_width = fan_leaf ? 6 + index % 3 : 3 + index % 3;
                drawBlock(ctx, brush, foreground ? 0x368d56 : 0x225746,
                          x + (left ? -leaf_width : 3), y - 2, leaf_width, beaded_leaf ? 4 : 3);
            }
        }
    }
}

void drawTorchCoral(lv_draw_ctx_t *ctx, const lv_area_t &area, const aquarium::HabitatPatch &patch)
{
    const int center = area.x1 + patch.x;
    const int base = area.y1 + patch.base_y;
    const float growth = patch.growth * (patch.size_percent * 0.01f);
    const auto scale = [growth](float position) {
        return static_cast<int>(position * growth + (position < 0 ? -0.5f : 0.5f));
    };
    const lv_area_t bounds{area.x1, static_cast<lv_coord_t>(base - scale(60) - 3),
                           area.x2, static_cast<lv_coord_t>(base + 2)};
    if (!_lv_area_is_on(&bounds, ctx->clip_area))
    {
        return;
    }

    lv_draw_rect_dsc_t brush;
    lv_draw_rect_dsc_init(&brush);
    brush.radius = LV_RADIUS_CIRCLE;
    if (patch.rootOnly())
    {
        drawBlock(ctx, brush, 0x64545b, center - 2, base - 1, 5, 3);
        return;
    }

    // Two staggered heads share a short, forked skeleton on the rock.
    drawBlock(ctx, brush, 0x463c45, center - scale(8), base - scale(4),
              std::max(3, scale(18)), std::max(2, scale(5)));
    drawBlock(ctx, brush, 0x756068, center - scale(6), base - scale(12),
              std::max(2, scale(7)), std::max(3, scale(14)));
    drawBlock(ctx, brush, 0x66535e, center + scale(5), base - scale(15),
              std::max(2, scale(6)), std::max(3, scale(14)));
    drawBlock(ctx, brush, 0x998075, center - scale(4), base - scale(7),
              1, std::max(1, scale(5)));
    drawBlock(ctx, brush, 0x6f3d55, center - scale(14), base - scale(14),
              std::max(3, scale(17)), std::max(2, scale(5)));
    drawBlock(ctx, brush, 0x644055, center + scale(3), base - scale(17),
              std::max(3, scale(13)), std::max(2, scale(5)));

    struct Tentacle
    {
        int8_t root_x;
        uint8_t root_height;
        int8_t tip_x;
        uint8_t tip_height;
        int8_t bow;
        int8_t phase;
    };
    constexpr Tentacle tentacles[] = {
        {5, 15, 14, 44, 5, -11}, {6, 15, 24, 38, 7, 16},
        {10, 14, 33, 30, 9, 32}, {13, 13, 33, 23, 8, 46},
        {8, 15, 7, 49, 1, -28}, {11, 15, 23, 48, 5, 6},
        {-12, 11, -29, 24, -6, 32}, {-11, 13, -25, 36, -8, 49},
        {-9, 13, -19, 47, -9, 25}, {-6, 14, -10, 54, -4, -6},
        {-4, 13, 3, 55, 5, 4}, {-2, 12, 14, 39, 10, 20},
        {-8, 12, -14, 32, -1, -17}, {-3, 11, 5, 28, 7, 43},
    };
    constexpr uint32_t colors[][5] = {
        {0x624354, 0x9c5736, 0xc77d36, 0xdb9c49, 0xe4ad5d},
        {0x754151, 0xb96838, 0xe78d38, 0xffb64d, 0xffd783},
    };
    const int current_phase = (scene_time % 3950U) * 360U / 3950U;
    const int flicker_phase = (scene_time % 1620U) * 360U / 1620U;
    const float current = lv_trigo_sin(current_phase) * (10.5f / LV_TRIGO_SIN_MAX);
    lv_draw_line_dsc_t stroke;
    lv_draw_line_dsc_init(&stroke);
    stroke.round_end = 1;

    const unsigned stride = growth < 0.35f ? 2 : 1;
    for (unsigned i = 0; i < sizeof(tentacles) / sizeof(tentacles[0]); i += stride)
    {
        const auto &tentacle = tentacles[i];
        const bool front = i >= 6;
        const auto &ramp = colors[front];
        const float flicker = lv_trigo_sin(flicker_phase + tentacle.phase * 2) * (2.5f / LV_TRIGO_SIN_MAX);
        const float curve = tentacle.bow + current * 0.18f;
        // The water reaches the tips a little later than the middle of each tentacle.
        const float drift = patch.lean + flicker +
                            lv_trigo_sin(current_phase - 36 + tentacle.phase / 3) * (13.0f / LV_TRIGO_SIN_MAX);
        const float lift = lv_trigo_sin(current_phase + 60 + tentacle.phase) * (2.7f / LV_TRIGO_SIN_MAX);
        lv_point_t previous{static_cast<lv_coord_t>(center + scale(tentacle.root_x)),
                            static_cast<lv_coord_t>(base - scale(tentacle.root_height))};
        for (unsigned segment = 0; segment < sizeof(ramp) / sizeof(ramp[0]); ++segment)
        {
            const float progress = (segment + 1) * 0.2f;
            const float progress_squared = progress * progress;
            const float x = tentacle.root_x + (tentacle.tip_x - tentacle.root_x) * progress +
                            4.0f * curve * (progress - progress_squared) + drift * progress_squared;
            const float rise = tentacle.root_height + (tentacle.tip_height - tentacle.root_height) * progress +
                               lift * progress_squared;
            const lv_point_t next{static_cast<lv_coord_t>(center + scale(x)),
                                  static_cast<lv_coord_t>(base - scale(rise))};
            stroke.color = lv_color_hex(ramp[segment]);
            stroke.width = std::max(1, scale(segment < 2 ? 4 : 3));
            lv_draw_line(ctx, &stroke, &previous, &next);
            previous = next;
        }
        if (growth >= 0.20f)
        {
            const int tip_width = std::max(2, scale(front ? 4 : 3));
            drawBlock(ctx, brush, front ? 0xa8edd7 : 0x75bcb9,
                      previous.x - tip_width / 2, previous.y - 1, tip_width, tip_width);
            if (front && tip_width >= 3)
            {
                drawBlock(ctx, brush, 0xe5ffe1, previous.x, previous.y - 1, 1, 1);
            }
        }
    }
}

void drawSoftCoral(lv_draw_ctx_t *ctx, lv_draw_rect_dsc_t &brush, const lv_area_t &area, bool foreground)
{
    struct Stalk
    {
        int root, tip, segments;
    };
    static constexpr Stalk leather[] = {
        {-6, -15, 5}, {-4, -9, 8}, {0, 4, 9}, {3, 16, 6}, {6, 23, 4},
    };
    static constexpr Stalk polyps[] = {
        {-3, -13, 4}, {-2, -6, 6}, {1, 4, 4}, {4, 9, 3},
    };
    struct Colony
    {
        int base_radius, segment_height;
        uint32_t base, stem, polyp, highlight;
        const Stalk *stalks;
        unsigned count;
    };
    constexpr Colony high = {9, 4, 0x573846, 0xb6637e, 0xe68b98, 0xffc4b8,
                             leather, sizeof(leather) / sizeof(leather[0])};
    constexpr Colony low = {7, 3, 0x3e2b53, 0x805b9f, 0xb794cd, 0xe9c7f5,
                            polyps, sizeof(polyps) / sizeof(polyps[0])};
    const Colony &colony = foreground ? low : high;
    const auto &patch = tank.habitat[aquarium::seaweed_count + (foreground ? 1 : 0)];
    constexpr int sway[] = {0, 2, 3, 4, 4, 4, 3, 2, 0, -2, -3, -4, -4, -4, -3, -2};
    constexpr unsigned wave_length = sizeof(sway) / sizeof(sway[0]);
    const int floor = area.y1 + patch.base_y;
    const int center = area.x1 + patch.x;
    if (patch.rootOnly())
    {
        drawBlock(ctx, brush, colony.base, center - 2, floor, 5, 2);
        drawBlock(ctx, brush, colony.stem, center - 1, floor - 1, 2, 2);
        return;
    }
    unsigned phase = foreground ? scene_time / 125 + 5 : scene_time / 95;
    for (unsigned index = 0; index < colony.count; ++index, ++phase)
    {
        const Stalk &stalk = colony.stalks[index];
        const int root = static_cast<int>(stalk.root * patch.growth);
        const int tip = static_cast<int>(stalk.tip * patch.growth);
        const int grown_height = std::max(1, static_cast<int>(stalk.segments * colony.segment_height * patch.growth + 0.5f));
        const int segments = (grown_height + colony.segment_height - 1) / colony.segment_height;
        int x = center + root;
        int y = floor;
        const int bend = static_cast<int>(sway[phase % wave_length] * patch.growth);
        for (int segment = 1; segment <= segments; ++segment)
        {
            const int next = center + root + (tip - root) * segment / segments +
                             bend * segment * segment / (segments * segments);
            const int next_y = floor - grown_height * segment / segments;
            const int left = std::min(next, x);
            const uint32_t color = segment <= segments / 3 ? colony.base : colony.stem;
            drawBlock(ctx, brush, color, left - 1, next_y, std::abs(next - x) + 3, y - next_y + 1);
            x = next;
            y = next_y;
        }

        const int spread = patch.growth < 0.40f ? 1 : (scene_time / 190 + phase % wave_length) % 8 < 4 ? 3 : 2;
        drawBlock(ctx, brush, colony.polyp, x - spread, y - 1, spread * 2 + 1, 2);
        if (patch.growth >= 0.15f)
        {
            drawBlock(ctx, brush, colony.polyp, x - 1, y - 3, 3, 5);
            drawBlock(ctx, brush, colony.highlight, x, y - 2, 2, 2);
        }
    }
    const int radius = std::max(2, static_cast<int>(colony.base_radius * patch.growth + 0.5f));
    drawBlock(ctx, brush, colony.base, center - radius, floor, radius * 2 + 1, 2);
}

void drawReefImage(lv_draw_ctx_t *ctx, const lv_area_t &area, const lv_img_dsc_t &image, int x, int y)
{
    lv_area_t bounds;
    lv_area_set(&bounds, area.x1 + x, area.y1 + y,
                area.x1 + x + image.header.w - 1, area.y1 + y + image.header.h - 1);
    lv_draw_img_dsc_t image_style;
    lv_draw_img_dsc_init(&image_style);
    lv_draw_img(ctx, &image_style, &bounds, &image);
}

uint32_t bubbleVariation(uint32_t value)
{
    value = (value ^ (value >> 16)) * 0x7feb352du;
    value = (value ^ (value >> 15)) * 0x846ca68bu;
    return value ^ (value >> 16);
}

void drawBubbles(lv_draw_ctx_t *ctx, const lv_area_t &area)
{
    constexpr unsigned bubble_count = 6;
    constexpr int surface_y = 3;
    constexpr uint32_t fade_ms = 200;
    lv_draw_rect_dsc_t ring;
    lv_draw_rect_dsc_init(&ring);
    ring.bg_opa = LV_OPA_TRANSP;
    ring.radius = LV_RADIUS_CIRCLE;
    ring.border_width = 1;
    ring.border_color = lv_color_hex(0x58989d);
    lv_draw_rect_dsc_t highlight;
    lv_draw_rect_dsc_init(&highlight);

    for (unsigned index = 0; index < bubble_count; ++index)
    {
        const uint32_t period = 7900 + index * 610;
        const uint32_t time = scene_time + index * 1730;
        // Derive one stable set of values per ascent so partial redraws agree.
        const uint32_t variation = bubbleVariation(bubble_seed ^ (index + 1) * 0x9e3779b9u ^ (time / period));
        const uint32_t slot_time = time % period;
        const uint32_t delay = variation & 1023u;
        const uint32_t rise_ms = 5200 + ((variation >> 10) & 1023u);
        if (slot_time < delay || slot_time >= delay + rise_ms)
        {
            continue;
        }

        const uint32_t age = slot_time - delay;
        const uint32_t remaining = rise_ms - age;
        const int max_diameter = 5 + ((variation >> 20) & 3u);
        const int diameter = 2 + ((max_diameter - 2) * age + rise_ms / 2) / rise_ms;
        const int source_y = 213 + ((variation >> 24) & 15u);
        const int phase = (age / 132 + index * 3) % 20;
        const int sway = phase < 10 ? phase - 5 : 15 - phase;
        const int x = area.x1 + 13 + static_cast<int>((variation >> 16) % (aquarium::width - 26)) + sway;
        const int y = area.y1 + source_y - (source_y - surface_y) * age / rise_ms;
        lv_area_t bounds;
        lv_area_set(&bounds, x - diameter / 2, y, x - diameter / 2 + diameter - 1, y + diameter - 1);
        ring.border_opa = LV_OPA_70 * std::min(remaining, fade_ms) / fade_ms;
        lv_draw_rect(ctx, &ring, &bounds);

        if (diameter >= 4)
        {
            highlight.bg_opa = ring.border_opa;
            drawBlock(ctx, highlight, 0xa4e4de, bounds.x1 + 1, y + 1, 1, 1);
        }
    }
}

void drawBottomDwellers(lv_draw_ctx_t *ctx, const lv_area_t &area, bool on_reef)
{
    lv_draw_rect_dsc_t shadow;
    lv_draw_rect_dsc_init(&shadow);
    shadow.radius = LV_RADIUS_CIRCLE;
    shadow.bg_opa = LV_OPA_40;
    for (const auto &animal : tank.bottom_dwellers)
    {
        if (!animal.visible() || (animal.feet_y < aquarium::bottom_sand_y) != on_reef)
        {
            continue;
        }
        const int width = animal.pixelWidth();
        const int height = animal.pixelHeight();
        const int left = area.x1 + static_cast<int>(animal.x) - width / 2;
        const int feet = area.y1 + static_cast<int>(animal.feet_y);
        lv_area_t bounds;
        lv_area_set(&bounds, left, feet - height + 1, left + width - 1, feet);
        if (on_reef)
        {
            drawBlock(ctx, shadow, 0x11151b, left + width / 4, feet - 1, width / 2, 3);
        }
        aquarium::drawBottomDweller(ctx, bounds, animal.species, animal.faces_right, animal.moving, scene_time);
    }
}

void drawTank(lv_draw_ctx_t *ctx, const lv_area_t &area)
{
    lv_draw_rect_dsc_t brush;
    lv_draw_rect_dsc_init(&brush);
    brush.bg_opa = LV_OPA_COVER;

    drawBlock(ctx, brush, 0x1a2421, area.x1, area.y1 + 212, aquarium::width, 28);
    drawBlock(ctx, brush, 0x30332a, area.x1, area.y1 + 220, aquarium::width, 20);
    drawBlock(ctx, brush, 0x443b30, area.x1, area.y1 + 231, aquarium::width, 9);
    drawSeaweed(ctx, brush, area, false);
    drawBubbles(ctx, area);

    // A few fish swim behind the reef, with the rest in the open water in front.
    for (unsigned index = 0; index < aquarium::fish_capacity; index += 3)
    {
        drawFish(ctx, brush, area, index);
    }
    brush.bg_opa = LV_OPA_COVER;
    drawReefImage(ctx, area, aquarium_reef, 58, 138);
    // Let reef climbers pass behind the fish swimming in front of the rocks.
    drawBottomDwellers(ctx, area, true);
    drawSoftCoral(ctx, brush, area, false);
    drawTorchCoral(ctx, area, tank.habitat[aquarium::torch_coral_index]);

    for (unsigned index = 0; index < aquarium::fish_capacity; ++index)
    {
        if (index % 3 != 0)
        {
            drawFish(ctx, brush, area, index);
        }
    }
    brush.bg_opa = LV_OPA_COVER;
    drawReefImage(ctx, area, aquarium_foreground_rocks, 32, 201);

    drawBottomDwellers(ctx, area, false);
    drawSeaweed(ctx, brush, area, true);
    drawSoftCoral(ctx, brush, area, true);

    for (const aquarium::Food &pellet : tank.food)
    {
        if (pellet.remaining_seconds > 0.0f)
        {
            drawBlock(ctx, brush, 0xffd576,
                      area.x1 + static_cast<int>(pellet.x), area.y1 + static_cast<int>(pellet.y), 3, 3);
        }
    }
}

bool present(aquarium::Species species)
{
    return std::any_of(std::begin(tank.fish), std::end(tank.fish), [&](const aquarium::Fish &f) {
        return f.life == aquarium::FishLife::Alive && f.species == species;
    });
}

// Newcomers are always of a missing species, and nobody breeds: otherwise one species takes over within the hour.
void restock()
{
    constexpr unsigned fewest = 7;
    static uint32_t turn;
    while (tank.population() < fewest)
    {
        const auto species = static_cast<aquarium::Species>(bubbleVariation(bubble_seed + ++turn) % species_count);
        if (!present(species) && !tank.addFish(species)) return;
    }
}
}

void reef_step(uint32_t now_ms, uint32_t seed)
{
    static uint32_t last, fed;
    static bool ready;
    if (!ready)
    {
        ready = true;
        last = now_ms;
        bubble_seed = seed;
        tank.resetWithRandomFish(seed);
        restock();
        tank.feed();
        tank.update(60.0f);  // the first picture already has grown fish
        resetFishTurns();
    }
    const uint32_t elapsed = std::min<uint32_t>(now_ms - last, 100);  // it stands still while something else is shown
    last = now_ms;
    scene_time += elapsed;
    for (auto &fish : tank.fish) fish.breeding_cooldown = 1000.0f;
    tank.update(elapsed / 1000.0f);
    updateFishTurns(elapsed);
    if (scene_time - fed >= 60000)
    {
        fed = scene_time;
        tank.feed();
        restock();
    }
}

#ifdef REEF_TEST
aquarium::Tank &reef_tank() { return tank; }
#endif

void reef_feed(void)
{
    tank.feed();
}

void reef_paint(int y0, int count, uint16_t *out)
{
    const lv_area_t area = {0, 0, aquarium::width - 1, aquarium::height - 1};
    const lv_area_t rows = {0, static_cast<lv_coord_t>(y0), aquarium::width - 1, static_cast<lv_coord_t>(y0 + count - 1)};
    lv_draw_ctx_t ctx = {out, &rows, &rows};
    std::memset(out, 0, aquarium::width * count * sizeof *out);
    drawTank(&ctx, area);
}
