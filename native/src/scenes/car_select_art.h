#pragma once
// 2D art of PLAYER'S CAR (screen 0x19, car_select_state.h) and of the loading ring that covers a car change. The packages are
// loaded by GarageArt; the backdrop and the 3D layer are GARAGE's.
#include <cstdint>
#include <vector>

#include "render/renderer.h"
#include "scenes/car_select_state.h"
#include "scenes/home_art.h"
#include "ui/gs_draw.h"

namespace garage {

constexpr uint32_t kCarSelectPackages[] = {19324, 19427, 19428, 19448, 19705};

class CarSelectArt {
public:
    void ui(const home::HomeArt& kit, int64_t L, const CarSelectView& v, const GpuTexture& fb, std::vector<GsDraw>& out) const;
    // The cover over the 3D layer: `from` = first label without the old car, `ready` = first label of the new one (-1 = still loading).
    void loading(const home::HomeArt& kit, int64_t L, int64_t from, int64_t ready, const GpuTexture& fb, std::vector<GsDraw>& out,
                 bool cover = true, bool grown = false) const;   // without `cover`: only the ring; grown: without the entry animation
    // How much of the 3D layer the cover hides, 1 .. 0, `t` labels after the ring began to go.
    double cover_alpha(const home::HomeArt& kit, int64_t t) const;
};

constexpr int64_t kLoadingOutLen = 20;   // the cover is gone this long after `ready`

}  // namespace garage
