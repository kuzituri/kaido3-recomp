#pragma once
// The information screens that open from the icon row of GARAGE with a black fade (info_screens.md): STATE PLAYER.
// All labels as in garage_state.h.
#include <cstdint>
#include <vector>

#include "render/renderer.h"
#include "scenes/garage_state.h"
#include "scenes/home_art.h"
#include "ui/gs_draw.h"

namespace garage {

// Black between the fade-out and the next screen, both ways (the original reads the packages from the disc).
inline int64_t info_open_delay() { return load_waits::frames(12, 1); }
inline int64_t info_close_delay() { return load_waits::frames(26, 1); }

constexpr uint32_t kInfoPackages[] = {19425, 19435};

struct InfoView {
    int item = -1;          // the item of the GARAGE row, -1 = no such screen
    int64_t first = 0;      // first label of the screen
    int64_t leave = -1;     // label of the press that leaves it
    bool active() const { return item >= 0; }
    int64_t end() const { return leave < 0 ? -1 : leave + kCancelFade + info_close_delay(); }   // first label of GARAGE
};

class InfoArt {
public:
    // The whole screen: backdrop, contents, header, help bar and the fades.
    void draw(const home::HomeArt& kit, int64_t L, const InfoView& v, const GpuTexture& fb, std::vector<GsDraw>& out) const;

private:
    void player(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t c) const;
};

constexpr int64_t kInfoInput = 32;   // the entry animation is over and the buttons work, from the first label

}  // namespace garage
