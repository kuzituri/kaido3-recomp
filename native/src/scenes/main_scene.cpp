#include "scenes/main_scene.h"

#include "audio/sound_system.h"
#include "input/pad_state.h"
#include "platform/log.h"
#include "scenes/boot_timeline.h"
#include "scenes/load_waits.h"

#include <utility>

namespace {

// Buttons that start the skip (doc section 2, native PadFrame bit layout): Start, Cross, Circle.
constexpr uint16_t kSkipButtons = pad::kStart | pad::kCross | pad::kCircle;

// Music timing in ticks, from PCSX2_ref: a menu song is heard 16 frames after the first visible picture of its
// screen. Ticks from the constructor of the select screen and from the first draw label of HOME; the old song stops 42 after CONTINUE.
constexpr int kMenuMusicDelay = 23;
constexpr int kHomeMusicStop = 42;
constexpr int kOptionItem = 5;    // OPTION in the row of HOME
constexpr int kTheaterItem = 6;   // KAIDO THEATER in the row of HOME

}  // namespace

bool MainScene::load(Renderer& r, std::string& err) {
    if (!(boot_.load(r, err) && movie_.load(r, err))) return false;
    if (!flow_.enabled) return true;
    const uint8_t white[4] = {255, 255, 255, 255};
    if (!r.create_texture(1, 1, white, white_, err)) return false;
    select_ = std::make_unique<ModeSelectScene>(flow_.log_events, *game_);
    if (!select_->load(r, err)) return false;
    // HOME: the save is read once here (read-only); without a save HOME shows zeroed values.
    save_ = std::make_shared<saveio::SaveData>();
    std::string save_err;
    if (!saveio::load_save(flow_.memcard, flow_.game_dir, *save_, save_err)) {
        log_info("home: warning: %s, HOME shows zeroed save values", save_err.c_str());
        *save_ = saveio::SaveData::zeroed();
    }
    if (flow_.dev_car >= -1) save_->select_car(flow_.dev_car);
    if (save_->usable()) audio::sound().set_levels(save_->u8(0x21D6C), save_->u8(0x21D6D));
    garage_ = std::make_unique<garage::GarageScene>(flow_.log_events, *game_, save_, flow_.input_vsync_offset,
                                                    flow_.log_phys);
    home_ = std::make_unique<home::HomeScene>(flow_.log_events, *game_, save_, flow_.fixed_step);
    if (!home_->load(r, err)) return false;
    theater_ = std::make_unique<theater::TheaterScene>(flow_.log_events, *game_, home_->kit());
    option_ = std::make_unique<option::OptionScene>(flow_.log_events, *game_, home_->kit(), save_, flow_.memcard, flow_.game_dir);
    if (!theater_->load(r, err) || !option_->load(r, err) || !garage_->load(r, err)) return false;
    return true;
}

// FUN_0020CBD0: the day / night byte of the save selects the music of HOME, unless a rival waits.
int MainScene::home_song() const {
    if (garage_ && garage_->rival_waits()) return audio::kSongRivalWaits;
    return save_ && save_->usable() && save_->u8(0xD14) == 0 ? audio::kSongHomeDay : audio::kSongHomeNight;
}

void MainScene::unload(Renderer& r) {
    boot_.unload(r);
    movie_.unload(r);
    if (select_) select_->unload(r);
    if (theater_) theater_->unload(r);
    if (option_) option_->unload(r);
    if (home_) home_->unload(r);
    if (garage_) garage_->unload(r);
    if (flow_.enabled) r.release_texture(white_);
}

void MainScene::jump(int frame) {
    boot_.jump(frame);
    movie_.jump(frame);
    ticks_ = static_cast<uint64_t>(frame);
}

void MainScene::tick() {
    if (!load_waits::reference) {
        // No "LOAD SYSTEM DATA" screen (the save is read already) and no black screen before the film.
        if (ticks_ == 0) jump(kBootScreens[kLoadScreenIndex + 1].first_frame);
        if (ticks_ == static_cast<uint64_t>(kBootScreens[kBootScreenCount - 1].last_frame) + 1) jump(MovieScene::kStartFrame - 4);   // 4: the film is opened
    }
    // Both scenes tick every frame; each one draws only its own frames.
    boot_.tick();
    // The movie stops once the skip fade is over (its teardown): nothing reads it from kBlack on, and its audio
    // must not run under the black and the select screen.
    if (!flow_.enabled || phase_ == Phase::kMovie || phase_ == Phase::kSkipFade) movie_.tick();
    const uint64_t t = ticks_++;
    if (flow_.enabled) flow_tick(t);
}

void MainScene::leave(Phase to, uint64_t t) {
    left_ = phase_;
    left_tick_ = t;
    phase_ = to;
}

void MainScene::flow_tick(uint64_t t) {
    const PadFrame& p = pad();
    switch (phase_) {
    case Phase::kMovie: {
        // Level input with the game's skip flag: the first press starts the skip, later ones do nothing.
        // The movie frame of tick t is frame t (MovieScene ticks in step with this scene).
        if (skip_seen_ || t < static_cast<uint64_t>(MovieScene::kStartFrame) || (p.pressed & kSkipButtons) == 0) break;
        skip_seen_ = true;
        skip_tick_ = t;
        audio::sound().prepare_music(audio::kSongTitle);
        skip_title_ = MovieScene::is_title_frame(static_cast<int>(t));
        if (skip_title_) audio::sound().cue(audio::kCueBack);   // FUN_00328720: only film 1 has a sound
        phase_ = Phase::kSkipFade;
        if (flow_.log_events) {
            log_info("flow: skip tick=%llu clip=%s buttons=%s", static_cast<unsigned long long>(t),
                     skip_title_ ? "01_TITLE" : "00_OP", pad_mask_names(p.pressed & kSkipButtons).c_str());
        }
        break;
    }
    case Phase::kSkipFade:
    case Phase::kBlack:
    case Phase::kSelect:
    case Phase::kHome:
    case Phase::kGarage:
    case Phase::kTheater:
    case Phase::kOption:
        break;
    }

    if (phase_ != Phase::kSkipFade && phase_ != Phase::kBlack) {
        if (phase_ == Phase::kSelect) {
            select_->set_pad(p);
            select_->set_clock(t);
            select_->tick();
            // CONQUEST -> CONTINUE: HOME takes the screen at its first draw label (sel label + 55, home.md 8.6 / 8.7).
            // Before that label HOME draws black, as the select screen does after its 40-frame fade.
            const int64_t L = static_cast<int64_t>(t) + modesel::kLabelOfTick;
            const modesel::SubView v = select_->submenu().view(L);
            if (v.selected) audio::sound().music(home_song(), kHomeMusicStop, static_cast<int>(home::first_delay_from_select()) + kMenuMusicDelay);
            if (v.selected && L >= v.sel_L + home::first_delay_from_select()) {
                leave(Phase::kHome, t);
                home_->start(v.sel_L + home::first_delay_from_select());
                if (flow_.log_events) log_info("flow: HOME tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(v.sel_L + home::first_delay_from_select()));
            }
            const int64_t ol = select_->option_label();
            if (ol >= 0 && L >= ol) {
                option_from_select_ = true;
                leave(Phase::kOption, t);
                option_->start(ol, option::kWaitSelect);
                if (flow_.log_events) log_info("flow: OPTION tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(ol));
            }
        } else if (phase_ == Phase::kHome) {
            home_->set_pad(p);
            home_->set_clock(t);
            const bool still = home_->next_label() < 0;
            const bool day_still = home_->day_switch_label() < 0;
            home_->tick();
            if (day_still && home_->day_switch_label() >= 0) {
                const int64_t L = static_cast<int64_t>(t) + modesel::kLabelOfTick;
                const int next_song = (garage_ && garage_->rival_waits()) ? audio::kSongRivalWaits
                                    : (save_ && save_->usable() && save_->u8(0xD14) == 0) ? audio::kSongHomeNight
                                    : audio::kSongHomeDay;
                audio::sound().music(next_song, kHomeMusicStop, static_cast<int>(home_->day_switch_label() - L) + kMenuMusicDelay);
            }
            if (still && home_->next_label() >= 0 && home_->theater()) audio::sound().music(audio::kSongNone, kHomeMusicStop);   // KAIDO THEATER has no music of its own
            if (still && home_->next_label() >= 0 && home_->end_game()) {
                audio::sound().music(audio::kSongTitle, kHomeMusicStop,
                                     static_cast<int>(home::HomeTimeline::end_game_at()) + kMenuMusicDelay);
            }
            // HOME -> GARAGE placeholder: the 0x0A screen takes over at OK label + 53 (home.md 10.7; the first 0x0A draw
            // of the oracle is at V 11933 = OK V + 53). Before that the HOME frame is black (k > 40), so the switch is not visible.
            const int64_t L = static_cast<int64_t>(t) + modesel::kLabelOfTick;
            const int64_t gl = home_->next_label();
            if (gl >= 0 && L >= gl && home_->end_game()) {
                leave(Phase::kSelect, t);
                select_->reopen(gl, 0);   // FUN_0023EE80: cursor on CONQUEST MODE when returning from HOME
                if (flow_.log_events) log_info("flow: mode-select rebuilt tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(gl));
            } else if (gl >= 0 && L >= gl && home_->theater()) {
                leave(Phase::kTheater, t);
                theater_->start(gl);
                if (flow_.log_events) log_info("flow: KAIDO THEATER tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(gl));
            } else if (gl >= 0 && L >= gl && home_->option()) {
                option_from_select_ = false;
                leave(Phase::kOption, t);
                option_->start(gl, option::kWaitHome);
                if (flow_.log_events) log_info("flow: OPTION tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(gl));
            } else if (gl >= 0 && L >= gl) {
                leave(Phase::kGarage, t);
                garage_->start(gl);
                if (flow_.log_events) log_info("flow: GARAGE tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(gl));
            }
        } else if (phase_ == Phase::kGarage) {
            // GARAGE -> HOME: CANCEL fades out (40 labels), then HOME is rebuilt with the cursor on GARAGE (garage.md 11.6).
            garage_->set_pad(p);
            garage_->set_clock(t);
            garage_->tick();
            const int64_t L = static_cast<int64_t>(t) + modesel::kLabelOfTick;
            const int64_t ex = garage_->exit_label();
            if (ex >= 0 && L >= ex) {
                leave(Phase::kHome, t);
                home_->cars_changed();
                home_->start(ex);
                if (flow_.log_events) log_info("flow: HOME rebuilt tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(ex));
            }
        } else if (phase_ == Phase::kTheater) {
            theater_->set_pad(p);
            theater_->set_clock(t);
            theater_->tick();
            const int64_t L = static_cast<int64_t>(t) + modesel::kLabelOfTick;
            const int64_t ex = theater_->exit_label();
            if (ex >= 0 && L >= ex) {
                leave(Phase::kHome, t);
                home_->start(ex, kTheaterItem);
                audio::sound().music(home_song(), 0, kMenuMusicDelay);
                if (flow_.log_events) log_info("flow: HOME rebuilt tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(ex));
            }
        } else if (phase_ == Phase::kOption) {
            option_->set_pad(p);
            option_->set_clock(t);
            option_->tick();
            const int64_t L = static_cast<int64_t>(t) + modesel::kLabelOfTick;
            const int64_t ex = option_->exit_label();
            if (ex >= 0 && L >= ex) {
                if (option_from_select_) {
                    leave(Phase::kSelect, t);
                    select_->reopen(ex, modesel::kOptionEntry);
                    if (flow_.log_events) log_info("flow: mode-select rebuilt tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(ex));
                } else {
                    leave(Phase::kHome, t);
                    home_->start(ex, kOptionItem);
                    if (flow_.log_events) log_info("flow: HOME rebuilt tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(ex));
                }
            }
        }
        return;
    }

    // k = ticks since the skip tick P: the fade runs k = 0..30, the screen request and the constructor follow.
    const int64_t k = static_cast<int64_t>(t - skip_tick_);
    const int request = skip_title_ ? modesel::kRequestDelayTitle : modesel::kRequestDelayOpening;
    // Without the loading time the select screen starts under the last steps of the fade (they are drawn kDisplayLag ticks later).
    const int64_t ctor = load_waits::frames(skip_title_ ? modesel::kCtorDelayTitle : modesel::kCtorDelayOpening, modesel::kSkipFadeSteps + 1);
    constexpr int64_t kFadeEnd = modesel::kSkipFadeSteps + modesel::kDisplayLag;
    // The fade is drawn with the display lag, so its last (black) step is seen kDisplayLag ticks after k = 30.
    if (phase_ == Phase::kSkipFade && k >= kFadeEnd) {
        phase_ = Phase::kBlack;
        if (flow_.log_events) log_info("flow: fade end (black) tick=%llu k=%lld", static_cast<unsigned long long>(t), static_cast<long long>(k));
    }
    if (k == ctor) audio::sound().music(audio::kSongTitle, 0, kMenuMusicDelay);
    if (k == request && flow_.log_events) {
        log_info("flow: screen request 0xF tick=%llu (P+%d)", static_cast<unsigned long long>(t), request);
    }
    if (k >= ctor) {
        if (k >= kFadeEnd) phase_ = Phase::kSelect;
        if (k == ctor && flow_.log_events) {
            log_info("flow: mode-select constructor tick=%llu (C = P+%lld)", static_cast<unsigned long long>(t), static_cast<long long>(ctor));
        }
        select_->set_pad(p);
        select_->set_clock(t);
        select_->tick();
    }
}

uint8_t MainScene::vibration() const { return phase_ == Phase::kGarage ? garage_->vibration() : 0; }

bool MainScene::movie(MoviePass& out) const {
    if (flow_.enabled && phase_ == Phase::kTheater) return theater_->movie(out);
    // The movie is drawn until the black fade is complete; under the black and on the select screen it is off.
    if (flow_.enabled && phase_ != Phase::kMovie && phase_ != Phase::kSkipFade) return false;
    return movie_.movie(out);
}

void MainScene::draw_gs(GsBatch& gs) {
    boot_.draw_gs(gs);
    if (!flow_.enabled) return;
    const uint64_t frame = ticks_ - 1;
    const Phase shown = frame < left_tick_ + modesel::kDisplayLag ? left_ : phase_;
    if (shown == Phase::kSelect) select_->draw_gs(gs, frame);
    if (shown == Phase::kHome) home_->draw_gs(gs, frame);
    if (shown == Phase::kGarage) garage_->draw_gs(gs, frame);
    if (shown == Phase::kTheater) theater_->draw_gs(gs, frame);
    if (shown == Phase::kOption) option_->draw_gs(gs, frame);
}

void MainScene::draw(SpriteBatch& batch) {
    boot_.draw(batch);
    if (!flow_.enabled) return;
    // The frame drawn at this tick shows the fade step of tick k - kDisplayLag (see modesel_scene.h clock notes).
    const int64_t k = static_cast<int64_t>(ticks_) - 1 - static_cast<int64_t>(skip_tick_) - modesel::kDisplayLag;
    switch (phase_) {
    case Phase::kMovie:
        break;
    case Phase::kSkipFade:
        // Black over the running movie, GS-style alpha of the oracle's fade (see modesel::skip_fade_alpha).
        modesel::draw_black_overlay(batch, white_, modesel::skip_fade_alpha(static_cast<int>(k)), Renderer::kTargetW,
                                    Renderer::kTargetH);
        break;
    case Phase::kBlack:
        modesel::draw_black_overlay(batch, white_, 128, Renderer::kTargetW, Renderer::kTargetH);
        break;
    case Phase::kSelect:
        break;  // the select screen is drawn by draw_gs()
    case Phase::kHome:
        break;  // HOME is drawn by draw_gs()
    case Phase::kGarage:
        break;  // GARAGE placeholder: black, drawn by draw_gs()
    case Phase::kTheater:   // the film is drawn over the GS picture, its fades over the film
        modesel::draw_black_overlay(batch, white_, theater_->film_black(), Renderer::kTargetW, Renderer::kTargetH);
        break;
    case Phase::kOption:
        break;  // OPTION is drawn by draw_gs()
    }
}
