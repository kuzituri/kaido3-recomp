#pragma once
// One frame of the opening movie as the renderer sees it: the 640x448 picture k (texture a) and
// picture k+1 (texture b), and whether the odd-vsync row weave applies (see movie_ps.hlsl).
#include "render/sprite_batch.h"

struct MoviePass {
    bool active = false;
    const GpuTexture* a = nullptr;
    const GpuTexture* b = nullptr;
    bool weave = false;
};
