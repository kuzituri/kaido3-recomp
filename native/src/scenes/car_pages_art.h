#pragma once
// 2D art of the pages behind PLAYER'S CAR (car_pages.h). The packages are loaded by GarageArt.
#include <cstdint>
#include <vector>

#include "render/renderer.h"
#include "scenes/car_pages.h"
#include "scenes/home_art.h"
#include "ui/gs_draw.h"

namespace garage {

constexpr uint32_t kCarPagesPackages[] = {19433, 19434};

class CarPagesArt {
public:
    bool load(const IFileSource& game, std::string& err) { return catalog_.load(game, err); }
    const CarCatalog& catalog() const { return catalog_; }
    // The whole screen: backdrop, page, header, help bar and the fades.
    void draw(const home::HomeArt& kit, int64_t L, const CarPages& v, const GpuTexture& fb, std::vector<GsDraw>& out) const;

private:
    void list(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const CarPages& v) const;
    void sort_menu(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const CarPages& v) const;
    CarCatalog catalog_;
};

}  // namespace garage
