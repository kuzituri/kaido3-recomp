#pragma once
// GO PASS (screen 0x0B, states 0/1) and Parking Area (screen 0x09, states 0, 1/2, 3, 6, 0xF).
// Specs: native/docs/scenes/go_pass.md and native/docs/scenes/parking.md.
#include <array>
#include <cstdint>
#include <vector>

#include "formats/save_data.h"
#include "game/part_list.h"
#include "scenes/list_view.h"
#include "scenes/load_waits.h"
#include "scenes/rival_info.h"

namespace garage {

// ------------------------------------------------------------------ Shared constants
constexpr int64_t kGoPassFadeLen = 40;      // HOME <-> 0x0B, 0x0B <-> 9, 9 -> race fade-out
constexpr int64_t kGoPassFadeInLen = 20;    // generic fade-in overlay length (as GARAGE / TEST RUN)
inline int64_t go_pass_black() { return load_waits::frames(10, 1); }

// ------------------------------------------------------------------ Screen 0x0B: GO PASS
constexpr int kGoPassCourseCount = 19;      // LONG 0..10, SHORT 11..18
constexpr int kGoPassLongCount = 11;
constexpr int kGoPassMenuItems = 4;         // 0 CATEGORY RACE, 1 ENTER PARKING, 2 PRACTICE, 3 TIRE EXCHANGE

// Sequence lengths from parking.md section 5 (in frames).
constexpr int64_t kLenGpFrameIn = 60;       // 19387 seq 0x94
constexpr int64_t kLenGpNamesIn = 70;       // 19386 seq 0x90
constexpr int64_t kLenGpMapIn = 50;         // 19388 seq 0x96
constexpr int64_t kLenGpMove = 11;          // 19386 seq 0x92 / 0x93
constexpr int64_t kLenGpMenuIn = 42;        // 19389 seq 0x99
constexpr int64_t kLenGpMenuOut = 17;       // 19389 seq 0x9B
constexpr int64_t kLenGpTyreSideIn = 18;    // 19670 seq 0x2FE
constexpr int64_t kLenGpTyreSideOut = 14;   // 19670 seq 0x2FF
constexpr int64_t kLenGpTyreListIn = 60;    // 19671 seq 0x300
constexpr int64_t kLenGpTyreDoneIn = 17;    // 19306 seq 0x8
constexpr int64_t kGpTyreTextsFrom = 30;   // the rows of the list are written, the light starts
constexpr int kGpTyreLines = 10;

struct GoPassState {
    enum class Page { kCourse = 0, kMenu = 1, kCategoryType = 2, kPractice = 3, kTyreSide = 6, kTyreList = 7, kTyreDone = 8 };
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel, kEnterCategory, kEnterParking, kEnterPractice, kEnterFilm, kExitHome };

    Page page = Page::kCourse;
    int course = 0;             // scr+0x1F0
    int course_prev = 0;
    int course_step = 0;        // -1 left, +1 right, 0 none
    int64_t course_move = -1;
    int menu_cursor = 1;        // scr+0x1F1 (0..3)
    int category_type = 0;      // scr+0x1F2 (0 NORMAL, 1 GYMKHANA, 2 ADVANCE, 3 MASTER, 4 PADDOCK)
    uint32_t category_type_mask = 0;  // scr+0x1FC (bits 0..4; GYMKHANA/PADDOCK masked out for now)
    bool label_held = false;     // the menu comes back from PRACTICE / TIRE EXCHANGE: its label is there from the first frame
    bool from_tyres = false;    // the menu comes back from the rows of TIRE EXCHANGE: the title slides down
    int practice_kind = 0;      // scr+0x1F3 (0 TA ATTACK, 1 CA ATTACK)
    int tyre_side = 0;          // 0 both, 1 front, 2 rear
    ListView tyre_list;
    std::vector<game::PartList::Spare> tyre_spares;
    int tyre_part = -1;         // chosen part id for kTyreDone
    int64_t tyre_popup_at = -1; // 19306 seq 8 start label
    int64_t tyre_popup_out = -1;
    bool tyre_committed = false;
    int night = 1;              // scr+0x1F4 (sys+0xD14)
    uint32_t course_mask = 0x7FFu;   // scr+0x1EC
    uint32_t menu_mask = 0x6u;       // scr+0x1F8
    bool fresh_entry = true;    // false when returning from state 1 or screen 9 (19387 not replayed)

    int64_t first = 0;          // first draw label of current state
    int64_t frame_first = 0;    // first draw label of 19387 (plays once per visit)
    int64_t blink_origin = 0;
    int64_t exit_at = -1;       // 19389 exit (0x9B), 19537 exit (0x1D2), 19670 exit (0x2FF) or fade-out start
    Page exit_to = Page::kCourse;
    int64_t fade_out_at = -1;   // fade to HOME, screen 9 or screen 0x1A
    int64_t inner_fade_at = -1;     // inner fade-out start (between tyre pages / back to menu)
    int64_t inner_fade_in_at = -1;  // label when the inner fade target opens
    int64_t inner_fade_in_from = -1;// first label of the 20-label inner fade-in
    Page inner_fade_to = Page::kTyreSide;
    bool inner_fade_commit = false; // write the chosen tyre change when inner fade finishes
    bool fade_to_category = false;
    bool fade_to_parking = false;
    bool fade_to_practice = false;
    bool fade_to_film = false;
    int64_t practice_in_len = 0;    // 19537 seq 0x1D1 length (filled from sequence bank)
    int64_t practice_out_len = 0;   // 19537 seq 0x1D2 length (filled from sequence bank)
    int64_t category_type_in_len = 0;   // sequences 0x103 length (filled from sequence bank)
    int64_t category_type_out_len = 0;  // sequences 0x104 length (filled from sequence bank)

    void open_from_home(int64_t first_L, const saveio::SaveData& save);
    void open_from_parking(int64_t first_L, const saveio::SaveData& save, int prev_course);
    void open_from_practice(int64_t first_L, const saveio::SaveData& save, int prev_course, int prev_kind);
    void open_from_category(int64_t first_L, const saveio::SaveData& save, int prev_course, int prev_type, uint32_t raw_type_mask);
    void update(int64_t L, saveio::SaveData& save, const game::PartList* parts = nullptr);
    Event tick(int64_t L, uint16_t edges, saveio::SaveData& save, const game::PartList* parts = nullptr, uint32_t raw_category_mask = 0);

    int64_t input_from() const;
    int64_t fade_exit_label() const { return fade_out_at >= 0 ? fade_out_at + kGoPassFadeLen + go_pass_black() + (fade_to_practice ? load_waits::frames(21, 0) : 0) : -1; }
    int a128(int64_t L) const;
    bool black(int64_t L) const { return fade_out_at >= 0 && L >= fade_out_at + kGoPassFadeLen; }
    void update_menu_mask(const saveio::SaveData& save);

private:
    int step_course(int dir) const;
    int step_menu(int dir) const;
    int step_category_type(int dir) const;
    void build_tyre_list(const saveio::SaveData& save, const game::PartList* parts, int64_t first_L);
};

// ------------------------------------------------------------------ Parked rivals (FUN_0022EFF0)
constexpr int kParkingAreas = 5;            // A..E
constexpr int kParkingSlots = 6;            // 0..5 per area
constexpr size_t kSysParkingOff = 0x5258;   // 5 * 6 * s32 rival ids (-1 empty)

// Area environment group by course index (go_pass.md 2 / parking.md 1).
int parking_env_group(int course);

// Environment pack TOC id (parking.md 4).
uint32_t parking_env_toc(int group, int night, int weather, int area);

// Writes 5x6 rival ids to sys+0x5258 using the same LCG RNG as the shops (FUN_00141480).
void fill_parked_rivals(std::vector<uint8_t>& sys, const RivalTable& rivals, int course, uint32_t& rng);

// Reads sys+0x5258[area][slot]; returns -1 if empty or out of bounds.
int find_team_leader(const RivalTable& rivals, int team_id);   // number of the rival with mark 2 of the team, or -1
int parked_rival_at(const saveio::SaveData& save, int area, int slot);

// Stake info (FUN_00234E90, go_pass.md 2.2).
struct RivalStake {
    uint32_t type = 0;          // 1 part, 2/3 car, 4/5 CP
    uint32_t value = 0;         // CP in units of 1,000, or item id
    bool conquest = false;      // wins >= 1
};
RivalStake rival_stake(const saveio::SaveData& save, const RivalTable& rivals, int rival_id);

// ------------------------------------------------------------------ Screen 0x09: Parking Area
// Sequence lengths from parking.md sections 2 and 3 (in frames).
constexpr int64_t kLenPkFrameIn = 60;       // 19543 seq 0x1B3
constexpr int64_t kLenPkMapIn = 60;         // 19524 seq 0x1B5
constexpr int64_t kLenPkCourseIn = 20;      // 19525 seq 0x1B7
constexpr int64_t kLenPkCardIn = 20;        // 19526 seq 0x1B8
constexpr int64_t kLenPkCardSlide = 16;     // 19526 seq 0x1B9 / 0x1BA
constexpr int64_t kLenPkTalkIn = 30;        // 19445 seq 0x12F
constexpr int64_t kLenPkTalkOut = 20;       // 19445 seq 0x130
constexpr int64_t kLenPkSubIn = 25;         // 19532 seq 0x1C3
constexpr int64_t kLenPkSubOut = 17;        // 19532 seq 0x1C4
constexpr int64_t kLenPkDataIn = 20, kLenPkDataOut = 10;          // 19529 seq 0x1BD / 0x1BE
constexpr int64_t kLenPkProfileIn = 20, kLenPkProfileOut = 20;    // 19533 seq 0x1C5 / 0x1C6
constexpr int kProfileLines = 4;            // lines of the text that show at a time
constexpr int64_t kLenPkPopupIn = 24;       // 19307 seq 0xA
constexpr int64_t kLenPkPopupOut = 24;      // 19307 seq 0xB

struct ParkingBattleRequest {
    int rival_id = -1;
    int course = 0;             // course index (0..18)
    int area = 0;
    bool shift_assist = false;
};

// The picture shows the state of a few labels ago: what the last ticks left, by label.
template <class T>
struct StateLog {
    std::array<T, 16> kept{};
    int64_t last = -1;
    void keep(int64_t L, const T& now) {
        if (last < 0 || L != last + 1) kept.fill(now);
        kept[static_cast<size_t>(L & 15)] = now;
        last = L;
    }
    const T& at(int64_t L, const T& now) const { return last < 0 ? now : kept[static_cast<size_t>(std::clamp(L, last - 15, last) & 15)]; }
};

struct ParkingState {
    enum class State { kMap = 0, kCard = 1, kCard2 = 2, kTalk = 3, kData = 4, kSubmenu = 6, kProfile = 0xB, kShiftAssist = 0xF };
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel, kAreaChanged, kSlotChanged, kBackToGoPass, kStartBattle, kCourseData };

    State state = State::kMap;
    int course = 0;             // +0x1DC
    int area = 0;               // +0x1DF (0..4)
    int slot = 0;               // +0x1E0 (0..5)
    int slot_prev = 0;
    int slot_step = 0;          // -1 / +1 / 0
    int64_t slot_move = -1;
    int submenu = 0;            // +0x1E1 (0 battle, 1 profile, 2 course info)
    uint32_t submenu_mask = 7;  // +0x214
    int text = 0, text_steps = 0;   // profile: first line that shows, and the number of such positions (set by the scene)
    int assist = 0;             // +0x1E3 (1 = assist / YES, 0 = NO)
    int weather = 0;            // +0x208
    int night = 1;              // +0x20C
    int env_group = 0;          // +0x210

    bool from_card = false;     // returning to kMap from card view skips 19543 entry
    int64_t first = 0;          // first draw label of current state
    int64_t map_frame_first = 0;
    int64_t card_first = 0;
    int64_t talk_first = 0;
    int64_t sub_first = 0;
    int64_t popup_first = 0;
    int64_t blink_origin = 0;
    int64_t exit_at = -1;       // closing sequence start
    State exit_to = State::kMap;
    int64_t fade_out_at = -1;
    int64_t info_at = -1;       // COURSE DATA: press that opens the map; the card view fades to black
    bool from_info = false;     // back from it: CANCEL in the submenu goes straight to the card
    bool fade_to_battle = false;
    ParkingBattleRequest battle_req;

    // 3D camera state (10-frame interpolation on slot change, jump on area change/first view).
    int cam_slot = 0;
    int cam_prev_slot = 0;
    int64_t cam_move_at = -1;   // -1 = snapped to cam_slot
    static constexpr int64_t kCamMoveFrames = 10;

    void open_from_go_pass(int64_t first_L, int course_idx, const saveio::SaveData& save);
    void open_after_battle(int64_t first_L, int course_idx, int prev_area, const saveio::SaveData& save);
    int64_t cars_from = -1, cars_ready = -1;   // the ring covers the cars while the original reads them again
    void back_from_info(int64_t first_L);   // screen 4 -> submenu with the cursor on item 2
    void update(int64_t L, const saveio::SaveData& save, const RivalTable& rivals);
    Event tick(int64_t L, uint16_t edges, saveio::SaveData& save, const RivalTable& rivals);

    int current_rival(const saveio::SaveData& save) const { return parked_rival_at(save, area, slot); }
    int first_occupied_slot(const saveio::SaveData& save, int a) const;
    bool area_has_rival(const saveio::SaveData& save, int a) const { return first_occupied_slot(save, a) >= 0; }
    int64_t input_from() const;
    int64_t fade_exit_label() const { return fade_out_at >= 0 ? fade_out_at + kGoPassFadeLen + go_pass_black() : -1; }
    int a128(int64_t L) const;
    bool black(int64_t L) const { return fade_out_at >= 0 && L >= fade_out_at + kGoPassFadeLen; }

private:
    void raise_known(saveio::SaveData& save, int id) const;
    int step_slot(const saveio::SaveData& save, int dir) const;
    int step_submenu(int dir) const;
    void setup_submenu(const saveio::SaveData& save, const RivalTable& rivals, int id);
};

}  // namespace garage
