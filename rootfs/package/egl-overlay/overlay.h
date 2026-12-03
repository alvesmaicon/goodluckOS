// What hud.c and graphs.c hand egl.c to draw, in pixels from the top left corner: rectangles, then text, then lines
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define GLYPH_W 8
#define GLYPH_H 14

void ov_rect(unsigned x1, unsigned y1, unsigned x2, unsigned y2, const float *color);
void ov_glyph(unsigned x1, unsigned y1, unsigned x2, unsigned y2, unsigned char c, const float *color);
void ov_line(float x1, float y1, float x2, float y2, const float *color);   // over the rest, one pixel wide

bool hud_update(int64_t now_ms);       // false: nothing to draw this frame
void hud_layout(unsigned width);       // the frame's rectangles and text, through ov_rect and ov_glyph
unsigned hud_bar_bottom(void);         // where the status bar ends, 0 without it
bool graphs_update(int64_t now_ms);    // FN + D-pad up's graphs (graphs.c), the same way
void graphs_layout(unsigned width, unsigned height);
