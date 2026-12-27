#include "scenes/practice.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "formats/toc.h"
#include "input/pad_state.h"
#include "scenes/info_text.h"
#include "scenes/test_run_art.h"

namespace garage {
namespace {

// Packages for screen 0x1A (practice.md 2).
constexpr uint32_t kTocHeader = 19301;
constexpr uint32_t kTocHelp = 19241;
constexpr uint32_t kTocPopup = 19307;
constexpr uint32_t kTocPrBg = 19538;           // 13C background
constexpr uint32_t kTocPrBar = 19539;          // 13D course bar (< 11)
constexpr uint32_t kTocPrCircBar = 19540;      // 13E course bar (>= 11)
constexpr uint32_t kTocPrMarkers = 19461;      // 13F markers (< 11)
constexpr uint32_t kTocPrCircMarkers = 19541;  // 140 markers (>= 11)
constexpr uint32_t kTocPrSub = 19542;          // 141 submenu

constexpr uint32_t kLoadList[] = {
    kTocPrBg, kTocPrBar, kTocPrCircBar, kTocPrMarkers, kTocPrCircMarkers, kTocPrSub, kTocPopup,
};

// Sequences (practice.md 2).
constexpr int kSeqBlink = 0;
constexpr int kBlinkPeriod = 31;
constexpr int kSeqGpPracticeIn = 0x1D1, kSeqGpPracticeOut = 0x1D2;
constexpr int kSeqPrBgIn = 0x1D3, kSeqPrBgLoop = 0x1D4;
constexpr int kSeqPrBarIn = 0x1D5;
constexpr int kSeqPrMarkersIn = 0x1D6;
constexpr int kSeqPrActiveLabel = 0x1D7;
constexpr int kSeqPrButtons = 0x1D8;
constexpr int kSeqPrCircBarIn = 0x1D9;
constexpr int kSeqPrCircMarkersIn = 0x1DA;
constexpr int kSeqPrCircMarkersB = 0x1DB;
constexpr int kSeqPrCircMarkersC = 0x1DC;
constexpr int kSeqPrSubIn = 0x1DD, kSeqPrSubOut = 0x1DE;
constexpr int kSeqGlideLeft = 0x14D, kSeqGlideRight = 0x14E;
constexpr int kSeqPopupOpen = 0xA, kSeqPopupClose = 0xB;

constexpr int kPropX = 2, kPropAlpha = 15, kPropBank = 23;
constexpr int kHelpFont = 1, kLabelFont = 2;
constexpr int kHelpX = 24, kHelpY = 393;

// Messages (practice.md 2).
constexpr uint32_t kMsgHelpStart = 0x3C1;
constexpr uint32_t kMsgHelpGoal = 0x3C2;
constexpr uint32_t kMsgHelpSub0 = 0xBE1;
constexpr uint32_t kMsgHelpAssist = 0x32E;
constexpr uint32_t kMsgSubStart = 0xBDF;
constexpr uint32_t kMsgSubData = 0xBE0;
constexpr uint32_t kMsgYes = 0x2C7;
constexpr uint32_t kMsgNo = 0x2C8;
constexpr uint32_t kMsgAssistQ = 0x343;
constexpr uint32_t kMsgMetres = 0x326;

}  // namespace

// ------------------------------------------------------------------ PracticeState (screen 0x1A)
void PracticeState::open(int64_t first_L, int course_idx, int practice_kind,
                         const saveio::SaveData& save, const PracticeSeqLens& lens) {
    *this = PracticeState{};
    course = std::clamp(course_idx, 0, kGoPassCourseCount - 1);
    kind = std::clamp(practice_kind, 0, 1);
    if (is_circuit()) {
        state = State::kCircuit;
        start = 0;
        goal = 1;
    } else {
        state = State::kStart;
        start = 9;
        goal = 0;
    }
    assist = (save.usable() && save.u32(0x21D40) == 1) ? 0 : 1;  // +0xC5: 0 YES, 1 NO
    frame_first = first = first_L;
    sync_active_marker();
    blink_origin = input_from(lens);
}

void PracticeState::back_from_info(int64_t first_L, const PracticeSeqLens& lens) {
    info_at = -1;
    state = State::kSubmenu;
    submenu = 1;  // COURSE DATA
    frame_first = first = sub_first = first_L;
    blink_origin = input_from(lens);
}

void PracticeState::push(State s) {
    if (history_len < static_cast<int>(history.size())) history[static_cast<size_t>(history_len++)] = s;
}

PracticeState::State PracticeState::pop() {
    if (history_len > 0) return history[static_cast<size_t>(--history_len)];
    return is_circuit() ? State::kCircuit : State::kStart;
}

void PracticeState::sync_active_marker() {
    wanted_x = shown_x = practice_marker_x(course, active_point());
    glide_at = -1;
    glide_dir = 0;
    glide_pending_dir = 0;
}

void PracticeState::begin_glide(int64_t L, int dir, int target_point) {
    glide_from_x = shown_x;
    wanted_x = practice_marker_x(course, target_point);
    glide_dir = dir;
    glide_at = L;
}

int64_t PracticeState::input_from(const PracticeSeqLens& lens) const {
    switch (state) {
    case State::kGoal:
        return first + 1;
    case State::kStart:
        if (first != frame_first) return first + 1;
        return first + std::max({lens.bg_in, lens.bar_in, lens.markers_in});
    case State::kCircuit:
        if (first != frame_first) return first + 1;
        return first + std::max({lens.bg_in, lens.circ_bar_in, lens.circ_markers_in});
    case State::kSubmenu:
        return first + lens.sub_in;
    case State::kShiftAssist:
        return first + lens.popup_in;
    }
    return first;
}

int PracticeState::a128(int64_t L) const {
    if (info_at >= 0) return static_cast<int>(128 * std::clamp<int64_t>(L - info_at, 0, kGoPassFadeLen) / kGoPassFadeLen);
    if (fade_out_at >= 0) {
        const int64_t k = L - fade_out_at;
        if (k >= kGoPassFadeLen) return 128;
        if (k > 0) return static_cast<int>(128 * k / kGoPassFadeLen);
        return 0;
    }
    const int64_t c = L - frame_first + 1;
    if (c >= 1 && c < kGoPassFadeInLen - 1) return static_cast<int>(128 * (kGoPassFadeInLen - c) / kGoPassFadeInLen);
    return 0;
}

void PracticeState::update(int64_t L, const PracticeSeqLens& lens) {
    if (glide_at >= 0) {
        const int64_t len = (glide_dir < 0) ? lens.glide_left : lens.glide_right;
        if (L >= glide_at + len) {
            shown_x = wanted_x;
            glide_at = -1;
            glide_dir = 0;
            // State 1: GOAL stepped onto START -> step once more and glide again.
            if (glide_pending_dir != 0 && state == State::kGoal) {
                const int d2 = glide_pending_dir;
                glide_pending_dir = 0;
                const int next = std::clamp(goal + d2, 0, 9);
                if (next != goal) {
                    goal = next;
                    begin_glide(L, d2, goal);
                }
            }
        }
    }
    if (exit_at >= 0) {
        int64_t len = 0;
        if (state == State::kSubmenu) len = lens.sub_out;
        else if (state == State::kShiftAssist) len = lens.popup_out;
        if (L >= exit_at + len) {
            exit_at = -1;
            state = exit_to;
            first = L;
            if (state == State::kSubmenu) sub_first = L;
            if (state == State::kShiftAssist) popup_first = L;
            if (state == State::kStart || state == State::kGoal || state == State::kCircuit) sync_active_marker();
            blink_origin = input_from(lens);
        }
    }
}

PracticeState::Event PracticeState::tick(int64_t L, uint16_t edges,
                                         const saveio::SaveData& save, const PracticeSeqLens& lens) {
    update(L, lens);
    if (fade_out_at >= 0 || info_at >= 0 || exit_at >= 0 || gliding() || L < input_from(lens)) return Event::kNone;

    const bool left = (edges & pad::kLeft) != 0;
    const bool right = (edges & pad::kRight) != 0;
    const bool up = (edges & pad::kUp) != 0;
    const bool down = (edges & pad::kDown) != 0;
    const bool ok = (edges & pad::kCross) != 0;
    const bool cancel = (edges & pad::kTriangle) != 0;

    if (state == State::kStart) {
        if (left || right) {
            const int dir = right ? 1 : -1;
            const int next = start + dir;
            if (next < 0 || next > 9) return Event::kNone;
            start = next;
            begin_glide(L, dir, start);
            return Event::kMove;
        }
        if (ok) {
            push(State::kStart);
            state = State::kGoal;
            if (start == goal) goal = (start < 5) ? (start + 1) : (start - 1);
            first = L;
            sync_active_marker();
            blink_origin = input_from(lens);
            return Event::kOk;
        }
        if (cancel) {
            fade_out_at = L;
            fade_to_go_pass = true;
            return Event::kBackToGoPass;
        }
        return Event::kNone;
    }

    if (state == State::kGoal) {
        if (left || right) {
            const int dir = right ? 1 : -1;
            const int next = goal + dir;
            if (next < 0 || next > 9) return Event::kNone;
            goal = next;
            if (goal == start) {
                if (dir > 0) glide_pending_dir = (goal == 9) ? -1 : 1;
                else glide_pending_dir = (goal == 0) ? 1 : -1;
            }
            begin_glide(L, dir, goal);
            return Event::kMove;
        }
        if (ok) {
            if (start == goal) return Event::kNone;
            push(State::kGoal);
            state = State::kSubmenu;
            submenu = 0;
            first = sub_first = L;
            blink_origin = input_from(lens);
            return Event::kOk;
        }
        if (cancel) {
            state = pop();
            first = L;
            sync_active_marker();
            blink_origin = input_from(lens);
            return Event::kCancel;
        }
        return Event::kNone;
    }

    if (state == State::kCircuit) {
        if (left || right) {
            const int prev_start = start;
            start = 1 - start;
            goal = 1 - start;
            begin_glide(L, start > prev_start ? 1 : -1, start);
            return Event::kMove;
        }
        if (ok) {
            push(State::kCircuit);
            state = State::kSubmenu;
            submenu = 0;
            first = sub_first = L;
            blink_origin = input_from(lens);
            return Event::kOk;
        }
        if (cancel) {
            fade_out_at = L;
            fade_to_go_pass = true;
            return Event::kBackToGoPass;
        }
        return Event::kNone;
    }

    if (state == State::kSubmenu) {
        if (up || down) {
            submenu = 1 - submenu;
            blink_origin = L;
            return Event::kMove;
        }
        if (ok) {
            if (submenu == 1) {
                info_at = L;
                return Event::kCourseData;
            }
            push(State::kSubmenu);
            assist = (save.usable() && save.u32(0x21D40) == 1) ? 0 : 1;
            exit_at = L;
            exit_to = State::kShiftAssist;
            return Event::kOk;
        }
        if (cancel) {
            exit_at = L;
            exit_to = pop();
            return Event::kCancel;
        }
        return Event::kNone;
    }

    // State::kShiftAssist (0 YES, 1 NO)
    if (up || down) {
        assist = 1 - assist;
        blink_origin = L;
        return Event::kMove;
    }
    if (ok) {
        fade_out_at = L;
        fade_to_go_pass = false;
        return Event::kStartPractice;
    }
    if (cancel) {
        exit_at = L;
        exit_to = pop();
        return Event::kCancel;
    }
    return Event::kNone;
}

// ------------------------------------------------------------------ PracticeArt
int64_t PracticeArt::seq_len(const home::HomeArt& kit, int seq_id) {
    const auto it = kit.seqs_.find(seq_id);
    return it != kit.seqs_.end() ? static_cast<int64_t>(it->second.length) : 0;
}

double PracticeArt::glide_offset(const home::HomeArt& kit, int seq_id, int64_t t) {
    const auto it = kit.seqs_.find(seq_id);
    if (it == kit.seqs_.end() || it->second.tracks.empty()) return 0.0;
    const uint32_t obj = it->second.tracks[0].obj;
    return it->second.value(obj, kPropX, t, 0.0);
}

void PracticeArt::draw_help(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t msg_id, bool dim_shortcuts) {
    kit.help_panel(cx, msg_id ? home::HomeArt::HelpBar::kOpen : home::HomeArt::HelpBar::kClosed);
    if (dim_shortcuts) cx.ov[{kTocHelp, 0}][kPropBank] = 1;
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    if (!msg_id) return;
    int pen = kHelpX;
    for (uint32_t code : kit.msg(msg_id)) {
        kit.emit_glyph(cx, kit.cell_texture(kHelpFont, code, 0), pen, kHelpY, 128);
        pen += code < 130 ? 11 : 22;
    }
}

void PracticeArt::put_text(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid,
              const TestRunArt::Boxes& boxes, uint32_t part, const InfoText::Glyphs& g) {
    const auto it = boxes.find(part);
    if (it == boxes.end()) return;
    const home::HomeArt::Box b = kit.box(pkid, part);
    InfoText::put(kit, cx, pkid, part, it->second.first - b.x, it->second.second - b.y,
                  g, InfoText::font_of(kit, pkid, part));
}

bool PracticeArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : kLoadList) {
        if (kit.pk_.count(id) != 0) continue;
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "practice package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

void PracticeArt::fill_lengths(const home::HomeArt& kit, PracticeSeqLens& out) {
    out.gp_in = seq_len(kit, kSeqGpPracticeIn);
    out.gp_out = seq_len(kit, kSeqGpPracticeOut);
    out.bg_in = seq_len(kit, kSeqPrBgIn);
    out.bar_in = seq_len(kit, kSeqPrBarIn);
    out.markers_in = seq_len(kit, kSeqPrMarkersIn);
    out.circ_bar_in = seq_len(kit, kSeqPrCircBarIn);
    out.circ_markers_in = seq_len(kit, kSeqPrCircMarkersIn);
    out.sub_in = seq_len(kit, kSeqPrSubIn);
    out.sub_out = seq_len(kit, kSeqPrSubOut);
    out.popup_in = seq_len(kit, kSeqPopupOpen);
    out.popup_out = seq_len(kit, kSeqPopupClose);
    out.glide_left = seq_len(kit, kSeqGlideLeft);
    out.glide_right = seq_len(kit, kSeqGlideRight);
}

// The label (part 1 START, 4 GOAL) and the point under the active marker shine.
void PracticeArt::lights(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, int label_seq, int point_seq, int points, bool on, bool goal, int point,
                         int64_t t) {
    const auto shine = [&](int id) {
        const auto it = kit.seqs_.find(id);
        if (it == kit.seqs_.end() || it->second.tracks.empty()) return 1.0;
        return it->second.value(it->second.tracks[0].obj, kPropAlpha, std::max<int64_t>(t, 0) % (static_cast<int64_t>(it->second.length) + 1), 1.0);
    };
    cx.ov[{pkid, 1u}][kPropAlpha] = on && !goal ? shine(label_seq) : 0.0;
    cx.ov[{pkid, 4u}][kPropAlpha] = on && goal ? shine(label_seq) : 0.0;
    for (int i = 0; i < points; ++i) cx.ov[{pkid, 8u + static_cast<uint32_t>(i)}][kPropAlpha] = on && i == point && t >= 0 ? shine(point_seq) : 0.0;
}

void PracticeArt::draw(const home::HomeArt& kit, int64_t L, const PracticeState& st,
                       const CourseTable& table, const PracticeSeqLens& lens,
                       const GpuTexture& fb, std::vector<GsDraw>& out) const {
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.first = st.first;
    cx.fb = &fb;
    cx.out = &out;

    const int64_t fc = std::max<int64_t>(L - st.frame_first, 0);
    const bool circuit = st.is_circuit();

    // Background 19538 (0x1D3 in, 0x1D4 loop).
    kit.play_seq(cx, kTocPrBg, kSeqPrBgIn, fc, false);
    kit.play_seq(cx, kTocPrBg, kSeqPrBgLoop, fc, true);
    kit.walk(cx, kTocPrBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    const bool on_points = (st.state == PracticeState::State::kStart ||
                            st.state == PracticeState::State::kGoal ||
                            st.state == PracticeState::State::kCircuit);

    if (!circuit) {
        // Course bar 19539 (courses < 11).
        kit.play_seq(cx, kTocPrBar, kSeqPrBarIn, fc, false);
        const int lo = std::min(st.start, st.goal);
        const int hi = std::max(st.start, st.goal);
        for (uint32_t i = 0; i < 9; ++i) {
            cx.frame_ov[{kTocPrBar, i}] = static_cast<uint32_t>(st.course * 2 + 1);
            if (static_cast<int>(i) < lo || static_cast<int>(i) >= hi) cx.ov[{kTocPrBar, i}][kPropAlpha] = 0.0;
        }
        cx.frame_ov[{kTocPrBar, 10}] = static_cast<uint32_t>(st.course * 2);
        cx.frame_ov[{kTocPrBar, 14}] = static_cast<uint32_t>(st.course);

        // Profile shape (object 0xF): x ends (0x1C lo, 0x1D/0x1E hi) and heights (0x2C/0x2E lo, 0x2D hi).
        const double total_len = std::max(1, table.length(st.course, 0, 9));
        const double lo_ratio = static_cast<double>(table.length(st.course, 0, lo)) / total_len;
        const double hi_ratio = static_cast<double>(table.length(st.course, 0, hi)) / total_len;
        auto& vtx = cx.shape_vtx_ov[{kTocPrBar, 0xFu}];
        vtx[0x1C] = lo_ratio * 260.0 + 3.0;
        vtx[0x1D] = hi_ratio * 260.0 + 3.0;
        vtx[0x1E] = hi_ratio * 260.0 + 3.0;
        vtx[0x2C] = 63.0 - lo_ratio * 60.0;
        vtx[0x2D] = 63.0 - hi_ratio * 60.0;
        vtx[0x2E] = 63.0 - lo_ratio * 60.0;
        auto& whole = cx.shape_vtx_ov[{kTocPrBar, 0x10u}];   // the profile of the whole course
        whole[0x1C] = 3.0;
        whole[0x1D] = whole[0x1E] = 263.0;
        kit.walk(cx, kTocPrBar, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

        TestRunArt::Boxes bboxes;
        TestRunArt::collect_boxes(kit, kTocPrBar, -1, 0.0, 0.0, bboxes);
        const int interval_m = table.height(st.course, st.start, st.goal);
        const int length_m = table.length(st.course, st.start, st.goal);
        const bool entered = L >= st.frame_first + std::max({lens.bg_in, lens.bar_in, lens.markers_in});
        if (entered) put_text(kit, cx, kTocPrBar, bboxes, 11, InfoText::message(kit, kMsgMetres, {interval_m}));
        if (entered) put_text(kit, cx, kTocPrBar, bboxes, 12, InfoText::message(kit, kMsgMetres, {length_m}));

        // Markers 19461 (0x1D6 in; 0x1D7 active label 1 START / 4 GOAL; 0x1D8 buttons from object 0x1E).
        kit.play_seq(cx, kTocPrMarkers, kSeqPrMarkersIn, fc, false);
        double sx = static_cast<double>(practice_marker_x(st.course, st.start));
        double gx = static_cast<double>(practice_marker_x(st.course, st.goal));
        if (st.gliding()) {
            const int seq_id = st.glide_dir < 0 ? kSeqGlideLeft : kSeqGlideRight;
            const double off = glide_offset(kit, seq_id, L - st.glide_at);
            const double mx = static_cast<double>(st.glide_from_x) + off;
            if (st.state == PracticeState::State::kGoal) gx = mx;
            else sx = mx;
        }
        cx.ov[{kTocPrMarkers, 0x20u}][kPropX] = sx;
        cx.ov[{kTocPrMarkers, 0x21u}][kPropX] = gx;
        const bool on_goal = st.state == PracticeState::State::kGoal;
        lights(kit, cx, kTocPrMarkers, kSeqPrActiveLabel, kSeqPrButtons, 10, on_points && st.fade_out_at < 0 && L >= st.input_from(lens) - 1, on_goal,
               on_goal ? st.goal : st.start, L - st.blink_origin);
        kit.walk(cx, kTocPrMarkers, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    } else {
        // Circuits (>= 11): course bar 19540 (0x1D9) and markers 19541 (0x1DA..0x1DC).
        kit.play_seq(cx, kTocPrCircBar, kSeqPrCircBarIn, fc, false);
        kit.walk(cx, kTocPrCircBar, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

        kit.play_seq(cx, kTocPrCircMarkers, kSeqPrCircMarkersIn, fc, false);
        double sx = static_cast<double>(practice_marker_x(st.course, st.start));
        const double gx = static_cast<double>(practice_marker_x(st.course, st.goal));
        if (st.gliding()) {
            const int seq_id = st.glide_dir < 0 ? kSeqGlideLeft : kSeqGlideRight;
            sx = static_cast<double>(st.glide_from_x) + glide_offset(kit, seq_id, L - st.glide_at);
        }
        cx.ov[{kTocPrCircMarkers, 0x10u}][kPropX] = sx;
        cx.ov[{kTocPrCircMarkers, 0x11u}][kPropX] = gx;
        lights(kit, cx, kTocPrCircMarkers, kSeqPrCircMarkersB, kSeqPrCircMarkersC, 2, on_points && st.fade_out_at < 0 && L >= st.input_from(lens) - 1, false, st.start,
               L - st.blink_origin);
        kit.walk(cx, kTocPrCircMarkers, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    }

    // Submenu 19542 (state 3).
    if (st.state == PracticeState::State::kSubmenu) {
        const bool leaving = st.exit_at >= 0 || st.info_at >= 0;
        const int64_t t = leaving ? (L - (st.info_at >= 0 ? st.info_at : st.exit_at)) : std::max<int64_t>(L - st.sub_first, 0);
        const int seq_id = leaving ? kSeqPrSubOut : kSeqPrSubIn;
        kit.play_seq(cx, kTocPrSub, seq_id, t, false);
        const bool open = !leaving && st.state == PracticeState::State::kSubmenu && L >= st.input_from(lens);
        cx.ov[{kTocPrSub, 8u}][kPropAlpha] = 0.0;
        cx.ov[{kTocPrSub, 9u}][kPropAlpha] = 0.0;
        if (open) {
            const int64_t bk = std::max<int64_t>(L - st.blink_origin, 0) % kBlinkPeriod;
            cx.ov[{kTocPrSub, 8u + static_cast<uint32_t>(st.submenu)}][kPropAlpha] =
                kit.seqs_.at(kSeqBlink).value(0, kPropAlpha, bk, 1.0);
        }
        kit.walk(cx, kTocPrSub, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (open) {
            TestRunArt::Boxes sboxes;
            TestRunArt::collect_boxes(kit, kTocPrSub, -1, 0.0, 0.0, sboxes);
            TestRunArt::text_at(kit, cx, kTocPrSub, sboxes, 0, kMsgSubStart, kLabelFont);
            TestRunArt::text_at(kit, cx, kTocPrSub, sboxes, 1, kMsgSubData, kLabelFont);
        }
    }

    // Shift assist dialog 19307 (state 4).
    if (st.state == PracticeState::State::kShiftAssist) {
        const bool closing = st.exit_at >= 0;
        const int64_t pc = closing ? (L - st.exit_at) : std::max<int64_t>(L - st.popup_first, 0);
        kit.play_seq(cx, kTocPopup, closing ? kSeqPopupClose : kSeqPopupOpen, pc, false);
        const int64_t bk = std::max<int64_t>(L - st.blink_origin, 0) % kBlinkPeriod;
        const double gold = (closing || pc < lens.popup_in) ? 0.0
            : kit.seqs_.at(kSeqPopupOpen).value(38, kPropAlpha, pc, 1.0) * kit.seqs_.at(kSeqBlink).value(0, kPropAlpha, bk, 1.0);
        cx.ov[{kTocPopup, 8u}][kPropAlpha] = (st.assist == 0) ? gold : 0.0;  // 0 YES
        cx.ov[{kTocPopup, 9u}][kPropAlpha] = (st.assist == 1) ? gold : 0.0;  // 1 NO
        kit.walk(cx, kTocPopup, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (!closing && pc >= lens.popup_in) {
            TestRunArt::Boxes pboxes;
            TestRunArt::collect_boxes(kit, kTocPopup, -1, 0.0, 0.0, pboxes);
            TestRunArt::text_at(kit, cx, kTocPopup, pboxes, 0, kMsgYes, kLabelFont);
            TestRunArt::text_at(kit, cx, kTocPopup, pboxes, 1, kMsgNo, kLabelFont);
            TestRunArt::question(kit, cx, kTocPopup, pboxes, kMsgAssistQ);
        }
    }

    kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    kit.cp_text(cx);

    uint32_t help_msg = kMsgHelpStart;
    bool dim_select = true;
    switch (st.state) {
    case PracticeState::State::kStart:
    case PracticeState::State::kCircuit:
        help_msg = kMsgHelpStart;
        dim_select = false;
        break;
    case PracticeState::State::kGoal:
        help_msg = kMsgHelpGoal;
        dim_select = false;
        break;
    case PracticeState::State::kSubmenu:
        help_msg = kMsgHelpSub0 + static_cast<uint32_t>(st.submenu);
        dim_select = true;
        break;
    case PracticeState::State::kShiftAssist:
        help_msg = kMsgHelpAssist;
        dim_select = true;
        break;
    }
    draw_help(kit, cx, help_msg, dim_select);

    const int fade = st.a128(L);
    if (fade > 0) kit.emit_black(cx, fade);
}

}  // namespace garage
