#include "scenes/env_layer_b.h"

namespace garage {

// TODO(oracle_3d_audit 13): port of FUN_001a22e0 (per-pixel Phong exponent 32 of the three lights on the unit-disc normal,
// garage_render.md 10.1). Placeholder: black with alpha 128 (the layer adds nothing).
void make_env_layer_b(std::vector<uint8_t>& rgba) {
    rgba.assign(static_cast<size_t>(kEnvBSize) * kEnvBSize * 4, 0);
    for (size_t i = 3; i < rgba.size(); i += 4) rgba[i] = 255;
}

}  // namespace garage
