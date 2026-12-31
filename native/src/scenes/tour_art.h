#pragma once
#include <string>
#include <vector>

#include "game/dealer.h"
#include "scenes/day_shop_state.h"
#include "scenes/home_art.h"
#include "scenes/tour_state.h"

namespace tour {

// Drawing of RECORD TOUR (record_tour.md 3); the kit is that of HOME.
class TourArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    // Behind the 3D car, and as the cover of the ring.
    static void backdrop(const home::HomeArt& kit, int64_t L, const GpuTexture& fb, std::vector<GsDraw>& out, double weight = 1.0);
    // `stats`: the figures of the car; `weather`: kind 0 to 5 of the stage.
    static void draw(const home::HomeArt& kit, int64_t L, const Tour& v, int weather, const game::DealerData& data, const dayshop::SeqLens& lens,
                     const game::CarStats& stats, const GpuTexture& fb, std::vector<GsDraw>& out);
};

}  // namespace tour
