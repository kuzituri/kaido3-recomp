#pragma once
// HOME event popup (day HOME states 1/2, package 0x57 = TOC 19633, native/docs/scenes/day_night.md 4.6).
// Queue of (index, param) popups shown after HOME's entry motion ends.
#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "render/renderer.h"
#include "scenes/home_art.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"
#include "scenes/info_text.h"

namespace evpopup {

struct PopupItem {
    int index = 0;   // 0..11 (table 0x3D8600 / 0x3D8710)
    int param = 0;   // optional message argument
};

struct SeqLens {
    int64_t in = 19;   // 0x2C2 (19633 open)
    int64_t out = 19;  // 0x2C3 (19633 close)
};

struct EventPopup {
    enum class Event { kNone, kOk, kFinished };

    void clear();
    void enqueue(int index, int param = 0);
    bool pending() const { return !queue.empty(); }
    bool active() const { return showing; }
    // Starts showing the queued popups from label L. Returns true if a popup opened.
    bool start(int64_t L);
    // Advances closing -> next page / next popup / finished. Returns true when all popups finish.
    bool update(int64_t L, const SeqLens& lens);
    Event tick(int64_t L, uint16_t edges, const SeqLens& lens);
    bool texts_ready(int64_t L, const SeqLens& lens) const { return showing && close_from < 0 && L >= open_from + lens.in; }

    std::deque<PopupItem> queue;
    bool showing = false;
    PopupItem current{};
    int page = 0;
    int64_t open_from = -1;
    int64_t close_from = -1;
};

struct EventPopupLog {
    std::array<EventPopup, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const EventPopup& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const EventPopup& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

class EventPopupArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    static void fill_lengths(const home::HomeArt& kit, SeqLens& lens);
    static void draw(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const EventPopup& v,
                     const SeqLens& lens);

private:
    static bool origin(const home::HomeArt& kit, uint32_t pkid, uint32_t part, int gid, double& x, double& y);
    static void draw_centred_big(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, const garage::InfoText::Glyphs& text);
};

}  // namespace evpopup
