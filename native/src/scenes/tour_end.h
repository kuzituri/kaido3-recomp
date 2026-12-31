#pragma once
// The end of RECORD TOUR (screen 0x22, native/docs/scenes/record_tour.md 10): the results of all stages roll by, then the place in the
// whole tour. Everything is a function of the reference label L (home_state.h).
#include <array>
#include <cstdint>
#include <string>

#include "game/record_tour.h"
#include "scenes/home_art.h"

namespace tour {

struct Ending {
    enum class Event { kNone, kOk, kCancel };
    static constexpr int64_t kRoll = 3300, kFade = 40, kFadeIn = 20;

    struct Row {
        int kind = 0;               // of the weather, 0..5
        int place = 0, points = 0;
        bool retired = false;
        int64_t ms = 0;             // with the loss time
        int64_t total_ms = 0;       // up to this stage
        int total = 0;              // points up to this stage
    };

    void open(int64_t from);
    void update(int64_t L);
    Event tick(int64_t L, uint16_t edges);
    int64_t exit_label() const;

    int64_t first = 0;
    int64_t skip = -1;              // the roll goes black
    int64_t last_from = -1;         // the page with the place
    int64_t leave = -1;
    int group = 0, place = 0;       // place in the tour, 0 = first
    uint32_t maker = 0, model = 0;
    std::array<Row, game::kTourStages> rows;
};

class EndingArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    static void draw(const home::HomeArt& kit, int64_t L, const Ending& v, const GpuTexture& fb, std::vector<GsDraw>& out);

private:
    static void roll(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t c, const Ending& v);
};

}  // namespace tour
