#pragma once
#include <cstdint>
#include <vector>

#include <SDL3/SDL_gpu.h>

// A texture uploaded to the GPU. Pixels are RGBA8, rows top to bottom.
struct GpuTexture {
    SDL_GPUTexture* tex = nullptr;
    int w = 0;
    int h = 0;
};

struct Color {
    float r = 1.0f, g = 1.0f, b = 1.0f, a = 1.0f;
};

// GS MODULATE factors of a sprite (128 = unchanged), for the even and the odd output row. The pixel
// shader computes out = min(255, (c * M) >> 7) per channel, with M chosen by the row parity.
struct Modulate {
    float even = 128.0f;
    float odd = 128.0f;
};

// Vertex layout shared with the shaders: pixel position, texture coordinate, colour, modulate.
struct SpriteVertex {
    float x, y;
    float u, v;
    float r, g, b, a;
    float fe, fo;
};

// Consecutive vertices drawn with one texture and one sampler.
struct SpriteDraw {
    SDL_GPUTexture* tex;
    bool linear;
    uint32_t first;
    uint32_t count;
};

// CPU-side list of textured quads in the pixel space of one target.
// Coordinates are pixels with the origin at the top-left corner of the target.
class SpriteBatch {
public:
    void clear() {
        verts_.clear();
        draws_.clear();
    }

    // Draws the (u0,v0)-(u1,v1) part of t into the rectangle x,y,w,h. Colour is multiplied
    // into the texel, so tint.a fades the sprite. Blending is src-alpha / one-minus-src-alpha.
    // `mod` is the GS modulate applied per row parity in the pixel shader (default: unchanged).
    void draw(const GpuTexture& t, float x, float y, float w, float h, Color tint, bool linear,
              float u0 = 0.0f, float v0 = 0.0f, float u1 = 1.0f, float v1 = 1.0f,
              Modulate mod = Modulate{}) {
        const float x1 = x + w, y1 = y + h;
        const float fe = mod.even, fo = mod.odd;
        const SpriteVertex q[6] = {
            {x, y, u0, v0, tint.r, tint.g, tint.b, tint.a, fe, fo},
            {x1, y, u1, v0, tint.r, tint.g, tint.b, tint.a, fe, fo},
            {x, y1, u0, v1, tint.r, tint.g, tint.b, tint.a, fe, fo},
            {x1, y, u1, v0, tint.r, tint.g, tint.b, tint.a, fe, fo},
            {x1, y1, u1, v1, tint.r, tint.g, tint.b, tint.a, fe, fo},
            {x, y1, u0, v1, tint.r, tint.g, tint.b, tint.a, fe, fo},
        };
        const uint32_t first = static_cast<uint32_t>(verts_.size());
        verts_.insert(verts_.end(), q, q + 6);
        if (!draws_.empty() && draws_.back().tex == t.tex && draws_.back().linear == linear) {
            draws_.back().count += 6;  // same texture and sampler: extend the last draw
        } else {
            draws_.push_back(SpriteDraw{t.tex, linear, first, 6});
        }
    }

    const std::vector<SpriteVertex>& vertices() const { return verts_; }
    const std::vector<SpriteDraw>& draws() const { return draws_; }

private:
    std::vector<SpriteVertex> verts_;
    std::vector<SpriteDraw> draws_;
};
