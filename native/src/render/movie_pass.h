#pragma once
// One frame of the opening movie or the title as the renderer sees it: picture A feeds the even output rows,
// picture B the odd rows (exact GS field copy, movie_ps.hlsl). The caller passes the same texture twice when
// both fields agree, and the black texture where a field is not shown.
#include "render/sprite_batch.h"

struct MoviePass {
    bool active = false;
    const GpuTexture* a = nullptr;
    const GpuTexture* b = nullptr;
};
