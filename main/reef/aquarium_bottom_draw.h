#ifndef AQUARIUM_BOTTOM_DRAW_H
#define AQUARIUM_BOTTOM_DRAW_H

#include "aquarium_model.h"
#include "lvgl.h"

namespace aquarium
{
void drawBottomDweller(lv_draw_ctx_t *ctx, const lv_area_t &bounds, BottomSpecies species,
                      bool faces_right, bool moving, uint32_t scene_ms);
}

#endif
