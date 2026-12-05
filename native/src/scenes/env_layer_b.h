#pragma once
// Environment layer B of the GARAGE (garage_render.md 10.1): the 128 x 128 Phong sphere map of the three scene lights that
// the EE generates with FUN_001a22e0 and the car's reflection draws add into the environment map.
#include <cstdint>
#include <vector>

namespace garage {

constexpr int kEnvBSize = 128;

// RGBA8, rows top to bottom; GS alpha 128 maps to 255.
void make_env_layer_b(std::vector<uint8_t>& rgba);

}  // namespace garage
