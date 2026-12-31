#include "scenes/main_scene.h"

#include "audio/sound_system.h"
#include "game/new_game.h"
#include "input/pad_state.h"
#include "platform/audio_out.h"
#include "platform/log.h"
#include "scenes/boot_timeline.h"
#include "scenes/load_waits.h"
#include "scenes/vs_race.h"
#include "game/record_times.h"

#include <SDL3/SDL_timer.h>
#include <algorithm>
#include <chrono>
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
constexpr const char* kNewGameFilmPath = "MOV/MV0/02_CNQOP.PSS";

}  // namespace

bool MainScene::load(Renderer& r, std::string& err) {
    if (!(boot_.load(r, err) && movie_.load(r, err))) return false;
    if (!flow_.enabled) return true;
    const uint8_t white[4] = {255, 255, 255, 255};
    if (!r.create_texture(1, 1, white, white_, err)) return false;
    select_ = std::make_unique<ModeSelectScene>(flow_.log_events, *game_);
    if (!select_->load(r, err)) return false;
    // HOME: the save is read once here; saving goes to <game folder>/mc0 (or --memcard with --memcard-write).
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
    garage_->set_card(flow_.memcard, flow_.memcard_write, flow_.game_dir);
    home_ = std::make_unique<home::HomeScene>(flow_.log_events, *game_, save_, flow_.fixed_step);
    if (!home_->load(r, err)) return false;
    net_out_ = r.output_target();
    net_panel_.init(link_, &home_->kit());
    theater_ = std::make_unique<theater::TheaterScene>(flow_.log_events, *game_, home_->kit());
    replays_ = std::make_unique<theater::ReplayTheaterScene>(flow_.log_events, *game_, home_->kit(), saveio::save_root(flow_.memcard, flow_.memcard_write, flow_.game_dir));
    record_ = std::make_unique<record::RecordScene>(flow_.log_events, *game_, home_->kit(), saveio::save_root(flow_.memcard, flow_.memcard_write, flow_.game_dir));
    record_->set_save(save_);
    versus_ = std::make_unique<versus::VersusScene>(flow_.log_events, *game_, home_->kit());
    versus_race_ = std::make_unique<versus::VersusRace>(flow_.log_events, *game_, home_->kit());
    option_ = std::make_unique<option::OptionScene>(flow_.log_events, *game_, home_->kit(), save_, flow_.memcard, flow_.memcard_write, flow_.game_dir);
    name_entry_ = std::make_unique<nameentry::NameEntryScene>(flow_.log_events, *game_, home_->kit());
    if (!theater_->load(r, err) || !option_->load(r, err) || !record_->load(r, err) || !versus_->load(r, err) || !versus_race_->load(r, err) || !replays_->load(r, err) || !garage_->load(r, err) || !name_entry_->load(r, err)) return false;
    renderer_ = &r;
    if (flow_.dev_battle >= 0) {
        phase_ = Phase::kGarage;
        left_ = Phase::kGarage;
        garage_->start_dev_battle(flow_.dev_battle, modesel::kLabelOfTick);
    }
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
    if (replays_) replays_->unload(r);
    if (record_) record_->unload(r);
    if (versus_) versus_->unload(r);
    if (versus_race_) versus_race_->unload(r);
    if (option_) option_->unload(r);
    if (name_entry_) name_entry_->unload(r);
    ng_film_.close(r);
    if (home_) home_->unload(r);
    if (garage_) garage_->unload(r);
    if (flow_.enabled) r.release_texture(white_);
    renderer_ = nullptr;
}

void MainScene::open_new_game_film(int64_t L) {
    ng_film_.open(*game_, {kNewGameFilmPath}, L);
    if (flow_.log_events) log_info("flow: new-game film %s from label %lld", kNewGameFilmPath, static_cast<long long>(L));
}

void MainScene::new_game_film_tick(int64_t L) {
    if (ng_film_.tick(*renderer_, L, (pad().triggered & pad::kStart) != 0)) {
        ng_home_label_ = L + load_waits::frames(125, 1);
        leave(Phase::kNewGameBlack, ticks_ - 1);
        if (flow_.log_events) {
            log_info("flow: new-game film ended at label %lld, day HOME at %lld",
                     static_cast<long long>(L), static_cast<long long>(ng_home_label_));
        }
    }
}

int MainScene::new_game_film_black() const {
    const int64_t shown = static_cast<int64_t>(ticks_) - 1 - modesel::kDisplayLag + modesel::kLabelOfTick;
    return ng_film_.black(shown);
}

void MainScene::jump(int frame) {
    boot_.jump(frame);
    movie_.jump(frame);
    ticks_ = static_cast<uint64_t>(frame);
}

void MainScene::tick() {
    if (!load_waits::reference && flow_.dev_battle < 0) {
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
    if (flow_.enabled) {
        if (select_reached_ && save_ && save_->usable()) {
            const uint32_t frames = save_->u32(0x21E24);
            save_->set_s32(0x21E24, static_cast<int32_t>(frames + 1u));
        }
        flow_tick(t);
    }
}

constexpr int64_t kVersusRaceWait = 404;   // of the original, with the words NOW LOADING; not a constant of the game

void MainScene::leave(Phase to, uint64_t t) {
    left_ = phase_;
    left_tick_ = t;
    phase_ = to;
}

// REPLAY THEATER after a replay, on the menu.
void MainScene::reopen_replays(uint64_t t) {
    const int64_t first = static_cast<int64_t>(t) + modesel::kLabelOfTick + theater::ReplayTheaterScene::back_delay();
    leave(Phase::kReplays, t);
    replays_->start(first, replays_->item());
    audio::sound().music(audio::kSongTitle, 0, static_cast<int>(theater::ReplayTheaterScene::back_delay()) + kMenuMusicDelay);
    if (flow_.log_events) log_info("flow: REPLAY THEATER again tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(first));
}

void MainScene::flow_tick(uint64_t t) {
    const PadFrame& p = pad();
    const bool waited = phase_ == Phase::kNetWait;
    if (net_on_) net_tick(t);
    if (waited && phase_ == Phase::kVersusRace) return;   // the pads of this tick are not the common ones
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
    case Phase::kDayShop:
    case Phase::kGoPass:
    case Phase::kSponsorCourse:
    case Phase::kSponsorRace:
    case Phase::kTheater:
    case Phase::kRivalBattle:
    case Phase::kReplays:
    case Phase::kReplay:
    case Phase::kOption:
    case Phase::kRecord:
    case Phase::kRecordCars:
    case Phase::kRecordRace:
    case Phase::kTour:
    case Phase::kVersus:
    case Phase::kVersusCars:
    case Phase::kVersusRace:
    case Phase::kNetWait:
    case Phase::kNameEntry:
    case Phase::kNewGameFilm:
    case Phase::kNewGameBlack:
        break;
    }

    if (phase_ != Phase::kSkipFade && phase_ != Phase::kBlack) {
        if (phase_ == Phase::kSelect) {
            const bool asks = std::exchange(net_key_, false) || (p.triggered & pad::kStart) != 0;
            PadFrame q = p;
            if (link_ && home_) {
                net_panel_.watch();
                if (net_panel_.shown()) {
                    PadFrame in = p;
                    if (asks) in.triggered |= pad::kStart;
                    net_panel_.tick(in);
                    q.pressed = q.triggered = 0;
                } else if (asks && select_->idle()) {
                    audio::sound().cue(audio::kCueOk);
                    net_panel_.open();
                }
                select_->set_net(link_->connected());
            }
            select_->set_pad(q);
            select_->set_second_pad(pad2(), second_pad());
            select_->set_tour_open(save_ && game::tour_open(*save_));
            select_->set_clock(t);
            select_->tick();
            // CONQUEST -> CONTINUE (0): HOME; NEW GAME (1) / ADVANCE NEW GAME (2): name entry (keeps menu song).
            const int64_t L = static_cast<int64_t>(t) + modesel::kLabelOfTick;
            const modesel::SubView v = select_->submenu().view(L);
            if (v.selected && select_->submenu().tour()) {
                const int64_t nl = v.sel_L + modesel::kSubFadeLen + load_waits::frames(18, 1);
                if (L >= nl) {
                    leave(Phase::kTour, t);
                    garage_->start_tour(nl, v.cursor == 0);
                    if (flow_.log_events) log_info("flow: RECORD TOUR tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(nl));
                }
            } else if (v.selected && v.cursor == 0) {
                audio::sound().music(home_song(), kHomeMusicStop, static_cast<int>(home::first_delay_from_select()) + kMenuMusicDelay);
                if (L >= v.sel_L + home::first_delay_from_select()) {
                    leave(Phase::kHome, t);
                    home_->start(v.sel_L + home::first_delay_from_select());
                    if (flow_.log_events) log_info("flow: HOME tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(v.sel_L + home::first_delay_from_select()));
                }
            } else if (v.selected && (v.cursor == 1 || v.cursor == 2)) {
                const int64_t nl = v.sel_L + nameentry::entry_delay_from_select();
                if (L >= nl) {
                    leave(Phase::kNameEntry, t);
                    name_entry_->start(nl, v.cursor == 2);
                    if (flow_.log_events) log_info("flow: NAME ENTRY tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(nl));
                }
            }
            const int64_t ol = select_->next_label();
            if (ol >= 0 && L >= ol && select_->to_replays()) {
                leave(Phase::kReplays, t);
                replays_->start(ol, 0);
                if (flow_.log_events) log_info("flow: REPLAY THEATER tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(ol));
            } else if (ol >= 0 && L >= ol && select_->to_record()) {
                leave(Phase::kRecord, t);
                record_->start(ol);
                if (flow_.log_events) log_info("flow: RECORD CHALLENGE tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(ol));
            } else if (ol >= 0 && L >= ol && select_->to_versus()) {
                leave(Phase::kVersus, t);
                net_on_ = link_ && link_->connected();
                const bool guest = net_on_ && !link_->host();
                versus_->set_guest(guest);
                versus_->start(ol);
                if (guest) versus_->to_source(ol, 1);
                if (flow_.log_events) log_info("flow: VS BATTLE tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(ol));
            } else if (ol >= 0 && L >= ol) {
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
            const int64_t scl = home_->sponsor_course_label();
            const int64_t srl = home_->sponsor_race_label();
            const int64_t gl = home_->next_label();
            if (scl >= 0 && L >= scl) {
                home_->close_sponsor_car();
                leave(Phase::kSponsorCourse, t);
                garage_->start_sponsor_course(scl, home_->sponsor_rival_id());
                if (flow_.log_events) log_info("flow: sponsor COURSE DATA tick=%llu (first draw label %lld)",
                                               static_cast<unsigned long long>(t), static_cast<long long>(scl));
            } else if (srl >= 0 && L >= srl) {
                home_->close_sponsor_car();
                leave(Phase::kSponsorRace, t);
                garage_->start_sponsor_race(srl, home_->sponsor_rival_id(), home_->sponsor_car_id(), home_->sponsor_shift_assist());
                if (flow_.log_events) log_info("flow: sponsor race tick=%llu (first draw label %lld)",
                                               static_cast<unsigned long long>(t), static_cast<long long>(srl));
            } else if (gl >= 0 && L >= gl && home_->end_game_save()) {
                option_from_select_ = false;
                leave(Phase::kOption, t);
                option_->start_save(gl);
                if (flow_.log_events) log_info("flow: SAVE (END GAME) tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(gl));
            } else if (gl >= 0 && L >= gl && home_->end_game()) {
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
            } else if (gl >= 0 && L >= gl && home_->day_shop()) {
                leave(Phase::kDayShop, t);
                garage_->start_day_shop(gl);
                if (flow_.log_events) log_info("flow: day SHOP tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(gl));
            } else if (gl >= 0 && L >= gl && home_->go_pass()) {
                leave(Phase::kGoPass, t);
                garage_->start_go_pass(gl);
                if (flow_.log_events) log_info("flow: GO PASS tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(gl));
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
        } else if (phase_ == Phase::kDayShop) {
            garage_->set_pad(p);
            garage_->set_clock(t);
            garage_->tick();
            const int64_t L = static_cast<int64_t>(t) + modesel::kLabelOfTick;
            const int64_t ex = garage_->day_shop_exit_label();
            if (ex >= 0 && L >= ex) {
                const bool first_car = garage_->day_shop_first_car();
                leave(Phase::kHome, t);
                home_->cars_changed();
                home_->start(ex, first_car ? 0 : 1);
                if (flow_.log_events) log_info("flow: day SHOP -> HOME tick=%llu (first draw label %lld, first_car=%d)",
                                               static_cast<unsigned long long>(t), static_cast<long long>(ex), first_car ? 1 : 0);
            }
        } else if (phase_ == Phase::kGoPass) {
            garage_->set_pad(p);
            garage_->set_clock(t);
            garage_->tick();
            const int64_t L = static_cast<int64_t>(t) + modesel::kLabelOfTick;
            const int64_t ex = garage_->go_pass_exit_label();
            if (ex >= 0 && L >= ex) {
                const int cursor = garage_->consume_film_home() ? 0 : 2;  // 0 = GARAGE (day HOME), 2 = GO PASS (night HOME)
                leave(Phase::kHome, t);
                home_->cars_changed();
                home_->start(ex, cursor);
                if (flow_.log_events) log_info("flow: GO PASS -> HOME tick=%llu (first draw label %lld)",
                                               static_cast<unsigned long long>(t), static_cast<long long>(ex));
            }
        } else if (phase_ == Phase::kSponsorCourse) {
            garage_->set_pad(p);
            garage_->set_clock(t);
            garage_->tick();
            const int64_t L = static_cast<int64_t>(t) + modesel::kLabelOfTick;
            const int64_t ex = garage_->sponsor_course_exit_label();
            if (ex >= 0 && L >= ex) {
                leave(Phase::kHome, t);
                home_->return_from_sponsor_course(ex);
                if (flow_.log_events) log_info("flow: sponsor COURSE DATA -> battle page tick=%llu (label %lld)",
                                               static_cast<unsigned long long>(t), static_cast<long long>(ex));
            }
        } else if (phase_ == Phase::kSponsorRace) {
            garage_->set_pad(p);
            garage_->set_clock(t);
            garage_->tick();
            const int64_t L = static_cast<int64_t>(t) + modesel::kLabelOfTick;
            const int64_t ex = garage_->sponsor_race_exit_label();
            if (ex >= 0 && L >= ex) {
                leave(Phase::kHome, t);
                home_->cars_changed();
                home_->open_sponsor_result(ex, garage_->sponsor_result_kind(), garage_->sponsor_result_sponsor());
                audio::sound().music(home_song(), 0, kMenuMusicDelay);
                if (flow_.log_events) log_info("flow: sponsor race -> result tick=%llu (label %lld)",
                                               static_cast<unsigned long long>(t), static_cast<long long>(ex));
            }
        } else if (phase_ == Phase::kTheater) {
            theater_->set_pad(p);
            theater_->set_clock(t);
            theater_->tick();
            const int64_t L = static_cast<int64_t>(t) + modesel::kLabelOfTick;
            const int64_t ex = theater_->exit_label(), battle = theater_->battle_label();
            if (battle >= 0 && L >= battle) {
                leave(Phase::kRivalBattle, t);
                garage_->start_rival_battle(battle);
            } else
            if (ex >= 0 && L >= ex) {
                leave(Phase::kHome, t);
                home_->start(ex, kTheaterItem);
                audio::sound().music(home_song(), 0, kMenuMusicDelay);
                if (flow_.log_events) log_info("flow: HOME rebuilt tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(ex));
            }
        } else if (phase_ == Phase::kRivalBattle) {
            garage_->set_pad(p);
            garage_->set_clock(t);
            garage_->tick();
            const int64_t L = static_cast<int64_t>(t) + modesel::kLabelOfTick;
            const int64_t ex = garage_->rival_battle_exit();
            if (ex >= 0 && L >= ex) {
                garage_->leave_rival_battle();
                leave(Phase::kTheater, t);
                theater_->back_from_battle(ex);
            }
        } else if (phase_ == Phase::kReplays) {
            replays_->set_pad(p);
            replays_->set_clock(t);
            const bool still = replays_->play_label() < 0;
            replays_->tick();
            const int64_t L = static_cast<int64_t>(t) + modesel::kLabelOfTick;
            const int64_t ex = replays_->exit_label(), play = replays_->play_label();
            if (still && play >= 0) audio::sound().music(audio::kSongNone, kHomeMusicStop);
            if (ex >= 0 && L >= ex) {
                leave(Phase::kSelect, t);
                select_->reopen(ex, modesel::kReplayEntry);
                if (flow_.log_events) log_info("flow: mode-select rebuilt tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(ex));
            } else if (play >= 0 && L >= play) {
                if (garage_->start_tape(replays_->replay(), L)) leave(Phase::kReplay, t);
                else reopen_replays(t);
            }
        } else if (phase_ == Phase::kReplay) {
            garage_->set_pad(p);
            garage_->set_clock(t);
            garage_->tick();
            if (garage_->tape_left()) {
                garage_->close_tape();
                reopen_replays(t);
            }
        } else if (phase_ == Phase::kRecord) {
            record_->set_pad(p);
            record_->set_clock(t);
            record_->tick();
            const int64_t L = static_cast<int64_t>(t) + modesel::kLabelOfTick;
            const int64_t ex = record_->exit_label();
            if (ex >= 0 && L >= ex) {
                using Goal = record::Record::Goal;
                if (record_->goal() == Goal::kSelect) {
                    leave(Phase::kSelect, t);
                    select_->reopen(ex, modesel::kRecordEntry);
                } else if (record_->goal() == Goal::kCars) {
                    leave(Phase::kRecordCars, t);
                    garage_->start_record_cars(ex, record_->attack().category, record_->attack().item == record::Record::kExchange, 0, record_->attack().item);
                } else if (record_->goal() == Goal::kRace) {
                    leave(Phase::kRecordRace, t);
                    const record::Record& a = record_->attack();
                    garage::GarageScene::RecordRace race;
                    race.kind = a.item;
                    race.course = a.course;
                    race.dir = a.dir;
                    race.weather = a.weather;
                    race.night = a.night;
                    race.best_ms = record_->best_ms();
                    race.best_parts = record_->best_parts();
                    race.category = a.category;
                    race.ghost = a.ghost;
                    race.car = {true, a.shift_assist, a.car, a.maker, a.drive, a.car_rec};
                    if (race.ghost == 0) garage_->set_saved_ghost(record_->ghost_run());
                    garage_->start_record_race(ex, race);
                } else {
                    option_from_record_ = true;
                    option_from_select_ = false;
                    leave(Phase::kOption, t);
                    if (record_->goal() == Goal::kSave) option_->start_save(ex);
                    else option_->start(ex, option::kWaitHome);
                }
            }
        } else if (phase_ == Phase::kRecordRace) {
            garage_->set_pad(p);
            garage_->set_clock(t);
            garage_->tick();
            const int64_t L = static_cast<int64_t>(t) + modesel::kLabelOfTick;
            const int64_t ex = garage_->record_race_exit();
            if (ex >= 0 && L >= ex) {
                leave(Phase::kRecord, t);
                record_->after_race(ex);
                record_->set_last_run(garage_->last_race());
                audio::sound().music(audio::kSongTitle, 0, 16);
            }
        } else if (phase_ == Phase::kTour) {
            garage_->set_pad(p);
            garage_->set_clock(t);
            garage_->tick();
            const int64_t L = static_cast<int64_t>(t) + modesel::kLabelOfTick;
            const int64_t ex = garage_->tour_exit();
            if (ex >= 0 && L >= ex) {
                using Goal = tour::Tour::Goal;
                const Goal goal = garage_->tour_goal();
                const bool ended = garage_->tour_ended();
                garage_->leave_tour(L);
                if (goal == Goal::kSelect) {
                    leave(Phase::kSelect, t);
                    select_->reopen(ex, ended ? 0 : modesel::kTourEntry);
                } else {
                    option_from_tour_ = true;
                    option_from_record_ = option_from_select_ = false;
                    leave(Phase::kOption, t);
                    if (goal == Goal::kSave) option_->start_save(ex);
                    else option_->start(ex, option::kWaitHome);
                }
            }
        } else if (phase_ == Phase::kVersus) {
            versus_->set_pad(p);
            versus_->set_second_pad(pad2(), second_pad());
            versus_->set_clock(t);
            versus_->tick();
            const int64_t L = static_cast<int64_t>(t) + modesel::kLabelOfTick;
            const int64_t ex = versus_->exit_label();
            if (ex >= 0 && L >= ex) {
                if (versus_->goal() == versus::VersusScene::Goal::kSelect) {
                    net_on_ = false;
                    leave(Phase::kSelect, t);
                    select_->reopen(ex, modesel::kVersusEntry);
                } else {
                    leave(Phase::kVersusCars, t);
                    garage_->start_record_cars(ex, versus_->source(), false, versus_->player() + 1);
                }
            }
        } else if (phase_ == Phase::kVersusCars) {
            const int who = versus_->player();
            garage_->set_pad(who == 0 || net_on_ ? p : pad2());
            garage_->set_clock(t);
            garage_->tick();
            const int64_t L = static_cast<int64_t>(t) + modesel::kLabelOfTick;
            const int64_t ex = garage_->record_cars_exit();
            if (ex >= 0 && L >= ex) {
                const garage::GarageScene::RecordCar c = garage_->leave_record_cars(L);
                if (c.chosen) {
                    versus_cars_[static_cast<size_t>(who)] = c;
                    versus_sources_[static_cast<size_t>(who)] = versus_->source();
                }
                if (c.chosen && net_on_) {
                    leave(Phase::kNetWait, t);
                    net_cars_[static_cast<size_t>(who)] = own_net_car(who);
                    if (!link_->host()) link_->send_car(net_cars_[1]);
                } else if (c.chosen && who == 1) {
                    leave(Phase::kVersusRace, t);
                    start_versus_race(ex + load_waits::frames(kVersusRaceWait, 1));
                } else {
                    leave(Phase::kVersus, t);
                    versus_->to_source(ex, c.chosen ? 1 : who);
                }
            }
        } else if (phase_ == Phase::kVersusRace) {
            versus_race_->set_pad(p);
            versus_race_->set_second_pad(pad2(), second_pad());
            versus_race_->set_clock(t);
            if (net_on_) {
                const uint64_t from = SDL_GetTicksNS();
                versus_race_->net_recall();
                PadFrame f[2];
                while (versus_race_->exit_label() < 0 && link_->next(f)) {
                    versus_race_->net_tick(f);
                    link_->ticked(versus_race_->state_hash());
                }
                if (versus_race_->exit_label() < 0) versus_race_->net_show(link_->ahead());
                link_->shown(SDL_GetTicksNS() - from);
            } else {
                versus_race_->tick();
            }
            int64_t ex = versus_race_->exit_label();
            if (ex >= 0 && net_on_) ex = static_cast<int64_t>(t) + modesel::kLabelOfTick;   // the race has a clock of its own
            if (ex >= 0 && static_cast<int64_t>(t) + modesel::kLabelOfTick >= ex) {
                if (net_on_) {
                    if (versus_race_->failed()) {
                        link_->leave();   // the other PC cannot race alone; net_tick goes back to the menu
                    } else if (versus_race_->again()) {
                        start_net_race(ex);
                    } else {
                        link_->race_ends();
                        leave(Phase::kVersus, t);
                        versus_->start(ex);
                        if (!link_->host()) versus_->to_source(ex, 1);
                    }
                } else if (versus_race_->again()) {
                    start_versus_race(ex + load_waits::frames(kVersusRaceWait, 1));
                } else {
                    leave(Phase::kVersus, t);
                    versus_->start(ex);
                }
            }
        } else if (phase_ == Phase::kRecordCars) {
            garage_->set_pad(p);
            garage_->set_clock(t);
            garage_->tick();
            const int64_t L = static_cast<int64_t>(t) + modesel::kLabelOfTick;
            const int64_t ex = garage_->record_cars_exit();
            if (ex >= 0 && L >= ex) {
                const garage::GarageScene::RecordCar c = garage_->leave_record_cars(L);
                record::Record& a = record_->attack();
                if (c.chosen) {
                    a.car = c.model;
                    a.maker = c.maker;
                    a.drive = c.drive;
                    a.car_rec = c.rec;
                    a.shift_assist = c.assist;
                }
                leave(Phase::kRecord, t);
                if (a.item == record::Record::kExchange) record_->after_exchange(ex);
                else record_->back(ex, !c.chosen);
            }
        } else if (phase_ == Phase::kOption) {
            option_->set_pad(p);
            option_->set_clock(t);
            const bool still = option_->exit_label() < 0;
            option_->tick();
            if (still && option_->exit_label() >= 0 && option_->save_to_select()) {
                audio::sound().music(audio::kSongTitle, kHomeMusicStop,
                                     static_cast<int>(home::HomeTimeline::end_game_at()) + kMenuMusicDelay);
            }
            const int64_t L = static_cast<int64_t>(t) + modesel::kLabelOfTick;
            const int64_t ex = option_->exit_label();
            if (ex >= 0 && L >= ex && option_from_tour_) {
                option_from_tour_ = false;
                if (option_->save_to_select()) {
                    leave(Phase::kSelect, t);
                    select_->reopen(ex, modesel::kTourEntry);
                } else {
                    leave(Phase::kTour, t);
                    garage_->start_tour(ex, true, option_->direct_save() ? tour::Tour::kExit : tour::Tour::kOption);
                }
            } else if (ex >= 0 && L >= ex && option_from_record_) {
                option_from_record_ = false;
                if (option_->save_to_select()) {
                    leave(Phase::kSelect, t);
                    select_->reopen(ex, modesel::kRecordEntry);
                } else {
                    leave(Phase::kRecord, t);
                    record_->start(ex, option_->direct_save() ? record::Record::kExit : record::Record::kOption);
                }
            } else if (ex >= 0 && L >= ex) {
                if (option_->save_to_select()) {
                    leave(Phase::kSelect, t);
                    select_->reopen(ex, 0);   // FUN_0023EE80: cursor on CONQUEST MODE after saving from END GAME
                    if (flow_.log_events) log_info("flow: mode-select rebuilt tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(ex));
                } else if (option_->direct_save()) {
                    leave(Phase::kHome, t);
                    home_->start(ex, home_->end_game_item());
                    if (flow_.log_events) log_info("flow: HOME rebuilt (END GAME) tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(ex));
                } else if (option_from_select_) {
                    leave(Phase::kSelect, t);
                    select_->reopen(ex, modesel::kOptionEntry);
                    if (flow_.log_events) log_info("flow: mode-select rebuilt tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(ex));
                } else {
                    leave(Phase::kHome, t);
                    home_->start(ex, kOptionItem);
                    if (flow_.log_events) log_info("flow: HOME rebuilt tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(ex));
                }
            }
        } else if (phase_ == Phase::kNameEntry) {
            name_entry_->set_pad(p);
            name_entry_->set_clock(t);
            name_entry_->tick();
            const int64_t L = static_cast<int64_t>(t) + modesel::kLabelOfTick;
            const int64_t cex = name_entry_->cancel_exit_label();
            const int64_t yex = name_entry_->yes_exit_label();
            if (cex >= 0 && L >= cex) {
                leave(Phase::kSelect, t);
                select_->reopen(cex, 0);
                if (flow_.log_events) log_info("flow: name-entry cancel -> mode-select tick=%llu (label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(cex));
            } else if (yex >= 0 && L >= yex) {
                uint32_t rng = flow_.fixed_step ? static_cast<uint32_t>(L)
                                                : static_cast<uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count());
                if (rng == 0) rng = 1u;
                game::start_new_game(*save_, name_entry_->name(), name_entry_->advance(), rng, *game_);
                audio::sound().music(audio::kSongNone, 0);
                open_new_game_film(yex + load_waits::frames(24, 1));
                leave(Phase::kNewGameFilm, t);
                if (flow_.log_events) log_info("flow: new-game started -> film tick=%llu (label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(yex));
            }
        } else if (phase_ == Phase::kNewGameFilm) {
            new_game_film_tick(static_cast<int64_t>(t) + modesel::kLabelOfTick);
        } else if (phase_ == Phase::kNewGameBlack) {
            const int64_t L = static_cast<int64_t>(t) + modesel::kLabelOfTick;
            if (ng_home_label_ >= 0 && L >= ng_home_label_) {
                leave(Phase::kHome, t);
                home_->start(ng_home_label_);
                audio::sound().music(home_song(), 0, kMenuMusicDelay);
                if (flow_.log_events) log_info("flow: new-game -> day HOME tick=%llu (first draw label %lld)", static_cast<unsigned long long>(t), static_cast<long long>(ng_home_label_));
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
        if (k >= kFadeEnd) {
            phase_ = Phase::kSelect;
            select_reached_ = true;
        }
        if (k == ctor && flow_.log_events) {
            log_info("flow: mode-select constructor tick=%llu (C = P+%lld)", static_cast<unsigned long long>(t), static_cast<long long>(ctor));
        }
        select_->set_pad(p);
        select_->set_clock(t);
        select_->tick();
    }
}

net::CarChoice MainScene::own_net_car(int who) const {
    const garage::GarageScene::RecordCar& c = versus_cars_[static_cast<size_t>(who)];
    net::CarChoice n;
    std::copy_n(c.rec.begin(), n.record.size(), n.record.begin());
    n.maker = c.maker;
    n.drive = c.drive;
    n.stock = versus_sources_[static_cast<size_t>(who)] == 0;
    n.automatic = c.assist;
    n.setup.map = keymap::defaults(0);
    if (save_ && save_->usable()) {   // everybody drives with the buttons of player 1 of the own save
        n.setup.map = keymap::load(*save_, 0, 0);
        n.setup.right_stick = save_->u32(0x21DC8) != 0;
        n.setup.ramp = save_->u32(0x21DC4) != 0;
    }
    return n;
}

// Around the race: the host starts it when both cars are chosen. A lost connection leads back to the mode select.
void MainScene::net_tick(uint64_t t) {
    const int64_t L = static_cast<int64_t>(t) + modesel::kLabelOfTick;
    if (!link_->connected()) {
        net_on_ = false;
        if (phase_ == Phase::kVersusCars) garage_->leave_record_cars(L);
        if (phase_ == Phase::kVersusRace) versus_race_->close();
        audio::sound().music(audio::kSongTitle, 0, kMenuMusicDelay);
        leave(Phase::kSelect, t);
        select_->reopen(L + 1, modesel::kVersusEntry);
        log_info("flow: VS BATTLE left, no connection tick=%llu", static_cast<unsigned long long>(t));
        return;
    }
    if (phase_ != Phase::kNetWait) return;
    if (link_->host()) {
        if (link_->peer_ready()) {
            const versus::Choice v = versus_->choice();
            net_race_ = {v.course, v.dir, v.weather, v.night, v.mode, v.collide};
            net_cars_[1] = link_->take_car();
            link_->send_race(net_race_, net_cars_[0]);
        } else {
            if ((pad().triggered & (pad::kTriangle | pad::kSquare)) != 0) {
                audio::sound().cue(audio::kCueCancel);
                leave(Phase::kVersus, t);
                versus_->to_source(L + 1, 0);
            }
            return;
        }
    } else if (!link_->take_race(net_race_, net_cars_[0])) {
        return;
    }
    leave(Phase::kVersusRace, t);
    start_net_race(L);
}

// Both PCs load the race in the tick of its first label, so that they count the same steps.
void MainScene::start_net_race(int64_t first_label) {
    versus::RaceRequest rq;
    rq.sel.course = game::course_of_list(net_race_.course);
    rq.sel.dir = net_race_.dir;
    rq.sel.weather = game::course_weather(rq.sel.course, net_race_.weather);
    rq.sel.night = net_race_.night;
    rq.list = net_race_.course;
    rq.mode = net_race_.mode;
    rq.collide = net_race_.collide;
    rq.local = link_->host() ? 0 : 1;
    link_->race_begins();
    game::PartList parts;
    std::string err;
    if (!parts.load(*game_, err)) {
        log_error("versus: parts of the cars: %s", err.c_str());
        link_->leave();
        return;
    }
    for (size_t i = 0; i < 2; ++i) {
        const net::CarChoice& c = net_cars_[i];
        rq.cars[i].record.assign(c.record.begin(), c.record.end());
        game::fit_record_car(parts, rq.cars[i].record.data(), net_race_.course, rq.sel.weather, c.stock, c.maker, c.drive);
        rq.cars[i].car_id = static_cast<uint32_t>(c.record[8] | (c.record[9] << 8));
        rq.cars[i].automatic = c.automatic;
        rq.setups[i] = c.setup;
    }
    if (flow_.log_events) log_info("flow: race over the network, player %d, first label %lld", rq.local + 1, static_cast<long long>(first_label));
    versus_race_->start(first_label, rq, home_->kit().save());
}

void MainScene::start_versus_race(int64_t first_label) {
    const versus::Choice v = versus_->choice();
    versus::RaceRequest rq;
    rq.sel.course = game::course_of_list(v.course);
    rq.sel.dir = v.dir;
    rq.sel.weather = game::course_weather(rq.sel.course, v.weather);
    rq.sel.night = v.night;
    rq.list = v.course;
    rq.mode = v.mode;
    rq.collide = v.collide;
    game::PartList parts;
    std::string err;
    const bool fit = parts.load(*game_, err);
    if (!fit) log_error("versus: parts of the cars: %s", err.c_str());
    for (size_t i = 0; i < 2; ++i) {
        garage::GarageScene::RecordCar c = versus_cars_[i];
        if (fit) game::fit_record_car(parts, c.rec.data(), v.course, rq.sel.weather, versus_sources_[i] == 0, c.maker, c.drive);
        rq.cars[i].record.assign(c.rec.begin(), c.rec.end());
        rq.cars[i].car_id = static_cast<uint32_t>(c.rec[8] | (c.rec[9] << 8));
        rq.cars[i].automatic = c.assist;
    }
    versus_race_->start(first_label, rq, home_->kit().save());
}

uint8_t MainScene::vibration2() const { return phase_ == Phase::kVersusRace && !net_on_ ? versus_race_->vibration2() : 0; }

uint8_t MainScene::vibration() const {
    if (phase_ == Phase::kVersusRace) return net_on_ ? versus_race_->local_vibration() : versus_race_->vibration();
    return (phase_ == Phase::kGarage || phase_ == Phase::kSponsorRace || phase_ == Phase::kRivalBattle) ? garage_->vibration() : 0;
}

bool MainScene::movie(MoviePass& out) const {
    if (flow_.enabled && phase_ == Phase::kTheater) return theater_->movie(out);
    if (flow_.enabled && (phase_ == Phase::kGarage || phase_ == Phase::kDayShop || phase_ == Phase::kGoPass) &&
        garage_ && garage_->film_active()) {
        const int64_t shown = static_cast<int64_t>(ticks_) - 1 - modesel::kDisplayLag + modesel::kLabelOfTick;
        return garage_->film_movie(out, shown);
    }
    if (flow_.enabled && phase_ == Phase::kNewGameFilm) {
        const int64_t shown = static_cast<int64_t>(ticks_) - 1 - modesel::kDisplayLag + modesel::kLabelOfTick;
        return ng_film_.movie(out, shown);
    }
    // The movie is drawn until the black fade is complete; under the black and on the select screen it is off.
    if (flow_.enabled && phase_ != Phase::kMovie && phase_ != Phase::kSkipFade) return false;
    return movie_.movie(out);
}

void MainScene::draw_gs(GsBatch& gs) {
    if (flow_.dev_battle < 0) boot_.draw_gs(gs);
    if (!flow_.enabled) return;
    const uint64_t frame = ticks_ - 1;
    const Phase shown = frame < left_tick_ + modesel::kDisplayLag ? left_ : phase_;
    if (shown == Phase::kSelect) select_->draw_gs(gs, frame);
    if (shown == Phase::kHome) home_->draw_gs(gs, frame);
    if (shown == Phase::kGarage || shown == Phase::kDayShop || shown == Phase::kGoPass ||
        shown == Phase::kSponsorCourse || shown == Phase::kSponsorRace || shown == Phase::kRivalBattle || shown == Phase::kRecordCars || shown == Phase::kRecordRace || shown == Phase::kTour || shown == Phase::kVersusCars || shown == Phase::kReplay) garage_->draw_gs(gs, frame);
    if (shown == Phase::kReplays) replays_->draw_gs(gs, frame);
    if (shown == Phase::kTheater) theater_->draw_gs(gs, frame);
    if (shown == Phase::kOption) option_->draw_gs(gs, frame);
    if (shown == Phase::kRecord) record_->draw_gs(gs, frame);
    if (shown == Phase::kVersus) versus_->draw_gs(gs, frame);
    if (shown == Phase::kVersusRace) versus_race_->draw_gs(gs, frame);
    if (shown == Phase::kNameEntry) name_entry_->draw_gs(gs, frame);
    if (!link_) return;
    if (shown == Phase::kSelect && phase_ == Phase::kSelect && (net_panel_.shown() || select_->idle())) net_panel_.draw(gs, net_out_, select_->idle() && !net_panel_.shown());
    if (shown == Phase::kNetWait) {
        gs.clear_target(net_out_, 0, 0, 0, 1);
        net_panel_.draw_wait(gs, net_out_, link_->host());
    }
    if (shown == Phase::kVersusRace && net_on_ && link_->stands(SDL_GetTicksNS())) net_panel_.draw_stand(gs, net_out_);
}

void MainScene::draw(SpriteBatch& batch) {
    if (flow_.dev_battle < 0) boot_.draw(batch);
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
    case Phase::kDayShop:
    case Phase::kGoPass:
    case Phase::kSponsorCourse:
    case Phase::kSponsorRace:
        if (garage_ && garage_->film_active()) {
            const int64_t shown = static_cast<int64_t>(ticks_) - 1 - modesel::kDisplayLag + modesel::kLabelOfTick;
            modesel::draw_black_overlay(batch, white_, garage_->film_black(shown), Renderer::kTargetW, Renderer::kTargetH);
        }
        break;  // GARAGE / day SHOP / GO PASS: drawn by draw_gs()
    case Phase::kTheater:   // the film is drawn over the GS picture, its fades over the film
        modesel::draw_black_overlay(batch, white_, theater_->film_black(), Renderer::kTargetW, Renderer::kTargetH);
        break;
    case Phase::kReplays:
    case Phase::kReplay:
    case Phase::kOption:
    case Phase::kRecord:
    case Phase::kRecordCars:
    case Phase::kRecordRace:
    case Phase::kTour:
    case Phase::kVersus:
    case Phase::kVersusCars:
    case Phase::kVersusRace:
        break;  // drawn by draw_gs()
    case Phase::kNetWait:
        break;  // drawn by draw_gs()
    case Phase::kNameEntry:
        break;  // name entry is drawn by draw_gs()
    case Phase::kNewGameFilm:
        modesel::draw_black_overlay(batch, white_, new_game_film_black(), Renderer::kTargetW, Renderer::kTargetH);
        break;
    case Phase::kNewGameBlack:
        modesel::draw_black_overlay(batch, white_, 128, Renderer::kTargetW, Renderer::kTargetH);
        break;
    }
}
