#include "scenes/mode_select_scene.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "platform/log.h"
#include "ui/gs_draw.h"
#include "render/gs_batch.h"
#include "render/renderer.h"

namespace modesel {

float smoothstep01(float u) {
    u = std::clamp(u, 0.0f, 1.0f);
    return u * u * (3.0f - 2.0f * u);
}

// ---------------------------------------------------------------------------------------------
// ModeSelectState
// ---------------------------------------------------------------------------------------------

int ModeSelectState::next_enabled(int from, int dir) const {
    for (int i = 1; i < kEntryCount; ++i) {
        const int e = ((from + dir * i) % kEntryCount + kEntryCount) % kEntryCount;  // wraps both ways
        if (entry_enabled(e)) return e;
    }
    return from;
}

void ModeSelectState::move(int dir, StepResult& r) {
    const int next = next_enabled(cursor_, dir);
    if (next == cursor_) return;
    r.cursor_moved = true;
    r.old_cursor = cursor_;
    r.new_cursor = next;
    cursor_ = next;
    blink_origin_ = c_;  // the blink sequence restarts on every cursor move (doc section 5)
}

StepResult ModeSelectState::step(const PadFrame& pad) {
    ++c_;
    StepResult r;
    r.old_cursor = r.new_cursor = cursor_;
    const bool locked = input_locked();
    const uint16_t p = pad.pressed;

    // Left / Right: one step on the press edge, then auto-repeat while held. The held state is tracked
    // during the lock too, so a button held across the unlock does not fire on the unlock tick.
    const int dir_now = (p & pad::kRight) ? +1 : ((p & pad::kLeft) ? -1 : 0);
    if (dir_now != held_dir_) {
        held_dir_ = dir_now;
        hold_ticks_ = 0;
        if (dir_now != 0 && !locked) move(dir_now, r);
    } else if (dir_now != 0) {
        ++hold_ticks_;
        if (!locked && hold_ticks_ >= kRepeatDelay && (hold_ticks_ - kRepeatDelay) % kRepeatRate == 0) {
            move(dir_now, r);
        }
    }

    // OK = Cross or Circle (doc section 6), edge-triggered. Up / Down do nothing on this row.
    if (!locked && (pad.triggered & (pad::kCross | pad::kCircle)) != 0) {
        r.cross = true;
        r.target = entry_enabled(cursor_) ? kTargets[cursor_] : kTargetNone;
    }
    return r;
}

int ModeSelectState::fade_in_alpha() const {
    if (c_ < 0) return 128;
    if (c_ >= kFadeInSteps - 1) return 0;  // A = 0 from c = 19 (the value 6 at c = 19 is not drawn)
    return static_cast<int>(128 * (kFadeInSteps - c_) / kFadeInSteps);
}

float ModeSelectState::blink_alpha() const {
    if (!blink_started()) return 0.0f;
    const int64_t phase = (c_ - blink_origin_) % kBlinkPeriod;  // 0..30
    const float u = static_cast<float>(std::min<int64_t>(phase, kBlinkFrames)) / static_cast<float>(kBlinkFrames);
    return 1.0f - (1.0f - kBlinkLowAlpha) * smoothstep01(u);
}

// ---------------------------------------------------------------------------------------------
// ModeSelectScene
// ---------------------------------------------------------------------------------------------

void draw_black_overlay(SpriteBatch& batch, const GpuTexture& white, int alpha128, int screen_w, int screen_h) {
    if (alpha128 <= 0) return;
    // Blend is src-alpha / one-minus-src-alpha; with a black source this is dst * (1 - a) with a = A / 128,
    // the same result as the GS ALPHA 0x44 quad of the oracle (Cd' = Cd * (1 - A/128)).
    const float a = static_cast<float>(std::min(alpha128, 128)) / 128.0f;
    batch.draw(white, 0.0f, 0.0f, static_cast<float>(screen_w), static_cast<float>(screen_h),
               Color{0.0f, 0.0f, 0.0f, a}, false);
}

bool ModeSelectScene::load(Renderer& r, std::string& err) {
    if (!art_.load(r, *game_, err)) return false;
    if (!r.create_render_target(Renderer::kTargetW, Renderer::kTargetH, fb_, err)) return false;
    out_ = r.output_target();
    return true;
}

void ModeSelectScene::unload(Renderer& r) {
    art_.unload(r);
    r.release_texture(fb_);
}

void ModeSelectScene::tick() {
    const StepResult r = state_.step(pad());
    if (!ctor_seen_ && state_.c() == 0) {
        ctor_seen_ = true;
        timeline_.L0 = static_cast<int64_t>(clock_) + kLabelOfTick;  // label of c = 0 (= C + 1 in vsync terms)
    }
    if (r.cursor_moved) {
        timeline_.moves.push_back(Move{static_cast<int64_t>(clock_) + kLabelOfTick, r.old_cursor, r.new_cursor});
    }
    if (!log_) return;
    const unsigned long long tick = clock_;
    if (state_.c() == kInputUnlock) log_info("mode-select: input unlocked tick=%llu (c=%d)", tick, kInputUnlock);
    if (state_.c() == kBlinkStart) log_info("mode-select: blink started tick=%llu (c=%d)", tick, kBlinkStart);
    if (r.cursor_moved) {
        log_info("mode-select: cursor tick=%llu c=%lld %d -> %d label=0x%X", tick,
                 static_cast<long long>(state_.c()), r.old_cursor, r.new_cursor,
                 static_cast<unsigned>(state_.label_message()));
    }
    if (r.cross) {
        if (r.target == kTargetSubmenu) {
            log_info("mode-select: cross tick=%llu cursor=%d -> sub menu (not modelled, no scene change)", tick,
                     state_.cursor());
        } else if (r.target == kTargetNone) {
            log_info("mode-select: cross tick=%llu cursor=%d not usable (no scene change)", tick, state_.cursor());
        } else {
            log_info("mode-select: cross tick=%llu cursor=%d -> target screen 0x%X (logged, no scene change)", tick,
                     state_.cursor(), static_cast<unsigned>(r.target));
        }
    }
}

void ModeSelectScene::draw_gs(GsBatch& gs, uint64_t frame) {
    // Frame F shows the reference label F - kDisplayLag + kLabelOfTick (candidate of oracle frame F: V = F + 10,
    // label V + 1, parity F & 1). Progressive: one state per frame, rendered into fb_ and copied 1:1 to the output.
    std::vector<GsDraw> list;
    GsDraw clear;
    clear.clear = true;
    clear.target = &fb_;
    list.push_back(clear);
    if (ctor_seen_) {
        const int64_t L = static_cast<int64_t>(frame) - kDisplayLag + kLabelOfTick;
        art_.label_draws(L, static_cast<int>(frame & 1u), timeline_, fb_, list);
    }
    for (const GsDraw& d : list) emit_draw(d, gs);

    // present: fb_ (640x448, pixel centres at +0.5) -> output, opaque copy of the texel (shader flag 32)
    const float W = static_cast<float>(Renderer::kTargetW), H = static_cast<float>(Renderer::kTargetH);
    const GsVertex t1[3] = {{0, 0, 0, 0, 128, 128, 128, 128, 32}, {W, 0, 1, 0, 128, 128, 128, 128, 32},
                            {0, H, 0, 1, 128, 128, 128, 128, 32}};
    const GsVertex t2[3] = {{W, 0, 1, 0, 128, 128, 128, 128, 32}, {0, H, 0, 1, 128, 128, 128, 128, 32},
                            {W, H, 1, 1, 128, 128, 128, 128, 32}};
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t1);
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t2);
}

// ---------------------------------------------------------------------------------------------
// Self-test
// ---------------------------------------------------------------------------------------------

namespace {

// Feeds pad masks to a state machine, one tick per call, and remembers the last cross target.
struct Harness {
    explicit Harness(bool second_pad) : state(second_pad) {}
    ModeSelectState state;
    PadTracker tracker;
    uint64_t tick = 0;
    int last_target = kTargetNone;
    bool saw_cross = false;

    void feed(uint16_t mask, int ticks) {
        for (int i = 0; i < ticks; ++i) {
            const StepResult r = state.step(tracker.advance(tick++, mask));
            if (r.cross) {
                saw_cross = true;
                last_target = r.target;
            }
        }
    }
    // A button press as the script delivers it: held for 9 ticks (150 ms), then released for 1 tick.
    void tap(uint16_t mask) {
        feed(mask, 9);
        feed(0, 1);
    }
};

}  // namespace

bool run_mode_select_selftest() {
    int fails = 0;
    auto check = [&](bool ok, const char* what) {
        log_info("selftest: %s %s", ok ? "PASS" : "FAIL", what);
        if (!ok) ++fails;
    };

    // Timing and fade curves.
    check(skip_fade_alpha(0) == 0 && skip_fade_alpha(1) == 4 && skip_fade_alpha(2) == 9 &&
              skip_fade_alpha(7) == 30 && skip_fade_alpha(16) == 68 && skip_fade_alpha(21) == 90 &&
              skip_fade_alpha(30) == 128,
          "skip fade alpha round(128*k/30) at k = 0,1,2,7,16,21,30");
    {
        ModeSelectState s;
        bool ok = true;
        ok = ok && s.fade_in_alpha() == 128;  // before the first step (c = -1) the overlay is fully black
        PadFrame idle;
        s.step(idle);
        ok = ok && s.fade_in_alpha() == 128;  // c = 0
        s.step(idle);
        ok = ok && s.fade_in_alpha() == 121;  // c = 1
        for (int c = 2; c <= 18; ++c) s.step(idle);
        ok = ok && s.fade_in_alpha() == 12;   // c = 18
        s.step(idle);
        ok = ok && s.fade_in_alpha() == 0;    // c = 19
        check(ok, "select fade-in overlay A(c) = int(128*(20-c)/20), 0 from c = 19");
    }

    // Lock: presses during c in [0, 61] are ignored (a Right and a Left tap inside the lock).
    {
        Harness h(false);
        h.tap(pad::kRight);   // c = 0..9
        h.feed(0, 10);        // c = 10..19
        h.tap(pad::kLeft);    // c = 20..29
        h.feed(0, 32);        // c = 30..61
        check(h.state.cursor() == 0, "presses during the input lock (c 0..61) do not move the cursor");
        check(h.state.c() == 61, "lock test ends at c = 61 (last locked tick)");

        // Unlock: c = 62 is the first tick that accepts input.
        h.feed(0, 1);
        check(!h.state.input_locked() && h.state.c() == 62, "input unlocked at c = 62");
    }

    // Cursor sequence: rights x6, lefts x2 from 0 must give 0,1,2,4,5,0,1,0,5 (entry 3 is skipped).
    {
        Harness h(false);
        h.feed(0, 62);  // c = 0..61 (lock); the test sequence starts at c = 62
        const int expect[] = {1, 2, 4, 5, 0, 1, 0, 5};
        const uint16_t dirs[] = {pad::kRight, pad::kRight, pad::kRight, pad::kRight, pad::kRight, pad::kRight,
                                 pad::kLeft, pad::kLeft};
        std::string seq = "0";
        bool ok = true;
        for (int i = 0; i < 8; ++i) {
            h.tap(dirs[i]);
            seq += "," + std::to_string(h.state.cursor());
            ok = ok && h.state.cursor() == expect[i];
        }
        log_info("selftest: cursor sequence 0,%s", seq.c_str() + 2);
        check(ok, "cursor sequence after rights x6 and lefts x2 = 0,1,2,4,5,0,1,0,5");
    }

    // Up and Down do nothing on the icon row.
    {
        Harness h(false);
        h.feed(0, 62);
        h.tap(pad::kRight);  // cursor 1
        h.tap(pad::kRight);  // cursor 2
        const int before = h.state.cursor();
        h.tap(pad::kUp);
        h.tap(pad::kUp);
        h.tap(pad::kDown);
        check(h.state.cursor() == before, "Up / Down do not move the cursor");
    }

    // Auto-repeat (GUESS numbers): a Right hold of 40 ticks moves on the press, at hold 20, 29 and 38.
    {
        Harness h(false);
        h.feed(0, 62);
        h.tap(pad::kRight);
        h.tap(pad::kRight);
        h.tap(pad::kRight);
        h.tap(pad::kRight);
        h.tap(pad::kRight);  // 0 -> 1 -> 2 -> 4 -> 5 -> 0 (cursor 0)
        h.feed(pad::kRight, 40);
        h.feed(0, 1);
        // Press at hold 0 (0 -> 1), repeats at hold 20, 29, 38 (1 -> 2 -> 4 -> 5).
        check(h.state.cursor() == 5, "Right hold of 40 ticks repeats at hold 20, 29, 38 (GUESS numbers)");
    }

    // Cross: target ids of the doc table; entry 0 opens a sub menu (not modelled).
    {
        Harness h(false);
        h.feed(0, 62);
        h.tap(pad::kCross);  // entry 0: sub menu
        const bool sub = h.saw_cross && h.last_target == kTargetSubmenu;
        h.tap(pad::kRight);  // entry 1
        h.saw_cross = false;
        h.tap(pad::kCross);
        check(sub && h.saw_cross && h.last_target == 0x1E, "Cross: entry 0 -> sub menu, entry 1 -> target 0x1E");
    }

    // Second pad connected: VS (3) becomes reachable, so Right x3 from 0 lands on 3.
    {
        Harness h(true);
        h.feed(0, 62);
        h.tap(pad::kRight);
        h.tap(pad::kRight);
        h.tap(pad::kRight);
        check(h.state.cursor() == 3, "second pad connected: VS entry is reachable");
    }

    // Blink: not started before c = 61, 1.0 at c = 61, 0.3 at phase 30, 1.0 again at the period wrap.
    {
        ModeSelectState s;
        PadFrame idle;
        for (int c = 0; c < 61; ++c) s.step(idle);
        bool ok = s.blink_alpha() == 0.0f;
        s.step(idle);  // c = 61
        ok = ok && std::abs(s.blink_alpha() - 1.0f) < 1e-6f;
        for (int c = 62; c <= 91; ++c) s.step(idle);  // c = 91: phase 30
        ok = ok && std::abs(s.blink_alpha() - kBlinkLowAlpha) < 1e-6f;
        s.step(idle);                                 // c = 92: wrap
        ok = ok && std::abs(s.blink_alpha() - 1.0f) < 1e-6f;
        check(ok, "blink: 0 before c = 61, 1.0 at 61, 0.3 at phase 30 (c = 91), 1.0 at the wrap (c = 92)");
    }

    log_info("selftest: %s (%d failure%s)", fails == 0 ? "PASS" : "FAIL", fails, fails == 1 ? "" : "s");
    return fails == 0;
}

}  // namespace modesel
