#include "scenes/test_scene.h"

#include <cmath>

float TestScene::alpha_for_tick(uint32_t t) {
    constexpr float kPi = 3.14159265358979f;
    return 0.5f + 0.5f * std::sin(kPi * static_cast<float>(t) / 120.0f);
}

float TestScene::x_for_tick(uint32_t t) {
    return std::fmod(3.0f * static_cast<float>(t), 896.0f) - 256.0f;
}

bool TestScene::load(Renderer& r, std::string& err) {
    std::vector<uint8_t> px(static_cast<size_t>(kSize) * kSize * 4);
    for (int y = 0; y < kSize; ++y) {
        for (int x = 0; x < kSize; ++x) {
            const bool red = ((x / kTile) + (y / kTile)) % 2 == 0;
            uint8_t* p = &px[(static_cast<size_t>(y) * kSize + x) * 4];
            p[0] = red ? 255 : 0;
            p[1] = 0;
            p[2] = red ? 0 : 255;
            p[3] = 255;
        }
    }
    return r.create_texture(kSize, kSize, px.data(), checker_, err);
}

void TestScene::unload(Renderer& r) { r.release_texture(checker_); }

void TestScene::draw(SpriteBatch& batch) {
    const float a = alpha_for_tick(ticks_);
    batch.draw(checker_, x_for_tick(ticks_), 96.0f, kSize, kSize, Color{1.0f, 1.0f, 1.0f, a}, false);
}
