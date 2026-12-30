#include "scenes/home_scene.h"

#include <chrono>
#include <vector>

#include "audio/sound_system.h"
#include "game/day_advance.h"
#include "game/new_game.h"
#include "input/pad_state.h"
#include "platform/log.h"
#include "scenes/mode_select_scene.h"
#include "scenes/shop_art.h"
#include "ui/gs_draw.h"

namespace home {

constexpr int kCueNews = 0x15;   // FUN_0020CFD0(7)

bool HomeScene::load(Renderer& r, std::string& err) {
    if (!art_.load(r, *game_, save_, err)) return false;
    if (!shop::ShopArt::load(art_, *game_, err)) return false;
    if (!tieup::TieUpArt::load(art_, *game_, err)) return false;
    if (!dayres::DayResultArt::load(art_, *game_, err)) return false;
    if (!evpopup::EventPopupArt::load(art_, *game_, err)) return false;
    if (!homenews::NewsArt::load(art_, *game_, err)) return false;
    r_ = &r;
    shop::ShopArt::fill_lengths(art_, shop_lens_);
    tieup::TieUpArt::fill_lengths(art_, tieup_.lens);
    dayres::DayResultArt::fill_lengths(art_, result_lens_);
    evpopup::EventPopupArt::fill_lengths(art_, ev_lens_);
    end_game_.reset(shop_lens_.ask_in, shop_lens_.ask_out);
    if (!r.create_render_target(Renderer::kTargetW, Renderer::kTargetH, fb_, err)) return false;
    out_ = r.output_target();
    return true;
}

void HomeScene::ensure_rng(int64_t L) {
    if (rng_seeded_) return;
    rng_seeded_ = true;
    rng_ = fixed_step_ ? static_cast<uint32_t>(L)
                       : static_cast<uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count());
    if (rng_ == 0) rng_ = 1u;
}

void HomeScene::unload(Renderer& r) {
    tieup_art_.close_battle_car(r);
    news_art_.close(r);
    art_.unload(r);
    r.release_texture(fb_);
}

bool HomeScene::open_news(int64_t first_label) {
    ensure_rng(first_label);
    if (!save_ || !r_ || !homenews::NewsArt::next(*save_, rng_, news_)) return false;
    news_.from = first_label;
    news_art_.open(*r_, *game_, *save_, news_);
    audio::sound().cue(kCueNews);
    if (log_) log_info("home: news type %d kind %d slot %d (label %lld)", news_.type, news_.kind, news_.slot, static_cast<long long>(first_label));
    return true;
}

void HomeScene::start(int64_t first_label, int cursor, bool news) {
    started_ = true;
    unlock_logged_ = false;
    first_ = first_label;
    art_.refresh_variant();
    const bool night = save_ && save_->usable() && save_->night();
    const bool no_car = !night && save_ && game::no_car_yet(*save_);
    const int cursor0 = (no_car && cursor == 0) ? 1 : cursor;  // no car yet: start on SHOP (icon 1)
    tl_.reset(first_label, art_.eight_icons(), cursor0, -1, night, no_car);
    end_game_.reset(shop_lens_.ask_in, shop_lens_.ask_out);
    end_game_log_ = {};
    end_game_log_.keep(first_label - 1, end_game_);
    ev_popup_.clear();
    if (!night && save_ && save_->usable()) {
        if (const game::DayTables* t = game::day_tables(*game_)) game::home_events(save_->sys, *t);
        for (const auto& [index, param] : game::popup_events(*save_)) ev_popup_.enqueue(index, param);
    }
    ev_log_ = {};
    ev_log_.keep(first_label - 1, ev_popup_);
    news_ = {};
    if (news && !night) open_news(first_label);
    if (log_) log_info("home: start, first draw label %lld", static_cast<long long>(first_label));
}

void HomeScene::open_sponsor_result(int64_t first_label, int kind, int sponsor) {
    if (r_) tieup_art_.close_battle_car(*r_);
    started_ = true;
    tieup_open_ = true;
    tieup_returning_ = false;
    tieup_.open_result(first_label, save_ ? *save_ : saveio::SaveData::zeroed(), kind, sponsor);
    tieup_log_ = {};
    tieup_log_.keep(first_label - 1, tieup_);
    if (log_) log_info("home: TIE-UP SPONSOR result kind=%d sponsor=%d (first draw label %lld)", kind, sponsor,
                       static_cast<long long>(first_label));
}

void HomeScene::return_from_sponsor_course(int64_t first_label) {
    started_ = true;
    tieup_open_ = true;
    tieup_returning_ = false;
    tieup_.return_from_course(first_label, save_ ? *save_ : saveio::SaveData::zeroed());
    if (r_ && save_ && tieup_.battle_car_changed) {
        tieup_.battle_car_changed = false;
        tieup_art_.open_battle_car(*r_, *game_, *save_, tieup_.battle_car);
    }
    tieup_log_ = {};
    tieup_log_.keep(first_label - 1, tieup_);
    tieup_log_.keep(first_label, tieup_);
    if (log_) log_info("home: TIE-UP SPONSOR battle return from COURSE DATA (first draw label %lld)",
                       static_cast<long long>(first_label));
}

void HomeScene::tick() {
    if (!started_) return;
    const int64_t L = static_cast<int64_t>(clock_) + modesel::kLabelOfTick;
    if (day_result_open_) {
        using Event = dayres::DayResult::Event;
        const Event e = result_.tick(L, pad().triggered, result_lens_);
        result_log_.keep(L, result_);
        if (e == Event::kOk) audio::sound().cue(audio::kCueOk);
        else if (e == Event::kMove) audio::sound().cue(audio::kCueMove);
        const int64_t ex = result_.exit_label();
        if (ex >= 0 && L >= ex) {
            ensure_rng(L);
            if (save_) game::advance_day(*save_, rng_, *game_);
            day_result_open_ = false;
            day_result_returning_ = true;
            start(ex, 0, true);  // day HOME starts with cursor on GARAGE
            if (log_) log_info("home: TODAY'S RESULT -> day HOME tick=%llu (label %lld)",
                               static_cast<unsigned long long>(clock_), static_cast<long long>(ex));
        }
        return;
    }
    if (news_.active()) {
        if (news_.leave_at < 0) {
            if ((pad().triggered & (pad::kCross | pad::kCircle)) != 0 && L >= news_.from) {
                news_.leave_at = L;
                audio::sound().cue(audio::kCueOk);
            }
        } else if (L >= news_.exit_label() + modesel::kDisplayLag) {   // when the last label of the page is on the screen
            const int64_t ex = news_.exit_label();
            homenews::NewsArt::remove(*save_, news_);
            if (!open_news(ex)) {
                news_art_.close(*r_);
                start(ex, 0);
            }
        }
        return;
    }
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
    if (tieup_open_) {
        using Event = tieup::TieUp::Event;
        tieup_.update(L, save_.get());
        if (tieup_.battle_car_changed) {
            tieup_.battle_car_changed = false;
            if (r_ && save_) tieup_art_.open_battle_car(*r_, *game_, *save_, tieup_.battle_car);
        }
        if (!tieup_.battle_visible() && r_) tieup_art_.close_battle_car(*r_);
        const Event e = tieup_.tick(L, pad().triggered, pad().pressed, save_.get(),
                                    &tieup::TieUpArt::sponsors(), &tieup::TieUpArt::rivals());
        tieup_log_.keep(L, tieup_);
        if (e == Event::kMove) audio::sound().cue(audio::kCueMove);
        else if (e == Event::kBlocked) audio::sound().cue(audio::kCueBlocked);
        else if (e == Event::kOk) audio::sound().cue(audio::kCueOk);
        else if (e == Event::kCancel) audio::sound().cue(audio::kCueCancel);
        if (e == Event::kOk && tieup_.race_out == L) audio::sound().music(audio::kSongNone, audio::kRaceFadeOut);
        const int64_t ex = tieup_.exit_label();
        if (ex >= 0 && L >= ex) {
            if (r_) tieup_art_.close_battle_car(*r_);
            if (tieup_.written > 0) cars_changed();
            tieup_open_ = false;
            tieup_returning_ = true;
            start(ex, 3);   // return to day HOME with cursor on icon 3 (TIE-UP SPONSOR)
            if (log_) log_info("home: tie-up exit -> HOME tick=%llu (label %lld)", static_cast<unsigned long long>(clock_),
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
                if (end_game_.leave_at >= 0) {
                    if (end_game_.save) {
                        log_info("home: END GAME Q2 YES tick=%llu (label %lld): fade to save screen at %lld",
                                 static_cast<unsigned long long>(clock_), static_cast<long long>(L),
                                 static_cast<long long>(end_game_.exit_label()));
                    } else {
                        log_info("home: END GAME Q2 NO tick=%llu (label %lld): fade to mode select at %lld",
                                 static_cast<unsigned long long>(clock_), static_cast<long long>(L),
                                 static_cast<long long>(end_game_.exit_label()));
                    }
                }
            }
        }
        end_game_log_.keep(L, end_game_);
        return;
    }
    if (ev_popup_.active()) {
        if (ev_popup_.update(L, ev_lens_)) {
            game::remove_event(*save_, 10);
            tl_.reset_blink(L);  // all event popups closed: cursor light starts fresh
            if (log_) log_info("home: event popup finished tick=%llu (label %lld)",
                               static_cast<unsigned long long>(clock_), static_cast<long long>(L));
        } else {
            const evpopup::EventPopup::Event e = ev_popup_.tick(L, pad().triggered, ev_lens_);
            if (e == evpopup::EventPopup::Event::kOk) audio::sound().cue(audio::kCueOk);
        }
        ev_log_.keep(L, ev_popup_);
        return;
    }
    if (!unlock_logged_ && input_open(L)) {
        unlock_logged_ = true;
        if (log_) log_info("home: input unlocked tick=%llu (label %lld)", static_cast<unsigned long long>(clock_),
                           static_cast<long long>(L));
        if (ev_popup_.pending()) {
            ev_popup_.start(L);
            ev_log_.keep(L, ev_popup_);
            if (log_) log_info("home: event popup open tick=%llu (label %lld)",
                               static_cast<unsigned long long>(clock_), static_cast<long long>(L));
            return;
        }
    }
    ev_log_.keep(L, ev_popup_);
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
        if (b.cmd == HomeTimeline::Cmd::kOk && tl_.day_result() && input_open(L) && !tl_.fading()) {
            audio::sound().cue(audio::kCueOk);
            day_result_open_ = true;
            day_result_returning_ = false;
            result_.open(L, save_.get());
            result_log_ = {};
            result_log_.keep(L - 1, result_);
            if (log_) log_info("home: GO DAY TIME -> TODAY'S RESULT tick=%llu (label %lld)",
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
    if (tl_.day_switch()) {
        const int64_t nl = tl_.next_label();
        if (nl >= 0 && L >= nl) {
            ensure_rng(L);
            if (save_) game::advance_day(*save_, rng_, *game_);
            start(nl, 0);  // night HOME starts with cursor on GARAGE
            if (log_) log_info("home: GO NIGHT TIME -> night HOME tick=%llu (label %lld)",
                               static_cast<unsigned long long>(clock_), static_cast<long long>(nl));
            return;
        }
    }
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
    if (tl_.tie_up()) {
        const int64_t sl = tl_.next_label();
        if (sl >= 0 && L >= sl) {
            tieup_open_ = true;
            tieup_returning_ = false;
            tieup_.open(sl, save_ ? *save_ : saveio::SaveData::zeroed(), 0);
            tieup_log_ = {};
            tieup_log_.keep(sl - 1, tieup_);
            if (log_) log_info("home: TIE-UP SPONSOR open tick=%llu (first draw label %lld)",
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
        if ((day_result_open_ && L >= result_.first) || (day_result_returning_ && L < first_)) {
            dayres::DayResultArt::draw(art_, L, result_log_.at(L), result_lens_, fb_, list);
        } else {
            if (day_result_returning_ && L >= first_) day_result_returning_ = false;
            if ((shop_open_ && L >= shop_.first) || (shop_returning_ && L < first_)) {
                shop::ShopArt::draw(art_, L, shop_log_.at(L), shop_lens_, fb_, list);
            } else {
                if (shop_returning_ && L >= first_) shop_returning_ = false;
                if ((tieup_open_ && L >= tieup_.first) || (tieup_returning_ && L < first_)) {
                    for (const GsDraw& d : list) emit_draw(d, gs);
                    list.clear();
                    tieup_art_.draw_frame(art_, gs, L, tieup_log_.at(L), fb_);
                } else {
                    if (tieup_returning_ && L >= first_) tieup_returning_ = false;
                    if (news_.active()) {
                        for (const GsDraw& d : list) emit_draw(d, gs);
                        list.clear();
                        news_art_.draw(art_, gs, fb_, L, news_);
                    } else {
                        art_.label_draws(L, first_, tl_.state(L), fb_, list, &end_game_log_.at(L), &ev_log_.at(L), &ev_lens_);
                    }
                }
            }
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
