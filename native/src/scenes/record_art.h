#pragma once
#include <vector>

#include "scenes/home_art.h"
#include "scenes/record_course.h"
#include "scenes/record_state.h"

namespace record {

// Drawing of RECORD CHALLENGE; the kit is that of HOME.
class RecordArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    static void course(const home::HomeArt& kit, int64_t L, const Course& v, const GpuTexture& fb, const GsDraw* film, std::vector<GsDraw>& out);   // screen 0x1D
    static bool best_time(const saveio::SaveData& save, const Record& v, int& minutes, int& seconds, int& thousandths,
                          std::vector<int64_t>* parts = nullptr);
    static void draw(const home::HomeArt& kit, int64_t L, const Record& v, const GpuTexture& fb, std::vector<GsDraw>& out);

    static void backdrop(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t from, int kind = 0);   // of the confirmation and the saved ghosts, with RP

private:
    static void confirmation(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Record& v);
};

}  // namespace record
