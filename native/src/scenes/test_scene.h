#pragma once
#include <cstdint>
#include <vector>

#include "scenes/scene.h"

// Proof-of-life scene: a generated 256x256 checkerboard (red and blue, 32-pixel tiles) that moves
// left to right at 3 px per tick and fades with alpha = 0.5 + 0.5 * sin(pi * ticks / 120).
// After tick t (t >= 1), the sprite's left edge is at x = fmod(3t, 896) - 256 and y = 96.
class TestScene : public Scene {
public:
    static constexpr int kSize = 256;
    static constexpr int kTile = 32;

    static float alpha_for_tick(uint32_t t);
    static float x_for_tick(uint32_t t);

    bool load(Renderer& r, std::string& err) override;
    void unload(Renderer& r) override;
    void tick() override { ++ticks_; }
    void draw(SpriteBatch& batch) override;

private:
    GpuTexture checker_;
    uint32_t ticks_ = 0;
};
