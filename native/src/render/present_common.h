#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "render/sprite_batch.h"

struct RectF {
    float x, y, w, h;
};

// Fits a 4:3 rectangle into the window and centres it. The 640x448 target is stretched to it.
RectF letterbox_rect(int win_w, int win_h);

// Two lines of text in a dark box at the top-left of the window. The scale is an integer, so the
// 8x8 glyphs stay sharp at any window size: round(height / 360), at least 1.
// Quads go into `b`, in swapchain pixels; font is the glyph atlas, white a 1x1 white texture.
void add_overlay(SpriteBatch& b, const GpuTexture& font, const GpuTexture& white, int sh,
                 const std::string& line1, const std::string& line2);

// Builds the RGBA8 glyph atlas for the overlay: white glyph pixels, alpha = ink, so the sprite shader tints them.
std::vector<uint8_t> make_font_atlas();
