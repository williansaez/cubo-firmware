#ifndef AQUARIUM_FISH_DRAW_H
#define AQUARIUM_FISH_DRAW_H

#include "aquarium_model.h"
#include "lvgl.h"

#include <algorithm>
#include <cmath>

namespace aquarium
{
constexpr int roundedInt(float value)
{
    return static_cast<int>(value + (value < 0.0f ? -0.5f : 0.5f));
}

struct FishPose
{
    float pitch; // Positive pitch points the nose down, independent of which side faces the viewer.
    int width_percent;
    bool faces_right;

    bool level() const { return pitch == 0.0f && width_percent == 100; }
};

class FishTurn
{
public:
    void update(const Fish &fish, uint32_t elapsed_ms)
    {
        if (fish.life == FishLife::Empty)
        {
            life_ = FishLife::Empty;
            return;
        }

        const bool new_fish = life_ == FishLife::Empty ||
                              (fish.life == FishLife::Alive &&
                               (life_ == FishLife::Dying || fish.age_seconds < age_));
        int target_side = fish.faces_right ? 1 : -1;
        float target_pitch = 0.0f;
        if (fish.life == FishLife::Alive)
        {
            constexpr float pitch_limit = 45.0f;
            constexpr float degrees_per_radian = 57.2957795f;
            const float horizontal = std::abs(fish.vx);
            const float speed = horizontal + std::abs(fish.vy);
            if (speed > 0.0f)
            {
                const float angle = std::atan2(fish.vy, horizontal) * degrees_per_radian;
                // Let the body settle toward level as it slows at the end of a glide.
                target_pitch = std::max(-pitch_limit, std::min(pitch_limit, angle)) * std::min(1.0f, speed / 8.0f);
            }
            target_side = fish.steering_right ? 1 : -1;
        }
        else if (!new_fish)
        {
            target_side = side_ < 0.0f ? -1 : 1;
        }

        if (new_fish)
        {
            pitch_ = target_pitch;
            side_ = target_side;
        }
        else
        {
            constexpr float turn_ms = 600.0f;
            pitch_ = approach(pitch_, target_pitch, elapsed_ms * 0.16f);
            side_ = approach(side_, target_side, elapsed_ms * (2.0f / turn_ms));
        }
        life_ = fish.life;
        age_ = fish.age_seconds;
    }

    FishPose pose(bool initial_facing) const
    {
        if (life_ == FishLife::Empty)
        {
            return {0, 100, initial_facing};
        }

        // A reversal briefly shows a narrow profile before revealing the other side.
        const float side = std::abs(side_);
        const float easing = side * side * (3.0f - 2.0f * side);
        return {pitch_, static_cast<int>(32.5f + 68.0f * easing), side_ >= 0.0f};
    }

private:
    static float approach(float value, float target, float step)
    {
        return value < target ? std::min(target, value + step) : std::max(target, value - step);
    }

    FishLife life_ = FishLife::Empty;
    float age_ = 0.0f;
    float pitch_ = 0.0f;
    float side_ = 1.0f;
};

constexpr int fish_pixel_unit = 4096;

inline int fishSine(float angle)
{
    // Interpolate LVGL's whole-degree lookup table so shallow turns keep their fractional pitch.
    const int whole = static_cast<int>(angle);
    const float fraction = angle - whole;
    const int base = lv_trigo_sin(whole);
    const int next = lv_trigo_sin(whole + (fraction < 0.0f ? -1 : 1));
    return roundedInt((base + (next - base) * std::abs(fraction)) * (float(fish_pixel_unit) / LV_TRIGO_SIN_MAX));
}

struct FishProjection
{
    lv_area_t area;
    int width;
    int height;
    int cosine;
    int sine;
    bool faces_right;

    lv_point_t projectTexel(int x, int y, int source_width, int source_height) const
    {
        const float direction = faces_right ? 1.0f : -1.0f;
        const float sx = direction * width * ((x + 0.5f) / source_width - 0.5f);
        const float sy = height * ((y + 0.5f) / source_height - 0.5f);
        const float dx = (cosine * sx - sine * sy) / fish_pixel_unit;
        const float dy = (sine * sx + cosine * sy) / fish_pixel_unit;
        return {static_cast<lv_coord_t>(roundedInt((area.x1 + area.x2) * 0.5f + dx)),
                static_cast<lv_coord_t>(roundedInt((area.y1 + area.y2) * 0.5f + dy))};
    }
};

inline FishProjection projectFish(const lv_area_t &bounds, const lv_area_t &viewport, const FishPose &pose)
{
    const float angle = pose.faces_right ? pose.pitch : -pose.pitch;
    const int sine = fishSine(angle);
    const int cosine = fishSine(angle + 90.0f);
    const int full_width = lv_area_get_width(&bounds);
    const int height = lv_area_get_height(&bounds);
    const int width = std::max(1, (full_width * pose.width_percent + 50) / 100);
    const int rotated_width = (cosine * width + std::abs(sine) * height + fish_pixel_unit - 1) / fish_pixel_unit;
    const int rotated_height = (std::abs(sine) * width + cosine * height + fish_pixel_unit - 1) / fish_pixel_unit;
    // Shift the center only as much as necessary to keep the rotated silhouette in the tank.
    const int left = std::max<int>(viewport.x1, std::min<int>(viewport.x2 + 1 - rotated_width,
                            bounds.x1 + (full_width - rotated_width) / 2));
    const int top = std::max<int>(viewport.y1, std::min<int>(viewport.y2 + 1 - rotated_height,
                           bounds.y1 + (height - rotated_height) / 2));
    return {{static_cast<lv_coord_t>(left), static_cast<lv_coord_t>(top),
             static_cast<lv_coord_t>(left + rotated_width - 1), static_cast<lv_coord_t>(top + rotated_height - 1)},
             width, height, cosine, sine, pose.faces_right};
}

template <typename PaintPixel>
void drawProjectedFish(lv_draw_ctx_t *ctx, const FishProjection &projection, int source_width, int source_height,
                       int tail_shift, PaintPixel paint)
{
    lv_area_t visible;
    if (ctx == nullptr || ctx->buf == nullptr || ctx->clip_area == nullptr || ctx->buf_area == nullptr ||
        !_lv_area_intersect(&visible, &projection.area, ctx->clip_area) ||
        !_lv_area_intersect(&visible, &visible, ctx->buf_area))
    {
        return;
    }

    // Inverse mapping in fixed point. Both texture coordinates advance by addition across each line.
    const int facing_width = projection.faces_right ? source_width : -source_width;
    const int u_dx = projection.cosine * facing_width / projection.width;
    const int u_dy = projection.sine * facing_width / projection.width;
    const int v_dx = -projection.sine * source_height / projection.height;
    const int v_dy = projection.cosine * source_height / projection.height;
    const int x = 2 * visible.x1 - projection.area.x1 - projection.area.x2;
    const int y = 2 * visible.y1 - projection.area.y1 - projection.area.y2;
    int row_u = source_width * fish_pixel_unit + u_dx * x + u_dy * y;
    int row_v = source_height * fish_pixel_unit + v_dx * x + v_dy * y;

    constexpr unsigned sample_unit = 2 * fish_pixel_unit;
    const unsigned u_limit = source_width * sample_unit;
    const unsigned v_limit = source_height * sample_unit;
    const unsigned tail_limit = projection.width >= 8 && projection.height >= 5 && tail_shift != 0 ? u_limit / 4 : 0;
    const int tail_offset = tail_shift * static_cast<int>(v_limit) / projection.height;
    const auto &buffer = *ctx->buf_area;
    const int stride = lv_area_get_width(&buffer);
    auto *pixels = static_cast<lv_color_t *>(ctx->buf);
    for (int screen_y = visible.y1; screen_y <= visible.y2; ++screen_y)
    {
        int u = row_u;
        int v = row_v;
        auto *destination = pixels + (screen_y - buffer.y1) * stride + (visible.x1 - buffer.x1);
        for (int screen_x = visible.x1; screen_x <= visible.x2; ++screen_x, ++destination)
        {
            const unsigned column = static_cast<unsigned>(u);
            const unsigned line = static_cast<unsigned>(v - (column < tail_limit ? tail_offset : 0));
            if (column < u_limit && line < v_limit)
            {
                paint(column / sample_unit, line / sample_unit, *destination);
            }
            u += 2 * u_dx;
            v += 2 * v_dx;
        }
        row_u += 2 * u_dy;
        row_v += 2 * v_dy;
    }
}
}

#endif
