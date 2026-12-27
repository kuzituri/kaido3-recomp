#pragma once
// PRACTICE (screen 0x1A): course segment selection, submenu, and shift assist dialog.
// Spec: native/docs/scenes/practice.md.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "formats/save_data.h"
#include "scenes/course_info.h"
#include "scenes/home_art.h"
#include "scenes/info_text.h"
#include "scenes/load_waits.h"
#include "scenes/parking_state.h"
#include "scenes/test_run_art.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

namespace garage {

// Sequence lengths filled from the motion bank (TOC 19297).
struct PracticeSeqLens {
    int64_t gp_in = 0;            // 19537 seq 0x1D1 (GO PASS state 3)
    int64_t gp_out = 0;           // 19537 seq 0x1D2
    int64_t bg_in = 0;            // 19538 seq 0x1D3
    int64_t bar_in = 0;           // 19539 seq 0x1D5
    int64_t markers_in = 0;       // 19461 seq 0x1D6
    int64_t circ_bar_in = 0;      // 19540 seq 0x1D9
    int64_t circ_markers_in = 0;  // 19541 seq 0x1DA
    int64_t sub_in = 0;           // 19542 seq 0x1DD
    int64_t sub_out = 0;          // 19542 seq 0x1DE
    int64_t popup_in = 0;         // 19307 seq 0xA
    int64_t popup_out = 0;        // 19307 seq 0xB
    int64_t glide_left = 0;       // seq 0x14D
    int64_t glide_right = 0;      // seq 0x14E
};

// Marker x position in screen pixels (practice.md 2).
inline int practice_marker_x(int course, int point) {
    return (course >= kGoPassLongCount ? point * 9 : point) * 56 + 24;
}

struct PracticeState {
    enum class State { kStart = 0, kGoal = 1, kCircuit = 2, kSubmenu = 3, kShiftAssist = 4 };
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel, kBackToGoPass, kCourseData, kStartPractice };

    State state = State::kStart;  // +0xC0: 0 (course < 11) or 2 (circuits)
    int kind = 0;                 // +0xC1: 0 TA ATTACK, 1 CA ATTACK (from GO PASS +0x1F3)
    int start = 9;                // +0xC2: START point (0..9, circuits 0..1)
    int goal = 0;                 // +0xC3: GOAL point (0..9, circuits 0..1)
    int submenu = 0;              // +0xC4: 0 START PRACTICE, 1 COURSE DATA
    int assist = 1;               // +0xC5: 0 YES, 1 NO (YES when sys+0x21D40 == 1)
    int course = 0;               // +0x1F8
    int wanted_x = 0;             // +0x1F0
    int shown_x = 0;              // +0x1F4

    int64_t glide_at = -1;
    int glide_dir = 0;            // -1 left (0x14D), +1 right (0x14E)
    int glide_from_x = 0;
    int glide_pending_dir = 0;    // extra step in state 1 when GOAL lands on START

    std::array<State, 8> history{};
    int history_len = 0;

    int64_t frame_first = 0;
    int64_t first = 0;
    int64_t sub_first = 0;
    int64_t popup_first = 0;
    int64_t blink_origin = 0;
    int64_t exit_at = -1;
    State exit_to = State::kStart;
    int64_t fade_out_at = -1;
    int64_t info_at = -1;
    bool fade_to_go_pass = false;   // else the fade leads to the race

    void open(int64_t first_L, int course_idx, int practice_kind, const saveio::SaveData& save,
              const PracticeSeqLens& lens);
    void back_from_info(int64_t first_L, const PracticeSeqLens& lens);
    void update(int64_t L, const PracticeSeqLens& lens);
    Event tick(int64_t L, uint16_t edges, const saveio::SaveData& save, const PracticeSeqLens& lens);

    bool is_circuit() const { return course >= kGoPassLongCount; }
    bool gliding() const { return glide_at >= 0; }
    int active_point() const { return state == State::kGoal ? goal : start; }
    int64_t input_from(const PracticeSeqLens& lens) const;
    int64_t fade_exit_label() const { return fade_out_at >= 0 ? fade_out_at + kGoPassFadeLen + load_waits::frames(1, 1) : -1; }
    int a128(int64_t L) const;
    bool black(int64_t L) const { return fade_out_at >= 0 && L >= fade_out_at + kGoPassFadeLen; }

private:
    void push(State s);
    State pop();
    void begin_glide(int64_t L, int dir, int target_point);
    void sync_active_marker();
};

class PracticeArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    static void fill_lengths(const home::HomeArt& kit, PracticeSeqLens& out);

    void draw(const home::HomeArt& kit, int64_t L, const PracticeState& st,
              const CourseTable& table, const PracticeSeqLens& lens,
              const GpuTexture& fb, std::vector<GsDraw>& out) const;

private:
    static int64_t seq_len(const home::HomeArt& kit, int seq_id);
    static double glide_offset(const home::HomeArt& kit, int seq_id, int64_t t);
    static void draw_help(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t msg_id, bool dim_shortcuts);
    static void put_text(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, const TestRunArt::Boxes& boxes, uint32_t part, const InfoText::Glyphs& g);
    static void lights(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, int label_seq, int point_seq, int points, bool on, bool goal, int point, int64_t t);
};

}  // namespace garage
