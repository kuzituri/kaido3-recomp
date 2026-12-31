#pragma once
// CONQUEST MODE sub menu of the game-mode select screen: pure logic (timeline and phase), port of
// native/tools/modesel_submenu.py (SubmenuScene.timeline / phase / overlay_alpha). Spec and facts vs guesses:
// native/docs/scenes/conquest_submenu.md. All times are GS labels (L = pad tick + 17, see mode_select_scene.h).
#include <cstdint>
#include <vector>

namespace modesel {

constexpr int kSubOutDelay = 1;          // sequence 7 (icon pop-out) starts this many labels after the OK press
constexpr int kSubHlHide = 1;            // icon highlight hidden from this many labels after the OK press
constexpr int kSubOpenGap = 1;           // gap between the end of sequence 7 and the start of sequence 5
constexpr int kSubTextDelay = 1;         // texts and gold highlight appear this many labels after sequence 5 ends
constexpr int kSubSelHide = 1;           // gold highlight hidden one label after the select (OK on an item)
constexpr int kSubPopLen = 17;           // sequence 7 of 19299
constexpr int kSubOpenLen = 18;          // sequence 5 of 19300
constexpr int kSubCloseLen = 14;         // sequence 6 of 19300
constexpr int kSubFadeLen = 40;          // fade-out A = floor(128 k / 40), k = L - select label
constexpr int kSubItems = 3;             // CONTINUE, NEW GAME, ADVANCE NEW GAME
constexpr uint32_t kSubEnableMask = 0x7; // scr+0xD4 bits of the reference save (all three rows enabled)
constexpr int kSubCancelLock = 37;       // GUESS: input locked until cancel re-entry + 37 (as the open lock)

enum class SubKey { kOk, kUp, kDown, kCancel };

// Phase of the sub menu at one label (modesel_submenu.phase(), plus the select state).
struct SubView {
    bool state1 = false;       // sub menu open or closing (icon row pop-out, bars, texts)
    bool reenter = false;      // state 0 again after a cancel: icon row sequence 4 replays from reenter_L
    int64_t reenter_L = 0;
    bool selected = false;     // OK on an item happened at or before L: fade-out
    int64_t sel_L = 0;
    bool hl_hide = false;      // icon highlight hidden (select highlight of the icon row)
    int c_pop = 0;             // sequence 7 counter
    int c_open = -1;           // sequence 5 counter (-1 none)
    int c_close = -1;          // sequence 6 counter (-1 none)
    bool text = false;         // item texts drawn
    int cursor = 0;            // sub menu cursor (gold row)
    bool blink_on = false;     // gold highlight of the cursor row blinks (sequence 0 from blink0)
    int64_t blink0 = 0;
    int items = kSubItems;     // rows of the menu
    uint32_t mask = kSubEnableMask;
};

class SubmenuState {
public:
    // A key read at label L (pad tick + 17). Keys inside the input lock are ignored (reference rule).
    // Returns true when the key was accepted.
    bool key(SubKey k, int64_t L);
    SubView view(int64_t L) const;
    // True while the icon row must not see pad input (sub menu open or selected, or the cancel lock).
    bool icon_blocked(int64_t L) const { return state_ != 0 || L < lock_until_; }
    // RECORD TOUR has two rows, and CONTINUE only with a tour in the save.
    void set_rows(int items, uint32_t mask) { items_ = items, mask_ = mask; }
    bool tour() const { return items_ != kSubItems; }
    int state() const { return state_; }      // 0 icon row, 1 sub menu, 2 item selected
    int cursor() const { return cur_; }
    int64_t lock_until() const { return lock_until_; }

private:
    enum Kind { kOpen, kMove, kClose, kSelect };
    struct Ev {
        Kind kind;
        int64_t L;
        int cursor;   // kMove: new cursor
        int64_t aux;  // kClose: reenter label
    };
    const Ev* last(Kind kind, int64_t L) const;
    int step_cursor(int cur, int d) const;

    std::vector<Ev> ev_;
    int state_ = 0;
    int cur_ = 0;
    int items_ = kSubItems;
    uint32_t mask_ = kSubEnableMask;
    int64_t lock_until_ = 0;
};

// Fade-out alpha (0..128) of k = L - select label: floor(128 k / 40), 128 from k = 40 on.
int sub_fade_alpha(int64_t k);

}  // namespace modesel
