#pragma once
// REPLAY THEATER of the mode select screen (screen 0x23, native/docs/scenes/replay.md): the menu of the four modes, the check of the memory
// card, the list of its replays, the question and the loading, as a function of the reference label L (home_state.h).
// Reading the card and playing a replay is up to the scene.
#include <array>
#include <cstdint>
#include <vector>

#include "formats/replay_file.h"
#include "scenes/list_view.h"
#include "scenes/load_waits.h"

namespace theater {

struct ReplayTheater {
    enum class Page { kMenu, kCheck, kList, kAsk, kLoading, kDone, kFail, kNone };   // kNone: no replays of this mode
    enum Item { kConquest, kChallengeTa, kChallengeCa, kTour, kItems };
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel };
    static constexpr int kLines = 10, kMenuIn = 30, kMenuOut = 19, kPanelIn = 32, kPanelOut = 31, kListIn = 28, kListOut = 17;
    static constexpr int64_t kFadeOut = 40, kFadeInLen = 20;

    void open(int64_t L, int on_item);
    void open_ghosts(int64_t L, bool ca = false);                  // of RECORD CHALLENGE: no menu, starts with the check of the card
    void update(int64_t L);                       // turns the pages; before the input
    Event tick(int64_t L, uint16_t edges);

    // Work for the scene.
    bool wants_list() const { return want_list_; }
    void set_list(const std::array<replayio::Slot, replayio::kSlots>& slots);
    bool wants_replay() const { return want_replay_; }
    void loaded(bool ok);
    int slot() const { return list.cursor < static_cast<int>(rows.size()) ? rows[static_cast<size_t>(list.cursor)] : -1; }
    const replayio::Slot* entry(int row) const {
        return row < 0 || row >= static_cast<int>(rows.size()) ? nullptr : &slots[static_cast<size_t>(rows[static_cast<size_t>(row)])];
    }

    bool panel() const { return page != Page::kMenu && page != Page::kList; }
    int length_in() const { return page == Page::kMenu ? kMenuIn : page == Page::kList ? kListIn : kPanelIn; }
    int length_out() const { return page == Page::kMenu ? kMenuOut : page == Page::kList ? kListOut : kPanelOut; }
    bool steady(int64_t L) const { return out < 0 && L >= from + length_in(); }
    bool open_at(int64_t L) const { return steady(L) && (leave < 0 || L < leave); }

    bool ghost = false;
    int64_t first = 0;
    Page page = Page::kMenu, next = Page::kMenu;
    int64_t from = 0, out = -1;
    int64_t state_from = 0;       // of the page inside of the open panel
    int64_t leave = -1;           // press that leaves the screen
    bool to_replay = false;
    int item = 0;
    int64_t blink = 0;
    int cursor = 1;               // 0 YES, 1 NO
    garage::ListView list;
    std::array<replayio::Slot, replayio::kSlots> slots{};
    std::vector<int> rows;        // the places in use

private:
    void enter(int64_t L, Page to);
    void go(int64_t L, Page to);
    void quit(int64_t L);         // to the menu; the ghosts have none and leave the screen

    bool want_list_ = false, want_replay_ = false, asked_ = false, answered_ = false, ok_ = false;
};

// The picture is some labels behind the input: the states of the last labels.
struct ReplayTheaterLog {
    std::array<ReplayTheater, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const ReplayTheater& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const ReplayTheater& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

}  // namespace theater
