#pragma once
// Environment layer B of the GARAGE (garage_render.md 10.1): the 128 x 128 Phong sphere map of the three scene lights that
// the EE generates with FUN_001a22e0 and the car's reflection draws add into the environment map.
#include <cstdint>
#include <string>
#include <vector>

#include "render/model_xform.h"
#include "vfs/file_source.h"

namespace garage {

constexpr int kEnvBSize = 128;

// RGBA8, rows top to bottom, alpha 0x80 everywhere. The light directions, colours and camera preset are read from the
// ELF through `game`; `view` = another camera (world -> camera, the convention of model_xform.h),
// `upright` = the lights as they are (muffler viewer); else their height is negated. Port of native/tools/env_layer_b.py (float32 arithmetic in the same order).
bool make_env_layer_b(const IFileSource& game, std::vector<uint8_t>& rgba, std::string& err, const modelxf::Mat4* view = nullptr, bool upright = false);

}  // namespace garage
