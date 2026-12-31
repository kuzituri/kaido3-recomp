#pragma once
#include <array>
#include <string>
#include <vector>

#include "game/dealer.h"
#include "scenes/day_shop_state.h"
#include "scenes/home_art.h"
#include "scenes/tour_state.h"

namespace tour {

// Drawing of RECORD TOUR (record_tour.md 3); the kit is that of HOME.
// What the RANKING page shows: the player over the stages already run, and the leader in points.
struct Ranking {
    int stages = 0;                 // run
    int64_t time = 0, loss = 0;     // ms, `time` without the loss time
    int64_t lead_time = 0;          // of the leader, with the loss time
    int points = 0, lead_points = 0;
    bool leading = false;
    std::array<int, 11> got{};      // points of each stage
};

class TourArt {
public:
    static void stage_head(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int stage, int weather);
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    // Behind the 3D car, and as the cover of the ring.
    static void backdrop(const home::HomeArt& kit, int64_t L, const GpuTexture& fb, std::vector<GsDraw>& out, double weight = 1.0);
    // `stats`: the figures of the car; `weather`: kind 0 to 5 of the stage.
    static void draw(const home::HomeArt& kit, int64_t L, const Tour& v, int weather, const game::DealerData& data, const dayshop::SeqLens& lens,
                     const game::CarStats& stats, const Ranking& rank, const GpuTexture& fb, std::vector<GsDraw>& out);

private:
    static void ranking(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Tour& v, const Ranking& rank, const game::CarStats& stats);
};

}  // namespace tour
