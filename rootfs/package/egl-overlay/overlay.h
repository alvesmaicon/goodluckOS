// What hud.c hands egl.c to draw, in pixels from the top left corner: rectangles first, then text
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define GLYPH_W 8
#define GLYPH_H 14

void ov_rect(unsigned x1, unsigned y1, unsigned x2, unsigned y2, const float *color);
void ov_glyph(unsigned x1, unsigned y1, unsigned x2, unsigned y2, unsigned char c, const float *color);

bool hud_update(int64_t now_ms);       // false: nothing to draw this frame
void hud_layout(unsigned width);       // the frame's rectangles and text, through ov_rect and ov_glyph
