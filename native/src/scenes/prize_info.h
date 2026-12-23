#pragma once
// PRIZE INFO (screen 0x1B, info_screens.md 4): the list of the 40 prizes and the page of one of them. All labels as in garage_state.h.
#include <algorithm>
#include <cstdint>

#include "formats/save_data.h"
#include "scenes/list_view.h"
#include "scenes/load_waits.h"

namespace garage {

struct PrizeInfo {
    enum class Page { kList, kPrize };
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel, kLeave };
    static constexpr int kCount = 40, kLines = 9;
    static constexpr int64_t kListIn = 26, kListOut = 14, kPrizeIn = 20, kPrizeOut = 10, kTurn = 20;
    static constexpr int64_t kGap = 2;           // labels between the end of one page and the first of the next
    static constexpr int64_t kSwap = 10;         // of a turn: the texts change, the next model is read
    static constexpr int64_t kRingIn = 19, kRingHold = 10;   // from the start of the camera path: the ring goes, the model comes

    void open(int64_t first) {
        page = Page::kList;
        page_from = first;
        page_out = turn = -1;
        list = ListView{};
        list.open(kCount, kLines, first + kListIn);
    }
    int64_t input_from() const { return page_from + (page == Page::kList ? kListIn : kPrizeIn) + 1; }
    bool closing(int64_t L) const { return page_out >= 0 && L < next_from(); }
    int64_t next_from() const { return page_out + (page == Page::kList ? kListOut : kPrizeOut) + kGap; }

    // `edges` as from PadRepeat, `pressed_now` = the newly pressed buttons.
    Event tick(int64_t L, uint16_t edges);
    static bool owned(const saveio::SaveData& s, int n);
    // The page change that is due at label L (call before drawing and before the input).
    void update(int64_t L);

    // The prize whose texts are shown, and the one whose model is shown.
    int shown(int64_t L) const { return turn >= 0 && L < turn + kSwap ? before : list.cursor; }

    // The model: -1 = none, else the labels since the start of its camera path (negative while it is read).
    bool model(int64_t L) const { return page == Page::kPrize && page_out < 0 && L >= asked(); }
    int64_t asked() const { return turn >= 0 ? turn + kSwap : page_from; }
    int64_t path_from() const { return asked() + load_waits::frames(turn >= 0 ? 9 : 12, 1); }
    int64_t fade_from() const { return load_waits::reference ? std::max(path_from(), turn >= 0 ? asked() + kRingIn : 0) + kRingHold : path_from(); }

    Page page = Page::kList;
    int64_t page_from = 0;     // first label of the page
    int64_t page_out = -1;     // press that leaves it for the other page
    ListView list;
    int64_t arrows = 0;        // start of the blinking of the arrows of the prize page
    int64_t turn = -1;         // press of LEFT or RIGHT
    int turn_dir = 0;          // +1 = to the next prize
    int before = 0;            // the prize before the turn
};

}  // namespace garage
