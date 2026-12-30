#pragma once
// REPLAY SAVE of the popup after a race: the check, the list of the replays on the memory card, the question and the writing
// (native/docs/scenes/replay.md, "Saving"). Drawn by BattleHud::draw_replay_save.
#include <array>
#include <cstdint>
#include <vector>

#include "formats/replay_file.h"
#include "input/pad_state.h"
#include "scenes/list_view.h"

namespace race {

class ReplaySave {
public:
    enum class Page { kCheck, kList, kAsk, kSaving, kDone, kFail, kFull };
    static constexpr int kFade = 20, kPanelIn = 32, kPanelOut = 32, kListIn = 28, kListOut = 15, kInfoIn = 20, kInfoOut = 10;

    void open(int64_t L, const replayio::Preview& own, bool ghost = false);
    void close() { on_ = false; }
    bool on() const { return on_; }
    void update(int64_t L, const PadFrame& in);

    // Work for the caller: read the card, write the file into slot().
    bool wants_list() const { return on_ && want_list_; }
    void set_list(const std::array<replayio::Slot, replayio::kSlots>& slots);
    bool wants_write() const { return on_ && want_write_; }
    int slot() const;   // the chosen place; NEW DATA = the first free one, -1 = none
    void written(bool ok);
    bool finished(int64_t L) const { return on_ && leave >= 0 && L >= leave + kFade; }

    bool panel() const { return page != Page::kList; }
    bool steady(int64_t L) const { return out < 0 && leave < 0 && L >= from + (panel() ? kPanelIn : kListIn); }
    int shade(int64_t L) const;   // 0..128
    // Line of the list: null = NEW DATA.
    const replayio::Slot* entry(int row) const;
    int entry_slot(int row) const { return row <= 0 || row > static_cast<int>(rows.size()) ? -1 : rows[static_cast<size_t>(row - 1)]; }

    Page page = Page::kCheck, next = Page::kCheck;
    int64_t first = 0, from = 0, out = -1, leave = -1;
    int64_t state_from = 0;   // of the page inside of the open panel
    int64_t blink = 0;
    int cursor = 1;           // 0 YES, 1 NO
    garage::ListView list;
    replayio::Preview own;
    bool ghost = false;       // GHOST SAVE of RECORD CHALLENGE

private:
    void go(int64_t L, Page to);
    void enter(int64_t L, Page to);

    bool on_ = false, want_list_ = false, want_write_ = false, asked_ = false, answered_ = false, ok_ = false;
    std::array<replayio::Slot, replayio::kSlots> slots_{};
    std::vector<int> rows;    // the places in use
};

}  // namespace race
