#pragma once
#include <vector>

#include "scenes/home_art.h"
#include "scenes/record_state.h"

namespace record {

// Drawing of RECORD CHALLENGE; the kit is that of HOME.
struct RecordArt {
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    static void draw(const home::HomeArt& kit, int64_t L, const Record& v, const GpuTexture& fb, std::vector<GsDraw>& out);
};

}  // namespace record
