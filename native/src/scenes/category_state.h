#pragma once
// CATEGORY RACE event screen (screen 2) state machine.
// Spec: native/docs/scenes/category_race.md section 3.
#include <array>
#include <cstdint>
#include <vector>

#include "formats/save_data.h"
#include "game/category.h"
#include "scenes/load_waits.h"
#include "scenes/parking_state.h"

namespace garage {

// Sequence lengths filled from the motion bank (TOC 19297).
struct CategorySeqLens {
    int64_t type_in = 0;          // GO PASS state 2 seq 0x103
    int64_t type_out = 0;         // GO PASS state 2 seq 0x104
    int64_t events_in = 0;        // f8 seq 0x105
    int64_t events_bg_loop = 0;   // f8 seq 0x106
    int64_t photo_in = 0;         // photo seq 0x107
    int64_t data_in = 0;          // f9 seq 0x10A
    int64_t rows_out = 0;         // f9 seq 0x10B
    int64_t rows_in = 0;          // f9 seq 0x10C
    int64_t name_next = 0;        // f9 seq 0x10D
    int64_t name_prev = 0;        // f9 seq 0x10E
    int64_t photo_swap = 0;       // photo seq 0x10F
    int64_t logo_in = 0;          // logo seq 0x112
    int64_t logo_next = 0;        // logo seq 0x113
    int64_t logo_prev = 0;        // logo seq 0x114
    int64_t icons_in = 0;         // fc seq 0x123
    int64_t icons_out = 0;        // fc seq 0x124
    int64_t help_in = 0;          // fe seq 0x125
    int64_t help_out = 0;         // fe seq 0x126
    int64_t help_data_in = 0;     // ff seq 0x127
    int64_t help_data_out = 0;    // ff seq 0x128
    int64_t help_scroll_up = 0;   // ff seq 0x129
    int64_t help_scroll_down = 0; // ff seq 0x12A
    int64_t popup_in = 0;         // 19307 seq 0xA
    int64_t popup_out = 0;        // 19307 seq 0xB
    int64_t notice_in = 0;        // 19306 seq 0x8
    int64_t notice_out = 0;       // 19306 seq 0x9
    int64_t gym_in = 0;           // fa (19439) seq 0x11B
    int64_t gym_out = 0;          // fa seq 0x11C
    int64_t gym_from_icons = 0;   // fa seq 0x11D
    int64_t gym_level_next = 0;   // fa seq 0x11E
    int64_t gym_level_prev = 0;   // fa seq 0x11F
    int64_t gym_photo_in = 0;     // fb (19440) seq 0x122
    int64_t gym_icons_in = 0;     // fd (19613) seq 0x285
    int64_t gym_icons_out = 0;    // fd seq 0x286
};

struct CategoryState {
    enum class State {
        kEvents = 0,
        kIcons = 1,
        kHelp = 2,
        kGymkhana = 3,
        kGymkhanaIcons = 4,
        kGymkhanaHelp = 5,
        kAssist = 6,
        kRefused = 7,
    };
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel, kBackToGoPass, kCourseData, kStartRace };

    State state = State::kEvents;
    int prev_state = -1;             // -1 on fresh entry, else previous State value
    bool settled = false;            // after the pages of the item and the C-Lv: the page is there at once, without its sequences
    bool from_info = false;          // returned from course data (screen 4): bars gone immediately
    int course = 0;                  // 0..10
    int screen_type = 0;             // GO PASS type cursor: 0 NORMAL, 1 GYMKHANA, 2 ADVANCE, 3 MASTER
    int table_idx = 0;               // 0 NORMAL, 1 ADVANCE, 2 MASTER, 3 GYMKHANA
    int gym_level = 0;               // GYMKHANA level 0..9
    int gym_mode = 0;                // GYMKHANA mode: 0 TA ATTACK, 1 CA ATTACK
    int gym_prev_level = 0;
    int gym_move_dir = 0;
    int64_t gym_move_at = -1;
    std::vector<int> event_list;     // open event indices in table_idx for `course`
    int cursor = 0;                  // index in event_list
    int event_prev_cursor = 0;       // previous cursor during slide transition
    int event_move_dir = 0;          // +1 next, -1 prev, 0 none
    int64_t event_move_at = -1;
    int icon = 0;                    // 0 ENTRY, 1 PADDOCK, 2 COURSE DATA
    int assist = 1;                  // 0 YES, 1 NO (YES when sys+0x21D40 != 0)
    int refused_state = 7;           // 7, 8 or 9 (category_race.md 3.3)
    uint32_t refused_msg = 0;
    uint32_t refused_param = 0;

    int help_top = 0;                // first visible row in CATEGORY HELP eligible cars list
    int help_total = 0;              // total eligible cars
    int help_scroll_dir = 0;         // +1 down, -1 up, 0 none
    int64_t help_scroll_at = -1;

    std::array<State, 8> history{};
    int history_len = 0;

    int64_t frame_first = 0;
    int64_t first = 0;
    int64_t icons_first = 0;
    int64_t blink_origin = 0;
    int64_t exit_at = -1;
    State exit_to = State::kEvents;
    int64_t fade_out_at = -1;
    int64_t info_at = -1;
    bool fade_to_go_pass = false;    // else the fade leads to the race

    void open(int64_t first_L, int course_idx, int scr_type,
              const game::CategoryTable& table, const saveio::SaveData& save,
              const CategorySeqLens& lens);
    void open_after_race(int64_t first_L, int course_idx, int scr_type, int event_index,
                         const game::CategoryTable& table, const saveio::SaveData& save,
                         const CategorySeqLens& lens);
    void open_gymkhana_after_race(int64_t first_L, int course_idx, int level, int mode,
                                  const saveio::SaveData& save, const CategorySeqLens& lens);
    bool is_gymkhana() const { return screen_type == 1; }
    void back_from_info(int64_t first_L, const CategorySeqLens& lens);
    void update(int64_t L, const CategorySeqLens& lens);
    Event tick(int64_t L, uint16_t edges, const game::CategoryTable& table,
               const saveio::SaveData& save, const std::vector<uint8_t>& car_db,
               const game::CategoryCarMetrics* metrics, const CategorySeqLens& lens);

    int current_event_index() const {
        if (event_list.empty()) return -1;
        return event_list[static_cast<size_t>(cursor)];
    }
    const game::CategoryEvent* current_event(const game::CategoryTable& table) const {
        const int idx = current_event_index();
        if (!table.loaded() || idx < 0) return nullptr;
        return &table.event(table_idx, idx);
    }

    int64_t input_from(const CategorySeqLens& lens) const;
    int64_t fade_exit_label() const {
        return fade_out_at >= 0 ? fade_out_at + kGoPassFadeLen + load_waits::frames(1, 1) : -1;
    }
    int a128(int64_t L) const;
    bool black(int64_t L) const { return fade_out_at >= 0 && L >= fade_out_at + kGoPassFadeLen; }

private:
    void push(State s);
    State pop();
};

}  // namespace garage
