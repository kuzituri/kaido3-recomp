#pragma once
// Game-mode select screen (screen 15): logic scaffold. Spec: native/docs/scenes/mode_select.md.
// Only the logic is final: the cursor state machine, the input lock, the blink and the fade curves.
// The drawing is a PLACEHOLDER (TODO: replaced once the Python reference fixes the draw list).
//
// Time is in logic ticks (1 tick = 1 oracle vsync, treated as equal for now). Every offset the
// scaffold uses is a named constant in this header (namespace modesel) so it can be tuned against the
// oracle in one place.
#include <cstdint>
#include <string>

#include "input/pad_state.h"
#include "render/sprite_batch.h"
#include "scenes/mode_select_art.h"
#include "scenes/mode_select_submenu.h"
#include "scenes/scene.h"

namespace modesel {

// --- Movie -> select timeline, counted from the skip tick P (doc section 1; title / opening runs) ---
constexpr int kSkipFadeSteps = 30;        // fade k = 0..30; black from k = 30 on
// Clock relation of the reference run (mode_select.md 13-15, compose_modesel.py): the pad of tick T is read at game
// vsync V = T + 16 (the Start press at tick 7904 is read at P = 7920), while oracle frame F shows vsync V = F + 10.
// The frame drawn at tick F therefore shows the logic state of tick F - kDisplayLag. Every event below is counted
// on the input clock (tick); the drawn state is looked up kDisplayLag ticks earlier.
constexpr int kInputVsyncOffset = 16;
constexpr int kFrameVsyncOffset = 10;
constexpr int kDisplayLag = kInputVsyncOffset - kFrameVsyncOffset;  // 6
// Move / label clock: the reference label L of a pad tick T is L = T + 17 (V + 1, compose_modesel: candidate(V) draws
// label V + 1). The label of the select screen's c = 0 is L0 = C + 1.
constexpr int kLabelOfTick = kInputVsyncOffset + 1;
constexpr int kRequestDelayTitle = 67;    // P+67: screen request 0xF (title)
constexpr int kRequestDelayOpening = 85;  // P+85: screen request 0xF (opening)
constexpr int kCtorDelayTitle = 91;       // C = P+91: select screen constructor (title)
constexpr int kCtorDelayOpening = 109;    // C = P+109 (opening)

// --- Select screen, counted from its constructor tick C (c = 0 at C) ---
constexpr int kFadeInSteps = 20;          // black overlay A = int(128*(20-c)/20), 0 from c = 19
constexpr int kInputUnlock = 62;          // pad ignored for c in [0, 61]
constexpr int kBlinkStart = 61;           // blink sequence 0 starts at c = 61
constexpr int kBlinkPeriod = 31;          // loop period of the blink (30 frames + 1)
constexpr int kBlinkFrames = 30;          // alpha ramp length: 1.0 at phase 0 -> 0.3 at phase 30
constexpr float kBlinkLowAlpha = 0.3f;

// Auto-repeat of Left / Right while held (GUESS: the doc measured one pulse for a 9-tick hold and
// found no repeat inside it; the 20 / 9 numbers are the values the lead gave, not measured).
constexpr int kRepeatDelay = 20;
constexpr int kRepeatRate = 9;

// --- Cursor ---
constexpr int kEntryCount = 6;  // 0 CONQUEST MODE, 1 RECORD CHALLENGE, 2 RECORD TOUR, 3 VS BATTLE,
                                // 4 REPLAY THEATER, 5 GAME OPTION
constexpr int kVsEntry = 3;
constexpr int kOptionEntry = 5;
constexpr int kReplayEntry = 4;
constexpr int kRecordEntry = 1;
constexpr int kVersusEntry = 3;
constexpr int kTourEntry = 2;
constexpr uint32_t kEnableMaskOnePad = 0x37;  // bits 0,1,2,4,5 (VS = bit 3 clear: one pad connected)
constexpr uint32_t kVsEnableBit = 0x08;       // set when a second pad is connected
constexpr int kLabelMessageBase = 0xA1D;      // label message id = base + cursor (2589 = "CONQUEST MODE")
constexpr int kTargetSubmenu = -2;            // entries 0 and 2 open a sub menu on the first cross (not modelled)
constexpr int kTargetNone = -1;               // entry not usable (VS on one pad)
// Target screen id of a cross on entry i (doc section 6). Entries 0 and 2 are kTargetSubmenu.
constexpr int kTargets[kEntryCount] = {kTargetSubmenu, 0x1E, kTargetSubmenu, 0x2F, 0x23, 0x16};

// Fade alpha of the black overlay used by the skip fade: round(128*k/30), k clamped to 0..30.
constexpr int skip_fade_alpha(int k) {
    if (k <= 0) return 0;
    if (k >= kSkipFadeSteps) return 128;
    return (256 * k + kSkipFadeSteps) / (2 * kSkipFadeSteps);  // round half up of 128*k/30
}

// Smoothstep used by the blink ramp.
float smoothstep01(float u);

// Result of one step of the state machine.
struct StepResult {
    bool cursor_moved = false;
    int old_cursor = 0;
    int new_cursor = 0;
    bool cross = false;   // OK (Cross or Circle) was pressed on an enabled entry
    int target = kTargetNone;  // target screen id for `cross` (kTargetSubmenu / kTargetNone when not a screen)
};

// Pure logic of the select screen: feed one PadFrame per tick, read the state back.
class ModeSelectState {
public:
    explicit ModeSelectState(bool second_pad_connected = false, int start_cursor = 0)
        : cursor_(start_cursor), second_pad_(second_pad_connected) {}

    // One logic tick. The first call is c = 0 (the constructor tick).
    StepResult step(const PadFrame& pad);

    int64_t c() const { return c_; }  // tick index of the last step (-1 before the first step)
    int cursor() const { return cursor_; }
    uint32_t enable_mask() const { return second_pad_ ? (kEnableMaskOnePad | kVsEnableBit) : kEnableMaskOnePad; }
    bool entry_enabled(int i) const { return ((enable_mask() >> i) & 1u) != 0; }
    bool input_locked() const { return c_ < kInputUnlock; }
    int fade_in_alpha() const;   // black overlay alpha 0..128 at the current c
    bool blink_started() const { return c_ >= blink_origin_; }
    float blink_alpha() const;   // 0 before the blink has started
    int label_message() const { return kLabelMessageBase + cursor_; }
    void set_second_pad(bool connected) { second_pad_ = connected; }

private:
    int next_enabled(int from, int dir) const;
    void move(int dir, StepResult& r);

    int64_t c_ = -1;
    int cursor_ = 0;
    bool second_pad_ = false;
    int64_t blink_origin_ = kBlinkStart;  // tick the blink sequence (re)started at
    int held_dir_ = 0;                    // -1 left, +1 right, 0 none (level state for auto-repeat)
    int64_t hold_ticks_ = 0;              // ticks the held direction has been down
};

// The select screen as a Scene. The picture is the GS draw list of the reference label (mode_select_art.h), drawn
// by draw_gs() into a 640x448 frame target and presented 1:1 into the output.
class ModeSelectScene : public Scene {
public:
    ModeSelectScene(bool log_events, const IFileSource& game) : log_(log_events), game_(&game) {}

    bool load(Renderer& r, std::string& err) override;
    void unload(Renderer& r) override;
    void tick() override;
    void draw(SpriteBatch& batch) override { (void)batch; }  // the picture is drawn by draw_gs()
    void draw_gs(GsBatch& gs) override { (void)gs; }         // see draw_gs(gs, frame)

    // Clock of the tick being run (the input clock: the pad tick). Called before tick().
    void set_clock(uint64_t t) { clock_ = t; }
    // GS draws of the frame `frame` (the presented frame index = tick index): shows the state of tick
    // frame - kDisplayLag, see the clock notes above.
    void draw_gs(GsBatch& gs, uint64_t frame);

    const ModeSelectState& state() const { return state_; }
    const SubmenuState& submenu() const { return sub_; }
    int64_t next_label() const;     // first label of OPTION or REPLAY THEATER (-1 = none)
    bool to_replays() const { return to_replays_; }
    bool to_record() const { return to_record_; }
    bool to_versus() const { return to_versus_; }
    void set_net(bool connected) { net_ = connected; }     // two PCs are connected: VS has a picture of its own
    bool idle() const { return option_press_ < 0 && sub_.state() == 0 && !state_.input_locked(); }
    void set_tour_open(bool open) { tour_open_ = open; }   // CONTINUE of RECORD TOUR
    void reopen(int64_t first_label, int cursor);

private:
    ModeSelectState state_;
    bool log_;
    const IFileSource* game_;
    ModeSelectArt art_;
    SubmenuState sub_;  // CONQUEST MODE sub menu (entry 0): open / static / cancel / select + fade-out
    Timeline timeline_;
    uint64_t clock_ = 0;
    bool ctor_seen_ = false;
    int64_t option_press_ = -1;   // of OPTION or REPLAY THEATER
    bool to_replays_ = false;
    bool to_record_ = false;
    bool to_versus_ = false;
    bool tour_open_ = false;
    bool net_ = false;
    GpuTexture fb_;   // 640x448 frame target of the label draws
    GpuTexture out_;  // the output frame
};

// Black overlay quad with the GS-style alpha of the fade: out = dst * (1 - a / 128) (black source).
// `alpha128` in 0..128 (128 = fully black). `white` is any 1x1 white texture.
void draw_black_overlay(SpriteBatch& batch, const GpuTexture& white, int alpha128, int screen_w, int screen_h);

// Self-test of the state machine (kaido_native --selftest-mode-select). Prints its checks; true = all passed.
bool run_mode_select_selftest();

}  // namespace modesel
