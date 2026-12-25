#include "scenes/home_scene.h"

#include <vector>

#include "audio/sound_system.h"
#include "input/pad_state.h"
#include "platform/log.h"
#include "scenes/mode_select_scene.h"
#include "scenes/shop_art.h"
#include "ui/gs_draw.h"

namespace home {

bool HomeScene::load(Renderer& r, std::string& err) {
    if (!art_.load(r, *game_, save_, err)) return false;
    if (!shop::ShopArt::load(art_, *game_, err)) return false;
    shop::ShopArt::fill_lengths(art_, shop_lens_);
    end_game_.reset(shop_lens_.ask_in, shop_lens_.ask_out);
    if (!r.create_render_target(Renderer::kTargetW, Renderer::kTargetH, fb_, err)) return false;
    out_ = r.output_target();
    return true;
}

void HomeScene::unload(Renderer& r) {
    art_.unload(r);
    r.release_texture(fb_);
}

void HomeScene::start(int64_t first_label, int cursor) {
    started_ = true;
    unlock_logged_ = false;
    first_ = first_label;
    tl_.reset(first_label, art_.eight_icons(), cursor);  // CONTINUE: the cursor starts on GARAGE (item 0)
    end_game_.reset(shop_lens_.ask_in, shop_lens_.ask_out);
    end_game_log_ = {};
    end_game_log_.keep(first_label - 1, end_game_);
    if (log_) log_info("home: start, first draw label %lld", static_cast<long long>(first_label));
}

void HomeScene::tick() {
    if (!started_) return;
    const int64_t L = static_cast<int64_t>(clock_) + modesel::kLabelOfTick;
    if (shop_open_) {
        using Event = shop::Shop::Event;
        shop_.update(L, save_.get(), shop_lens_);
        const Event e = shop_.tick(L, pad().triggered, save_.get(), shop_lens_);
        shop_log_.keep(L, shop_);
        if (e == Event::kMove) audio::sound().cue(audio::kCueMove);
        else if (e == Event::kBlocked) audio::sound().cue(audio::kCueBlocked);
        else if (e == Event::kOk) audio::sound().cue(audio::kCueOk);
        else if (e == Event::kCancel || e == Event::kLeave) audio::sound().cue(audio::kCueCancel);
        const int64_t ex = shop_.exit_label();
        if (ex >= 0 && L >= ex) {
            shop_open_ = false;
            shop_returning_ = true;
            start(ex, 1);   // return to HOME with cursor on icon 1 (MYSTERIOUS SHOP)
            if (log_) log_info("home: shop exit -> HOME tick=%llu (label %lld)", static_cast<unsigned long long>(clock_),
                               static_cast<long long>(ex));
        }
        return;
    }
    if (end_game_.active()) {
        if (end_game_.update(L)) {
            tl_.reset_blink(L);  // Q1 NO: the light of END GAME starts again from its beginning
            if (log_) log_info("home: END GAME popup closed tick=%llu (label %lld)",
                               static_cast<unsigned long long>(clock_), static_cast<long long>(L));
        } else {
            const EndGamePopup::Event e = end_game_.tick(L, pad().triggered);
            if (e == EndGamePopup::Event::kMove) audio::sound().cue(audio::kCueMove);
            else if (e == EndGamePopup::Event::kBlocked) audio::sound().cue(audio::kCueBlocked);
            else if (e == EndGamePopup::Event::kOk) audio::sound().cue(audio::kCueOk);
            else if (e == EndGamePopup::Event::kCancel) audio::sound().cue(audio::kCueCancel);
            if (log_ && e != EndGamePopup::Event::kNone) {
                if (e == EndGamePopup::Event::kBlocked) {
                    log_info("home: END GAME Q2 YES blocked (saving is not built) tick=%llu (label %lld)",
                             static_cast<unsigned long long>(clock_), static_cast<long long>(L));
                } else if (end_game_.leave_at >= 0) {
                    log_info("home: END GAME Q2 NO tick=%llu (label %lld): fade to mode select at %lld",
                             static_cast<unsigned long long>(clock_), static_cast<long long>(L),
                             static_cast<long long>(end_game_.exit_label()));
                }
            }
        }
        end_game_log_.keep(L, end_game_);
        return;
    }
    if (!unlock_logged_ && input_open(L)) {
        unlock_logged_ = true;
        if (log_) log_info("home: input unlocked tick=%llu (label %lld)", static_cast<unsigned long long>(clock_),
                           static_cast<long long>(L));
    }
    // Edge presses (home.md 10.3 / 10.6): LEFT / RIGHT move the cursor, CANCEL jumps to END GAME, OK on GARAGE starts
    // the fade. UP / DOWN are no-ops in HOME. The press label is L (= V + 1 of the press vsync V).
    const PadFrame in = pad();
    struct Button {
        uint16_t bit;
        HomeTimeline::Cmd cmd;
        const char* name;
    };
    static const Button kButtons[] = {{pad::kLeft, HomeTimeline::Cmd::kLeft, "left"},
                                      {pad::kRight, HomeTimeline::Cmd::kRight, "right"},
                                      {pad::kTriangle, HomeTimeline::Cmd::kCancel, "cancel"},
                                      {pad::kCross, HomeTimeline::Cmd::kOk, "ok"}};
    for (const Button& b : kButtons) {
        if ((in.triggered & b.bit) == 0) continue;
        if (b.cmd == HomeTimeline::Cmd::kOk && tl_.end_game() && input_open(L) && !tl_.fading()) {
            end_game_.open(L);
            audio::sound().cue(audio::kCueOk);
            if (log_) log_info("home: END GAME Q1 open tick=%llu (label %lld)",
                               static_cast<unsigned long long>(clock_), static_cast<long long>(L));
            break;
        }
        const int before = tl_.cursor();
        const bool changed = tl_.press(L, b.cmd);
        if (changed) audio::sound().cue(b.cmd == HomeTimeline::Cmd::kOk ? audio::kCueOk : b.cmd == HomeTimeline::Cmd::kCancel ? audio::kCueCancel : audio::kCueMove);
        if (log_ && L >= first_ + kInputUnlockC + 1) {
            if (changed && tl_.fading()) {
                log_info("home: OK on item %d tick=%llu (label %lld): fade-out k = 0 at label %lld, its screen at %lld", tl_.cursor(),
                         static_cast<unsigned long long>(clock_), static_cast<long long>(L), static_cast<long long>(L),
                         static_cast<long long>(tl_.next_label()));
            } else if (changed) {
                log_info("home: %s tick=%llu (label %lld): cursor %d -> %d", b.name, static_cast<unsigned long long>(clock_),
                         static_cast<long long>(L), before, tl_.cursor());
            } else {
                log_info("home: %s tick=%llu (label %lld): no change (cursor %d)", b.name,
                         static_cast<unsigned long long>(clock_), static_cast<long long>(L), before);
            }
        }
    }
    end_game_log_.keep(L, end_game_);
    if (tl_.shop()) {
        const int64_t sl = tl_.next_label();
        if (sl >= 0 && L >= sl) {
            shop_open_ = true;
            shop_returning_ = false;
            shop_.open(sl, save_.get(), shop_lens_);
            shop_log_ = {};
            shop_log_.keep(sl - 1, shop_);
            if (log_) log_info("home: MYSTERIOUS SHOP open tick=%llu (first draw label %lld)",
                               static_cast<unsigned long long>(clock_), static_cast<long long>(sl));
        }
    }
}

void HomeScene::draw_gs(GsBatch& gs, uint64_t frame) {
    // Frame F shows the reference label F - kDisplayLag + kLabelOfTick (progressive, one state per frame).
    std::vector<GsDraw> list;
    GsDraw clear;
    clear.clear = true;
    clear.target = &fb_;
    list.push_back(clear);
    if (started_) {
        const int64_t L = static_cast<int64_t>(frame) - modesel::kDisplayLag + modesel::kLabelOfTick;
        if ((shop_open_ && L >= shop_.first) || (shop_returning_ && L < first_)) {
            shop::ShopArt::draw(art_, L, shop_log_.at(L), shop_lens_, fb_, list);
        } else {
            if (shop_returning_ && L >= first_) shop_returning_ = false;
            art_.label_draws(L, first_, tl_.state(L), fb_, list, &end_game_log_.at(L));
        }
    }
    for (const GsDraw& d : list) emit_draw(d, gs);

    // present: fb_ (640x448) -> output, opaque copy of the texel (shader flag 32), as the select screen
    const float W = static_cast<float>(Renderer::kTargetW), H = static_cast<float>(Renderer::kTargetH);
    const GsVertex t1[3] = {{0, 0, 0, 0, 128, 128, 128, 128, 32}, {W, 0, 1, 0, 128, 128, 128, 128, 32},
                            {0, H, 0, 1, 128, 128, 128, 128, 32}};
    const GsVertex t2[3] = {{W, 0, 1, 0, 128, 128, 128, 128, 32}, {0, H, 0, 1, 128, 128, 128, 128, 32},
                            {W, H, 1, 1, 128, 128, 128, 128, 32}};
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t1);
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t2);
}

}  // namespace home
