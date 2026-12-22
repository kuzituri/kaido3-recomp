#include "render/present_common.h"

#include <algorithm>
#include <cmath>

#include "render/debug_font8x8.h"

RectF letterbox_rect(int win_w, int win_h) {
    RectF r{};
    const float ww = static_cast<float>(win_w), wh = static_cast<float>(win_h);
    if (ww * 3.0f > wh * 4.0f) {  // window is wider than 4:3: pillarbox
        r.h = wh;
        r.w = wh * 4.0f / 3.0f;
    } else {                      // window is taller than 4:3: letterbox
        r.w = ww;
        r.h = ww * 3.0f / 4.0f;
    }
    r.x = (ww - r.w) * 0.5f;
    r.y = (wh - r.h) * 0.5f;
    return r;
}

void add_overlay(SpriteBatch& b, const GpuTexture& font, const GpuTexture& white, int sh,
                 const std::string& line1, const std::string& line2) {
    const int s = std::max(1, static_cast<int>(std::lround(sh / 360.0)));
    const float cell = 8.0f * static_cast<float>(s);  // one glyph
    const float pad = 4.0f * static_cast<float>(s);
    const float pitch = cell + 2.0f * static_cast<float>(s);
    const float margin = 4.0f * static_cast<float>(s);
    const float x0 = margin, y0 = margin;
    const size_t cols = std::max(line1.size(), line2.size());
    const float w = static_cast<float>(cols) * cell + 2.0f * pad;
    const float h = pitch + cell + 2.0f * pad;
    b.draw(white, x0, y0, w, h, Color{0.0f, 0.0f, 0.0f, 0.6f}, false);

    const std::string* lines[2] = {&line1, &line2};
    constexpr float kAtlasW = static_cast<float>(debug_font::kAtlasW);
    constexpr float kAtlasH = static_cast<float>(debug_font::kAtlasH);
    for (int ln = 0; ln < 2; ++ln) {
        const float y = y0 + pad + static_cast<float>(ln) * pitch;
        const std::string& t = *lines[ln];
        for (size_t i = 0; i < t.size(); ++i) {
            int ch = static_cast<unsigned char>(t[i]);
            if (ch < debug_font::kFirstChar || ch > debug_font::kLastChar) ch = '?';
            const int g = ch - debug_font::kFirstChar;
            const int col = g % debug_font::kAtlasCols;
            const int row = g / debug_font::kAtlasCols;
            const float u0 = static_cast<float>(col * 8) / kAtlasW;
            const float v0 = static_cast<float>(row * 8) / kAtlasH;
            const float u1 = static_cast<float>(col * 8 + 8) / kAtlasW;
            const float v1 = static_cast<float>(row * 8 + 8) / kAtlasH;
            b.draw(font, x0 + pad + static_cast<float>(i) * cell, y, cell, cell, Color{}, false, u0, v0, u1, v1);
        }
    }
}

std::vector<uint8_t> make_font_atlas() {
    std::vector<uint8_t> atlas(static_cast<size_t>(debug_font::kAtlasW) * debug_font::kAtlasH * 4, 0);
    for (int g = 0; g < debug_font::kGlyphCount; ++g) {
        const int x0 = (g % debug_font::kAtlasCols) * 8, y0 = (g / debug_font::kAtlasCols) * 8;
        for (int r = 0; r < 8; ++r) {
            for (int c = 0; c < 8; ++c) {
                if (!((debug_font::kGlyphs[g][r] >> c) & 1)) continue;
                uint8_t* p = &atlas[(static_cast<size_t>(y0 + r) * debug_font::kAtlasW + (x0 + c)) * 4];
                p[0] = p[1] = p[2] = p[3] = 255;
            }
        }
    }
    return atlas;
}
