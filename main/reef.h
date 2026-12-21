#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
// The pixel art aquarium shown at rest. It lives alone: it feeds the fish and brings new ones.
void reef_step(uint32_t now_ms, uint32_t seed);  // once per frame, before painting it
void reef_feed(void);  // drops a few pellets
void reef_paint(int y0, int count, uint16_t *out);
#ifdef __cplusplus
}
#endif
