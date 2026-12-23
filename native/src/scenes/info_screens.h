#pragma once
// The information screens that open from the icon row of GARAGE with a black fade (info_screens.md): STATE PLAYER and PRIZE INFO.
// All labels as in garage_state.h.
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

#include "render/renderer.h"
#include "scenes/garage_state.h"
#include "scenes/home_art.h"
#include "scenes/prize_info.h"
#include "ui/gs_draw.h"

namespace garage {

// Black between the fade-out and the next screen, both ways (the original reads the packages from the disc).
inline int64_t info_open_delay(int item) { return load_waits::frames(item == kPrizeInfoItem ? 18 : 12, 1); }
inline int64_t info_close_delay() { return load_waits::frames(26, 1); }

constexpr uint32_t kInfoPackages[] = {19425, 19435, 19397, 19398, 19399, 19400};

struct InfoView {
    int item = -1;          // the item of the GARAGE row, -1 = no such screen
    int64_t first = 0;      // first label of the screen
    int64_t leave = -1;     // label of the press that leaves it
    PrizeInfo prize;
    // The picture is some labels behind the input: the states of the last labels.
    std::array<PrizeInfo, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = prize;
        logged = L;
    }
    const PrizeInfo& prize_at(int64_t L) const { return logged < 0 ? prize : log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
    bool active() const { return item >= 0; }
    int64_t end() const { return leave < 0 ? -1 : leave + kCancelFade + info_close_delay(); }   // first label of GARAGE
};

class InfoArt {
public:
    // The whole screen: backdrop, contents, header, help bar and the fades.
    // Returns the number of draws that lie under the 3D model of the screen.
    size_t draw(const home::HomeArt& kit, int64_t L, const InfoView& v, const GpuTexture& fb, std::vector<GsDraw>& out) const;

private:
    void player(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t c) const;
    size_t prize(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const PrizeInfo& v, bool leaving) const;
    static double kit_y(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, uint32_t part);   // y of a part, moved or not
};

constexpr int64_t kInfoInput = 32;   // the entry animation is over and the buttons work, from the first label

}  // namespace garage
