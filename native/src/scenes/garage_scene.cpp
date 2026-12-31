#include "scenes/garage_scene.h"

#include "scenes/battle_reward.h"
#include "scenes/tieup_sponsor.h"

#include <algorithm>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <utility>
#include <vector>

#include "audio/sound_system.h"
#include "game/day_advance.h"
#include "game/day_internal.h"
#include "game/new_game.h"
#include "formats/save_writer.h"
#include "game/part_change.h"
#include "game/drive_input.h"
#include "input/pad_state.h"
#include "platform/log.h"
#include "render/model_xform.h"
#include "scenes/mode_select_scene.h"
#include "scenes/day_shop_art.h"
#include "scenes/tour_art.h"
#include "scenes/tuning_dealer_art.h"
#include "scenes/used_dealer_art.h"
#include "scenes/parts_shop_art.h"
#include "scenes/body_color_art.h"
#include "scenes/sticker_tune_art.h"
#include "scenes/dress_up_art.h"
#include "scenes/doll_art.h"
#include "scenes/parts_art.h"
#include "scenes/plate_art.h"
#include "scenes/race_scene.h"
#include "scenes/rom_art.h"
#include "scenes/setting_art.h"
#include "ui/gs_draw.h"

namespace garage {

namespace {

// The dealer's last picture stays under the fade to the number plate editor, without the cursor of its question.
template <class Log, class Dealer>
void keep_behind_plate(Log& log, Dealer d, int64_t L) {
    d.fade_out_at = L;
    d.unshown_k = d.final_price_k;  // the header keeps the old amount until the picture is black
    log.keep(L + 1, d);
}

}  // namespace

bool GarageScene::load(Renderer& r, std::string& err) {
    r_ = &r;
    const char* env_phys = std::getenv("KAIDO_LOG_PHYS");
    log_phys_env_ = (env_phys && env_phys[0] == '1');
    if (!log_phys_path_.empty()) {
        log_phys_fp_ = std::fopen(log_phys_path_.c_str(), "w");
        if (!log_phys_fp_) log_info("race: cannot open --log-phys file '%s'", log_phys_path_.c_str());
    }
    if (!art_.load(r, *game_, save_, err)) return false;
    if (!setting::SettingArt::load(art_.kit(), *game_, err)) return false;
    if (!romset::RomArt::load(art_.kit(), *game_, err)) return false;
    if (!partslib::PartsArt::load(art_.kit(), *game_, err)) return false;
    if (!doll::DollArt::load(art_.kit(), *game_, err)) return false;
    doll::DollArt::fill_lengths(art_.kit(), doll_lens_);
    if (!plateedit::PlateArt::load(art_.kit(), *game_, err)) return false;
    plateedit::PlateArt::fill_lengths(art_.kit(), plate_lens_);
    if (!dayshop::DayShopArt::load(art_.kit(), *game_, err) || !tour::TourArt::load(art_.kit(), *game_, err) || !tour::EndingArt::load(art_.kit(), *game_, err)) return false;
    dayshop::DayShopArt::fill_lengths(art_.kit(), day_shop_lens_);
    if (!dayshop::UsedDealerArt::load(art_.kit(), *game_, err)) return false;
    dayshop::UsedDealerArt::fill_lengths(art_.kit(), day_shop_lens_);
    if (!dayshop::TuningDealerArt::load(art_.kit(), *game_, err)) return false;
    dayshop::TuningDealerArt::fill_lengths(art_.kit(), day_shop_lens_);
    if (!partsshop::PartsShopArt::load(art_.kit(), *game_, err)) return false;
    partsshop::PartsShopArt::fill_lengths(art_.kit(), parts_shop_lens_);
    if (!dressup::DressUpArt::load(art_.kit(), *game_, err)) return false;
    dressup::DressUpArt::fill_lengths(art_.kit(), dress_up_lens_);
    if (!bodycolor::BodyColorArt::load(art_.kit(), *game_, err)) return false;
    bodycolor::BodyColorArt::fill_lengths(art_.kit(), body_color_lens_);
    if (!stickertune::StickerTuneArt::load(art_.kit(), *game_, err)) return false;
    stickertune::StickerTuneArt::fill_lengths(art_.kit(), sticker_tune_lens_);
    if (!ParkingArt::load(art_.kit(), *game_, err)) return false;
    if (!BattleNoticeArt::load(art_.kit(), *game_, err)) return false;
    if (!CategoryArt::load(art_.kit(), *game_, err)) return false;
    if (!PracticeArt::load(art_.kit(), *game_, err)) return false;
    PracticeArt::fill_lengths(art_.kit(), practice_lens_);
    go_pass_.practice_in_len = practice_lens_.gp_in;
    go_pass_.practice_out_len = practice_lens_.gp_out;
    CategoryArt::fill_lengths(art_.kit(), category_lens_);
    go_pass_.category_type_in_len = category_lens_.type_in;
    go_pass_.category_type_out_len = category_lens_.type_out;
    std::string ecat;
    if (!category_table_.load(*game_, ecat)) log_info("category: event table not loaded: %s", ecat.c_str());
    std::string egym;
    if (!gymkhana_table_.load(*game_, egym)) log_info("gymkhana: tables not loaded: %s", egym.c_str());
    std::string ept;
    if (!practice_table_.load(*game_, ept)) log_info("practice: course table not loaded: %s", ept.c_str());
    std::string est;
    if (!sticker_bonus_.load(*game_, est)) log_info("sticker_tune: bonus table not loaded: %s", est.c_str());
    std::string ed;
    if (!game::load_dealer_data(*game_, dealer_data_, ed)) log_info("day_shop: dealer data not loaded: %s", ed.c_str());
    std::string edu;
    if (!game::load_dress_up_presets(*game_, dress_up_presets_, edu)) log_info("dress_up: presets not loaded: %s", edu.c_str());
    // The 3D layer: when it cannot load (no car data) the GARAGE still shows the 2D screen.
    std::string e3;
    g3d_ok_ = toc_.load(*game_, e3) && g3d_.load(r, *game_, *save_, e3);
    if (!g3d_ok_) log_info("garage: 3D layer not loaded: %s", e3.c_str());
    if (!r.create_render_target(Renderer::kTargetW, Renderer::kTargetH, fb_, err)) return false;
    out_ = r.output_target();
    audio::sound().prepare_music(course_song());
    return true;
}

// The course lists and their option pages have their own song (FUN_0020C640), by the day / night byte of the save.
int GarageScene::course_song() const {
    return save_->usable() && save_->u8(0xD14) == 0 ? audio::kSongCourseDay : audio::kSongCourseNight;
}

void GarageScene::unload(Renderer& r) {
    if (log_phys_fp_) {
        std::fclose(log_phys_fp_);
        log_phys_fp_ = nullptr;
    }
    if (g3d_ok_) g3d_.unload(r);
    parking_3d_.unload(r);
    parts_preview_.reset();
    if (hud_ready_) race_hud_.unload(r);
    if (battle_hud_ready_) battle_hud_.unload(r);
    if (rival_g3d_ok_) rival_g3d_.unload(r);
    if (course_.loaded()) course_.unload(r);
    film_.close(r);
    preview_.close(r);
    prize_model_.release(r);
    course_map_.release(r);
    art_.unload(r);
    r.release_texture(fb_);
}

uint32_t GarageScene::garage_mask() const {
    const bool has_doll = save_ && save_->usable() && (save_->u32(0xCDC) & 0xFu) != 0;
    return has_doll ? kMaskAll : (kMaskAll & ~(1u << kDollItem));
}

void GarageScene::start(int64_t enter_label) {
    tape_left_ = false;
    started_ = true;
    enter_ = enter_label;
    tl_.reset(enter_label, 0, garage_mask());
    update_car(enter_label, true);
    if (save_ && save_generation_ != save_->generation && save_->owned_cars() > 0) {   // another save since the last visit
        save_generation_ = save_->generation;
        show_car(save_->current_index(), enter_label);
        update_car(enter_label, true);
    }
    swap_from_ = swap_ready_ = old_from_ = old_ready_ = turntable_from_ = cars_build_ = -1;
    cars_on_ = info_on_ = pages_on_ = setting_on_ = rom_on_ = parts_on_ = doll_on_ = plate_on_ = false;
    parts_preview_.reset();
    setting_fade_ = rom_fade_ = parts_fade_ = plate_fade_ = -1;
    pages_ = {};
    info_ = {};
    fade_in_ = true;
    stats_ = false;
    if (log_) log_info("garage: start, first draw label %lld", static_cast<long long>(enter_label));
}

void GarageScene::start_dev_battle(int rival_id, int64_t first_label) {
    tape_left_ = false;
    started_ = true;
    enter_ = first_label;
    dev_battle_id_ = rival_id;
    parking_battle_ = false;
    battle_rival_id_ = -1;
    start_race(first_label, first_label);
}

void GarageScene::borrow_car(const uint8_t* record, bool clear_headlight_glow) {
    if (!save_ || !save_->usable() || save_->sys.size() < 0x3880 + 0xD8 || !record) return;
    if (!tape_saved_ok_) {
        std::copy_n(save_->sys.begin() + 0x387C, 4, tape_saved_index_.begin());
        std::copy_n(save_->sys.begin() + 0x3880, 0xD8, tape_saved_car_.begin());
        tape_saved_ok_ = true;
    }
    std::copy_n(record, 0xD8, save_->sys.begin() + 0x3880);
    save_->select_car(-1);
    if (g3d_ok_ && r_) {
        std::string err;
        // SEEN: the headlights of our car do not glow like their part (grade 2, colour 2); the standard glow is the nearest, a little too weak.
        if (clear_headlight_glow) std::fill_n(save_->sys.begin() + 0x3880 + 0x3D, 2, uint8_t{0});
        const std::shared_ptr<CarFiles> car = Garage3D::read_car(toc_, *game_, *save_, err);
        if (clear_headlight_glow) std::copy_n(record + 0x3D, 2, save_->sys.begin() + 0x3880 + 0x3D);
        car_ok_ = car && g3d_.use_car(*r_, *car, err);
        if (!err.empty()) log_error("garage: borrowed car not shown: %s", err.c_str());
    }
}

void GarageScene::restore_car() {
    if (tape_saved_ok_ && save_ && save_->sys.size() >= 0x3880 + 0xD8) {
        std::copy(tape_saved_index_.begin(), tape_saved_index_.end(), save_->sys.begin() + 0x387C);
        std::copy(tape_saved_car_.begin(), tape_saved_car_.end(), save_->sys.begin() + 0x3880);
        tape_saved_ok_ = false;
        save_generation_ = save_->generation - 1;
    }
}

namespace {
// The controls of a recorded run, one per frame from the line-up on.
std::vector<game::CarInput> tape_inputs(const replayio::Race& tape) {
    std::vector<game::CarInput> out;
    const size_t nsteps = std::min<size_t>(tape.end_step, tape.steps.size());
    out.reserve(nsteps);
    const bool automatic = tape.cars[0].automatic;
    uint16_t prev_buttons = 0;
    for (size_t i = 0; i < nsteps; ++i) {
        const replayio::Step& s = tape.steps[i];
        game::CarInput cin;
        cin.throttle = s.throttle / 255.0f;
        cin.brake = s.brake / 255.0f;
        cin.handbrake = s.handbrake / 255.0f;
        cin.no_ramp = true;
        cin.steer = replayio::steer_value(s.steer);
        cin.reverse = (s.buttons & replayio::kReverse) != 0;
        cin.automatic = automatic;
        if (automatic) {
            cin.shift_hold = (prev_buttons & replayio::kShiftHeld) != 0;
        } else {
            cin.cross_up = (prev_buttons & replayio::kShiftUp) != 0;
            cin.square_down = (prev_buttons & replayio::kShiftDown) != 0;
        }
        prev_buttons = s.buttons;
        out.push_back(cin);
    }
    return out;
}
}  // namespace

bool GarageScene::start_tape(const replayio::Race& tape, int64_t first_label) {
    if (!save_ || !save_->usable() || save_->sys.size() < 0x3880 + 0xD8) return false;
    // 0 RECORD CHALLENGE, 2 battle, 4 practice
    if (tape.race_type != 0 && tape.race_type != 2 && tape.race_type != 4) return false;
    if (tape.course == game::kCourseGymkhana || (tape.race_type != 2 && tape.cars.size() != 1)) return false;
    if (tape.cars.empty() || tape.cars[0].record.size() < 0xD8) return false;
    if (tape.race_type == 2 && (tape.rival_id < 0 || tape.rival_id >= RivalTable::kCount)) return false;

    borrow_car(tape.cars[0].record.data(), true);

    tape_ = tape;
    tape_on_ = true;
    tape_left_ = false;
    started_ = true;
    enter_ = first_label;
    dev_battle_id_ = -1;
    parking_battle_ = false;
    battle_rival_id_ = -1;

    record_ = tape_inputs(tape_);

    replay_ = true;
    replay_at_ = 0;
    replay_goal_ = -1;
    replay_view_ = 2;
    audio::sound().race_end();
    start_race(first_label, first_label);
    battle_result_.set_replay();
    driver_view_.reset(false);
    race_hud_state_.seat = race_hud_state_.mirror = false;
    load_replay_cameras();
    replay_pick_.parts[0] = tape_.cameras[0];
    replay_pick_.parts[1] = tape_.cameras[1];
    replay_pick_.line_up = std::clamp<int32_t>(static_cast<int32_t>(tape_.cameras[2]), 0, 3);
    replay_pick_.start = std::clamp<int32_t>(static_cast<int32_t>(tape_.cameras[3]), 0, 3);
    replay_pick_.end = std::clamp<int32_t>(static_cast<int32_t>(tape_.cameras[4]), 0, 3);
    replay_cam_.reset(replay_pick_);
    return true;
}

void GarageScene::close_tape() {
    restore_car();
    tape_on_ = false;   // tape_left_ stays: black until another screen starts
    tape_ = replayio::Race{};
}

void GarageScene::start_sponsor_course(int64_t first_label, int rival_id) {
    tape_left_ = false;
    started_ = true;
    sponsor_course_on_ = true;
    sponsor_course_exit_ = -1;
    const RivalTable::BattleParams bp = art_.info().rivals().battle_params(rival_id);
    open_course_data_rival(first_label, rival_id, game::course_of_list(bp.course));
    info_.keep(first_label - 1);
    info_.keep(first_label);
    if (log_) log_info("tieup: COURSE DATA rival=%d course=%d (first draw label %lld)",
                       rival_id, bp.course, static_cast<long long>(first_label));
}

void GarageScene::start_sponsor_race(int64_t first_label, int rival_id, int car_id, bool shift_assist) {
    tape_left_ = false;
    started_ = true;
    enter_ = first_label;
    dev_battle_id_ = -1;
    parking_battle_ = false;
    sponsor_race_ = true;
    sponsor_race_exit_ = -1;
    battle_rival_id_ = rival_id;
    battle_shift_assist_ = shift_assist;
    const auto rec = art_.info().rivals().record(car_id);
    borrow_car(rec.data(), false);
    start_race(first_label, first_label);
    if (log_) log_info("tieup: sponsor race rival=%d car=%d assist=%d (first draw label %lld)",
                       rival_id, car_id, shift_assist ? 1 : 0, static_cast<long long>(first_label));
}

void GarageScene::start_record_race(int64_t first_label, const RecordRace& race) {
    tape_left_ = false;
    started_ = true;
    enter_ = first_label;
    dev_battle_id_ = -1;
    parking_battle_ = sponsor_race_ = false;
    practice_race_ = record_race_ = true;
    tour_race_ = false;
    record_race_exit_ = -1;
    record_request_ = race;
    practice_.course = race.course;
    practice_.kind = race.kind == 1 ? 1 : 2;
    practice_.assist = race.car.assist ? 0 : 1;
    game::PartList parts;
    std::string err;
    if (parts.load(*game_, err)) {
        RecordCar& c = record_request_.car;
        game::fit_record_car(parts, c.rec.data(), race.course, game::course_weather(game::course_of_list(race.course), race.weather),
                             race.category == 0, c.maker, c.drive);
    } else {
        log_error("record: parts of the car: %s", err.c_str());
    }
    borrow_car(record_request_.car.rec.data(), false);
    start_race(first_label, first_label);
    if (log_) log_info("record: %s ATTACK course=%d dir=%d weather=%d night=%d car=%d (first draw label %lld)",
                       race.kind == 1 ? "CA" : "TIME", race.course, race.dir, race.weather, race.night, race.car.model, static_cast<long long>(first_label));
}

void GarageScene::start_rival_battle(int64_t first_label) {
    tape_left_ = false;
    started_ = true;
    enter_ = first_label;
    dev_battle_id_ = -1;
    parking_battle_ = sponsor_race_ = false;
    theater_on_ = true;
    theater_race_ = false;
    theater_exit_ = theater_race_at_ = -1;
    info_on_ = true;
    info_ = {};
    info_.item = kRivalInfoItem;
    info_.first = first_label;
    info_.rival.open(first_label, &art_.info().rivals(), save_.get());
    info_.rival.theater = true;
    rival_car_ = false;
    info_.keep(first_label - 1);
    info_.keep(first_label);
    info_pad_.reset();
    if (log_) log_info("theater: RIVAL BATTLE (first draw label %lld)", static_cast<long long>(first_label));
}

void GarageScene::start_go_pass(int64_t first_label) {
    tape_left_ = false;
    started_ = true;
    go_pass_on_ = true;
    go_pass_log_ = {};
    parking_on_ = false;
    practice_on_ = practice_race_ = false;
    practice_load_at_ = -1;
    practice_log_ = {};
    category_on_ = category_race_ = false;
    category_load_at_ = -1;
    category_log_ = {};
    parking_battle_ = false;
    battle_rival_id_ = -1;
    parking_race_load_at_ = -1;
    film_next_ = FilmNext::kNone;
    film_home_at_ = -1;
    go_pass_.practice_in_len = practice_lens_.gp_in;
    go_pass_.practice_out_len = practice_lens_.gp_out;
    go_pass_.category_type_in_len = category_lens_.type_in;
    go_pass_.category_type_out_len = category_lens_.type_out;
    go_pass_.open_from_home(first_label, *save_);
    std::string perr;
    if (!parts_data_.valid && !partslib::load_data(*game_, *save_, parts_data_, perr)) log_info("parts: %s", perr.c_str());
    if (parts_data_.valid) partslib::PartsArt::fill_lengths(art_.kit(), parts_data_);
    if (log_) log_info("go_pass: start, first draw label %lld", static_cast<long long>(first_label));
}

void GarageScene::tick() {
    if (!started_ || tape_left_) return;
    const int64_t L = static_cast<int64_t>(clock_) + modesel::kLabelOfTick;  // press label Lp = V + 1
    const PadFrame in = pad();
    vibration_ = 0;
    if (film_.active()) {
        if (r_ && film_.tick(*r_, L, (in.triggered & pad::kStart) != 0)) film_done(L);
        return;
    }
    if (film_home_at_ >= 0) return;
    if (race_load_at_ >= 0 && L >= race_load_at_) {
        race_load_at_ = -1;
        start_race(L, L + 1);
        return;
    }
    if (theater_race_at_ >= 0 && L >= theater_race_at_) {
        theater_race_at_ = -1;
        theater_race_ = true;
        update_car(L, true);   // our own car again
        battle_rival_id_ = info_.rival.id();
        battle_shift_assist_ = info_.rival.ask == 0;
        if (log_) log_info("theater: battle against %d, kind %d (label %lld)", battle_rival_id_, info_.rival.type, static_cast<long long>(L));
        start_race(L, L + 1);
        return;
    }
    if (theater_on_ && !theater_race_ && (theater_race_at_ >= 0 || theater_exit_ >= 0)) return;   // the fade-out
    if (parking_race_load_at_ >= 0 && L >= parking_race_load_at_) {
        parking_race_load_at_ = -1;
        parking_on_ = false;
        parking_battle_ = true;
        battle_rival_id_ = parking_.battle_req.rival_id;
        battle_shift_assist_ = parking_.battle_req.shift_assist;
        if (dev_battle_id_ < 0 && save_ && save_->usable() && battle_rival_id_ >= 0 && battle_rival_id_ < RivalTable::kCount) {
            const uint8_t* raw = art_.info().rivals().raw_row(battle_rival_id_);
            const int mark = raw ? (raw[0x17D] & 15) : 0;
            const int losses = RivalTable::losses(*save_, battle_rival_id_);
            const int wins = RivalTable::wins(*save_, battle_rival_id_);
            const int c = parking_.battle_req.course;
            if (mark >= 9 && mark <= 12 && losses == 0 && wins == 0 && c >= 0 && c < 11) {
                char path[64];
                std::snprintf(path, sizeof(path), "MOV/MV1/06_BOS%02d.PSS", c + 1);
                audio::sound().music(audio::kSongNone, 0);
                film_next_ = FilmNext::kStartBattle;
                film_.open(*game_, {path}, L + load_waits::frames(28, 1));
                return;
            }
        }
        start_race(L, L + 1);
        return;
    }
    if (practice_load_at_ >= 0 && L >= practice_load_at_) {
        practice_load_at_ = -1;
        practice_on_ = false;
        practice_race_ = true;
        film_black_to_ = L + 1;   // the page before it does not come back for a moment
        start_race(L, L + 1);
        return;
    }
    if (category_load_at_ >= 0 && L >= category_load_at_) {
        category_load_at_ = -1;
        category_on_ = false;
        category_race_ = true;
        film_black_to_ = L + 1;   // the page before it does not come back for a moment
        start_race(L, L + 1);
        return;
    }
    if (race_ready_ && race_first_ >= 0 && L >= race_first_) {
        tick_race(L, in);
        return;
    }
    if (sponsor_course_on_) {
        tick_course_data(L, in);
        return;
    }
    if (go_pass_on_) {
        tick_go_pass(L, in);
        go_pass_log_.keep(L, go_pass_);
        return;
    }
    if (notice_on_) {
        tick_notice(L, in);
        return;
    }
    if (parking_on_) {
        tick_parking(L, in);
        parking_log_.keep(L, parking_);
        return;
    }
    if (practice_on_) {
        tick_practice(L, in);
        practice_log_.keep(L, practice_);
        return;
    }
    if (category_on_) {
        tick_category(L, in);
        category_log_.keep(L, category_);
        return;
    }
    if (setting_on_) {
        tick_setting(L, in);
        return;
    }
    if (rom_on_) {
        tick_rom(L, in);
        return;
    }
    if (parts_on_) {
        tick_parts(L, in);
        return;
    }
    if (plate_on_) {
        tick_plate(L, in);
        return;
    }
    if (demo_host_ != DealerPagesHost::kNone) {
        tick_demo(L, in);
        return;
    }
    if (dealer_pages_on_) {
        tick_dealer_pages(L, in);
        return;
    }
    if (used_dealer_on_) {
        tick_used_dealer(L, in);
        return;
    }
    if (tuning_dealer_on_) {
        tick_tuning_dealer(L, in);
        return;
    }
    if (parts_shop_on_) {
        tick_parts_shop(L, in);
        return;
    }
    if (body_color_on_) {
        tick_body_color(L, in);
        return;
    }
    if (sticker_tune_on_) {
        tick_sticker_tune(L, in);
        return;
    }
    if (dress_up_on_) {
        tick_dress_up(L, in);
        return;
    }
    if (tour_on_) {
        if (tour_course_on_) tick_course_data(L, in);
        else if (tour_setting_on_) tick_tour_setting(L, in);
        else tick_tour(L, in);
        return;
    }
    if (day_shop_on_) {
        tick_day_shop(L, in);
        return;
    }
    if (doll_on_) {
        tick_doll(L, in);
        return;
    }
    if (test_on_ && !test_.active(L)) test_on_ = false;  // back on TUNE UP after the fade-in
    if (test_on_) {
        tick_test_run(L, in);
        return;
    }
    if (tune_on_) {
        tick_tune_up(L, in);
        return;
    }
    if (info_on_) {
        tick_info(L, in);
        return;
    }
    if (pages_on_) {
        tick_car_pages(L, in);
        return;
    }
    if (cars_on_ && cars_.end() >= 0 && L >= cars_.end()) cars_on_ = false;
    if (cars_on_) {
        tick_car_select(L, in);
        return;
    }
    struct Button {
        uint16_t bit;
        GarageTimeline::Cmd cmd;
        const char* name;
    };
    static const Button kButtons[] = {{pad::kLeft, GarageTimeline::Cmd::kLeft, "left"},
                                      {pad::kRight, GarageTimeline::Cmd::kRight, "right"},
                                      {pad::kCross, GarageTimeline::Cmd::kOk, "cross"},
                                      {pad::kTriangle, GarageTimeline::Cmd::kCancel, "cancel"}};
    for (const Button& b : kButtons) {
        if ((in.triggered & b.bit) == 0) continue;
        const int before = tl_.cursor();
        const bool changed = tl_.press(L, b.cmd);
        if (changed) audio::sound().cue(b.cmd == GarageTimeline::Cmd::kOk ? audio::kCueOk : b.cmd == GarageTimeline::Cmd::kCancel ? audio::kCueCancel : audio::kCueMove);
        if (b.cmd == GarageTimeline::Cmd::kOk && changed && tl_.cursor() == kPlayersCarItem) {
            cars_on_ = true;
            cars_build_ = L + kCarSelBuild;
            cars_.open(cars_build_, save_->current_index(), save_->owned_cars());
            if (log_) log_info("garage: OK tick=%llu (label %lld): PLAYER'S CAR", static_cast<unsigned long long>(clock_), static_cast<long long>(L));
            break;
        }
        if (b.cmd == GarageTimeline::Cmd::kOk && changed && GarageTimeline::opens_info(tl_.cursor())) {
            info_on_ = true;
            info_ = {};
            info_.item = tl_.cursor();
            info_.first = L + kCancelFade + info_open_delay(info_.item);
            info_.prize.open(info_.first);
            info_.course.open(info_.first, save_->usable() ? save_->u32(0x49C4) : 0x7FFFFu);
            if (info_.item == kRivalInfoItem) info_.rival.open(info_.first, &art_.info().rivals(), save_.get());
            info_.sponsor.open(info_.first, save_->usable() ? SponsorTable::contracts(*save_) : 0);
            rival_car_ = false;
            info_.keep(L);
            info_pad_.reset();
            if (log_) log_info("garage: OK tick=%llu (label %lld): item %d", static_cast<unsigned long long>(clock_), static_cast<long long>(L), info_.item);
            break;
        }
        if (b.cmd == GarageTimeline::Cmd::kOk && changed && tl_.cursor() == kDollItem) {
            doll_on_ = true;
            doll_.open(L + doll::kDollBuildAfterOk, save_.get(), doll_lens_);
            doll_log_ = {};
            doll_log_.keep(L - 1, doll_);
            doll_log_.keep(L, doll_);
            doll_pad_.reset();
            if (log_) log_info("garage: OK tick=%llu (label %lld): DOLL build at %lld", static_cast<unsigned long long>(clock_),
                               static_cast<long long>(L), static_cast<long long>(doll_.first));
            break;
        }
        if (b.cmd == GarageTimeline::Cmd::kOk && changed) {
            // OK on TUNE UP: GARAGE exits (seq 387) and TUNE UP is built kTuneBuildAfterOk labels later (no fade).
            tune_on_ = true;
            tune_build_ = tl_.ok_label() + kTuneBuildAfterOk;
            tune_.reset(tune_build_, 0);
            if (log_) log_info("garage: OK tick=%llu (label %lld): TUNE UP build at %lld", static_cast<unsigned long long>(clock_),
                               static_cast<long long>(L), static_cast<long long>(tune_build_));
            break;
        }
        if (log_ && L >= tl_.enter() + kInputC) {
            if (b.cmd == GarageTimeline::Cmd::kCancel && changed) {
                log_info("garage: CANCEL tick=%llu (label %lld): fade-out k = 0, HOME rebuilt at %lld",
                         static_cast<unsigned long long>(clock_), static_cast<long long>(L),
                         static_cast<long long>(tl_.exit_label()));
            } else {
                log_info("garage: %s tick=%llu (label %lld): %s cursor %d -> %d", b.name,
                         static_cast<unsigned long long>(clock_), static_cast<long long>(L),
                         changed ? "moved" : "no change", before, tl_.cursor());
            }
        }
    }
    if (log_ && !unlock_logged_ && L >= enter_ + kInputC) {
        unlock_logged_ = true;
        log_info("garage: input open tick=%llu (label %lld)", static_cast<unsigned long long>(clock_),
                 static_cast<long long>(L));
    }
}

// What the result page of a CATEGORY RACE shows for this rank (6 = RETIRE).
void GarageScene::set_category_result(int rnk) {
    const bool was_cleared = category_race_gym_
        ? game::GymkhanaTable::cleared(*save_, category_race_ev_.course, category_race_gym_level_, category_race_ev_.kind == 8)
        : game::CategoryTable::cleared(*save_, category_race_table_, category_race_index_);
    int32_t prize_k = 0;
    if (rnk >= 0 && rnk <= 4) prize_k = static_cast<int32_t>(category_race_ev_.prizes[static_cast<size_t>(rnk)]);
    else if (rnk == 5) prize_k = 1;
    if (!category_race_gym_ && rnk == 0 && !was_cleared && category_race_ev_.item_type != 0) prize_k = 0;
    race::BattleResult::CategoryInfo ci;
    ci.table = category_race_table_;
    ci.event_index = category_race_index_;
    ci.name_msg = category_race_gym_ ? 0u : game::CategoryTable::name_msg(category_race_table_, category_race_index_);
    ci.rank = rnk;
    ci.prize_k = prize_k;
    ci.bonus_k = (rnk == 0) ? category_race_sponsor_bonus_ : 0;
    ci.c_exp = (!category_race_gym_ && rnk == 0) ? static_cast<int32_t>(category_race_ev_.c_exp) : 0;
    ci.kind = static_cast<int>(category_race_ev_.kind);
    ci.gym_level = category_race_gym_level_;
    battle_result_.set_category_info(ci);
    category_result_set_ = true;
}

void GarageScene::set_record_result() {
    if (tour_race_) {
        set_tour_result();
        return;
    }
    const game::BattleSpState& sp = battle_.sp();
    race::BattleResult::RecordInfo v;
    v.circuit = record_request_.course > 10;   // 10 = LONG COURSE
    v.car_kind = static_cast<uint32_t>(record_request_.category);
    v.maker = static_cast<uint32_t>(record_request_.car.maker);
    v.model = static_cast<uint32_t>(record_request_.car.model);
    v.ca = record_request_.kind == 1;
    v.time_ms = sp.goal_ms;
    v.sections = v.ca ? sp.cap_sections : sp.sections;
    if (!record_request_.best_parts.empty()) {
        v.best_loss_ms = record_request_.best_parts[0];
        v.best.assign(record_request_.best_parts.begin() + 1, record_request_.best_parts.end());
    }
    v.loss_ms = sp.loss_ms;
    v.hits = sp.hits;
    if (sp.ended) v.password = game::record_password(record_run());
    if (sp.ended) v.points = game::record_points(*save_, record_run(), game::record_target(*game_, record_request_.course, record_request_.dir));
    battle_result_.set_record(v);
}

game::RecordRun GarageScene::record_run() const {
    const game::BattleSpState& sp = battle_.sp();
    game::RecordRun r;
    r.course = record_request_.course;
    r.dir = record_request_.dir;
    r.category = record_request_.category;
    r.car = record_request_.car.model;
    r.weather = game::course_weather(game::course_of_list(r.course), record_request_.weather);
    r.night = record_request_.night;
    r.hits = sp.hits;
    r.kind = record_request_.kind;
    r.loss_ms = r.kind == 1 ? 0 : sp.loss_ms;
    r.sections = r.kind == 1 ? sp.cap_sections : sp.sections;
    r.time_ms = sp.goal_ms;
    r.best_cap = sp.best_cap;
    r.cap_records = sp.cap_records;
    return r;
}

void GarageScene::store_record() {
    if (!battle_result_.record() || battle_result_.retired() || !battle_.sp().ended) return;
    const game::RecordRun run = record_run();
    const int points = battle_result_.record_info().points;
    const int place = game::record_store(*save_, run, points);
    if (place == 0) {   // RETRY runs against the new record
        record_request_.best_parts.assign(1, run.loss_ms);
        record_request_.best_parts.insert(record_request_.best_parts.end(), run.sections.begin(), run.sections.end());
        record_request_.best_ms = run.loss_ms;
        for (int64_t s : run.sections) record_request_.best_ms += s;
    }
    last_run_ = file_;
    last_race_ = {record_request_.course, record_request_.dir, record_request_.weather, record_request_.night};
    if (log_) log_info("record: place %d, RP +%d", place + 1, points);
}

void GarageScene::tick_race(int64_t L, const PadFrame& in) {
    if (retired_result_) {   // RETIRE has a result page too; a battle is lost by it
        ++held_ticks_;
        battle_result_.update(in, true, false);
        if (battle_result_.done()) {
            retired_result_ = false;
            if (category_race_) leave_category_race(L, true);
            else finish_battle(false, L);
        }
        else push_history(L - race_first_ - held_ticks_);
        return;
    }
    if (retire_at_ >= 0) {
        // The last picture stays, fades and is black; then everything of the race goes.
        ++held_ticks_;
        if (pause_.shown()) pause_.step(PadFrame{});
        if (L >= retire_at_ + retire_hold() + kRetireFade + modesel::kDisplayLag + 1) {
            if (replay_ && again_) start_replay(L);
            else if (tape_on_) {
                close_race();
                tape_left_ = true;
            }
            else if (replay_) end_replay();
            else if (again_) retry_practice(L);
            else if (category_race_ || parking_battle_ || sponsor_race_ || theater_race_ || practice_race_) {
                if (category_race_) set_category_result(6);
                if (record_race_) set_record_result();
                battle_result_.open_retired();
                retired_result_ = true;
                retire_at_ = -1;
                pause_.reset();
                audio::sound().race_end();
                push_history(L - race_first_ - held_ticks_);
            }
            else leave_race(L);
        }
        else push_history(L - race_first_ - held_ticks_);
        return;
    }
    const bool was_shown = pause_.shown();
    if (was_shown) tick_pause(in);
    const int64_t n = L - race_first_ - held_ticks_;
    if (pause_.holds() || retire_at_ >= 0) {
        // FUN_001DAFB0 / FUN_001F6B6C: no sign and no corner arrows under the menu. The sign starts anew when the race goes on.
        wrong_way_.restart_sign();
        const auto org = player_car().body_origin();
        arrows_.step(org.x.v, org.z.v, player_car().state().speed_ms * 3.6f, wrong_way_.on(), false);
        race_hud_state_.wrong_way = -1;
        race_hud_state_.arrows = retire_at_ >= 0 ? arrows_.shown() : race::HudState{}.arrows;
        ++held_ticks_;
        push_history(n - 1);   // the state of the tick before
        return;
    }
    // The race has 210 steps before GO (SEEN: rev limiter, replay files). A race that is loaded in the tick of its first label has no
    // tick of its own for step 0.
    if (n == 1 && !race_stepped_) step_race(0, in);
    step_race(n, in);   // also in the tick of the START button
    if (replay_save_.on()) {
        tick_replay_save(L, in);
        return;
    }
    if (replay_ && battle_.sp().ended) {
        battle_result_.update(PadFrame{}, true, false);
        if (battle_result_.result_active()) {
            if (tape_on_) start_replay(L);
            else end_replay();
            return;
        }
    } else if (battle_on_ && battle_.sp().ended) {
        if (category_race_ && !category_result_set_) {
            const bool won = battle_.sp().player_won;
            const int32_t points = category_race_gym_ ? battle_.gym_points() : battle_.ca().total();
            const int64_t time_frames = battle_.sp().clock_ticks;
            const int rnk = game::category_rank(category_race_ev_, won, false, points, time_frames);
            set_category_result(rnk);
        }
        if (record_race_ && !battle_result_.record() && !battle_result_.tour()) set_record_result();
        battle_result_.update(in, true, battle_.sp().player_won);
        if (battle_result_.done()) {
            if (battle_result_.item() == 2) start_replay(L);
            else if (battle_result_.item() == 3) open_replay_save(L);
            else if (battle_result_.item() == 5) open_replay_save(L, true);
            else finish_battle(battle_result_.player_won(), L);
        }
        return;
    }
    if (!was_shown && phys_ready_ && n >= 210 && (in.triggered & pad::kStart) != 0) {
        const saveio::SaveData& save = art_.kit().save();
        const auto level = [&](size_t at) { return save.usable() ? static_cast<int>(save.u8(at)) : 15; };
        pause_.open({level(0x21D6C), level(0x21D6D), vibration_on_}, replay_ ? game::RacePause::kReplay : practice_race_ && !record_race_ ? game::RacePause::kPractice : game::RacePause::kRace);
        audio::sound().race_pause(true);
        audio::sound().cue(audio::kCuePause);
        if (log_) log_info("race: menu opened tick=%llu (n=%lld)", static_cast<unsigned long long>(clock_), static_cast<long long>(n));
    }
}

void GarageScene::tick_pause(const PadFrame& in) {
    using Event = game::RacePause::Event;
    const bool held = pause_.holds();
    switch (pause_.step(in)) {
    case Event::kMoved: audio::sound().cue(audio::kCueMove); break;
    case Event::kBlocked: audio::sound().cue(audio::kCueBlocked); break;
    case Event::kChanged:
        use_options(pause_.values());
        audio::sound().cue(audio::kCueMove);
        break;
    case Event::kOk: audio::sound().cue(audio::kCueOk); break;
    case Event::kStart: audio::sound().cue(audio::kCuePause); break;
    case Event::kCancel:
        use_options(pause_.before());
        audio::sound().cue(audio::kCueCancel);
        break;
    case Event::kRetired:
    case Event::kAgainChosen:
        again_ = pause_.again();
        retire_at_ = static_cast<int64_t>(clock_) + modesel::kLabelOfTick;
        if (log_) log_info("race: %s tick=%llu", again_ ? "AGAIN" : replay_ ? "END REPLAY" : "RETIRE", static_cast<unsigned long long>(clock_));
        return;
    case Event::kNone: break;
    }
    if (held && !pause_.holds()) {
        // The race goes on while the menu closes.
        shift_up_edge_prev_ = shift_down_edge_prev_ = shift_hold_prev_ = false;
        audio::sound().race_pause(false);
        if (log_) log_info("race: menu closed tick=%llu", static_cast<unsigned long long>(clock_));
    }
}

void GarageScene::use_options(const game::RacePause::Values& v) {
    vibration_on_ = v.vibration;
    audio::sound().set_levels(v.music, v.effects);
    save_->set_options(v.music, v.effects, v.vibration);
}

void GarageScene::finish_battle(bool win, int64_t L) {
    if (theater_race_) {
        // Nothing of the save changes; the list comes back as it was.
        close_race();
        theater_race_ = false;
        const int64_t first = L + load_waits::frames(1, 1);
        info_on_ = true;
        info_.first = first;
        info_.leave = -1;
        info_.rival.back_to_list(first);
        rival_car_ = false;
        info_.keep(L);
        info_pad_.reset();
        if (log_) log_info("theater: back to the list of the rivals (label %lld)", static_cast<long long>(first));
        return;
    }
    if (sponsor_race_) {
        sponsor_result_sponsor_ = battle_rival_id_ - 0x18D;
        sponsor_result_kind_ = tieup::apply_sponsor_result(*save_, sponsor_result_sponsor_, battle_rival_id_, win);
        close_race();
        restore_car();
        sponsor_race_ = false;
        sponsor_race_exit_ = L + load_waits::frames(1, 1);
        art_.kit().cars_changed();
        return;
    }
    if (category_race_) {
        leave_category_race(L, false);
        return;
    }
    if (practice_race_) {
        if (record_race_) store_record();
        if (battle_result_.item() == 1) retry_practice(L);
        else leave_practice(L);
        return;
    }
    if (parking_battle_ && battle_rival_id_ >= 0 && dev_battle_id_ < 0) {
        const auto& sp = battle_.sp();
        const uint8_t* raw = art_.info().rivals().raw_row(battle_rival_id_);
        const int mark = raw ? (raw[0x17D] & 15) : 0;
        const int wins_before = save_->usable() ? RivalTable::wins(*save_, battle_rival_id_) : 0;
        const int k = raw ? static_cast<int>(raw[0x48]) : -1;
        int cur_level = 1;
        if (save_->usable()) {
            const game::day_impl::Sys s(save_->sys);
            cur_level = game::day_impl::current_level(s);
        }
        std::vector<WonItem> won;
        apply_battle_result(*save_, art_.info().rivals(), dealer_data_,
                            {battle_rival_id_, win, sp.sp[0], static_cast<uint32_t>(battle_hud_state_.battle_kind), sp.power_diff, sp.distance_km}, parking_rng_, won);
        art_.kit().cars_changed();
        notice_course_ = parking_.course;
        notice_area_ = parking_.area;
        if (win && wins_before == 0 && mark >= 9 && mark <= 12) {
            close_race();
            audio::sound().music(audio::kSongNone, 0);
            std::vector<std::string> paths;
            if (mark == 9) {
                if (k >= 0 && k < 11) {
                    char p[64];
                    std::snprintf(p, sizeof(p), "MOV/MV0/04_CLA%02d.PSS", k + 1);
                    paths.emplace_back(p);
                }
                if (game::day_impl::course_level(k) == cur_level && cur_level >= 1 && cur_level <= 3) {
                    char p[64];
                    std::snprintf(p, sizeof(p), "MOV/MV1/05_IM%02d.PSS", cur_level);
                    paths.emplace_back(p);
                }
            } else if (mark == 10) {
                paths = {"MOV/MV1/07_BED01.PSS", "MOV/MV1/08_STF01.PSS"};
            } else if (mark == 11) {
                paths = {"MOV/MV1/07_BED03.PSS", "MOV/MV1/08_STF01.PSS"};
            } else if (mark == 12) {
                paths = {"MOV/MV1/07_BED02.PSS", "MOV/MV1/08_STF02.PSS"};
            }
            log_info("parking: boss beaten, films then day HOME");
            film_next_ = FilmNext::kDayHome;
            film_.open(*game_, std::move(paths), L + load_waits::frames(75, 1));
            return;
        }
        leave_race(L);
        if (!won.empty()) {
            notice_on_ = true;
            notice_.open(L + load_waits::frames(BattleNotice::kNoticeAfterRace, modesel::kDisplayLag + 2) - modesel::kDisplayLag - 1, std::move(won));
            notice_log_ = {};
            begin_notice_page();
            return;
        }
        const int64_t first = L + load_waits::frames(107, modesel::kDisplayLag + 2) - modesel::kDisplayLag - 1;
        open_parking_after_battle(first);
        return;
    }
    leave_race(L);
}

void GarageScene::film_done(int64_t L) {
    const FilmNext next = film_next_;
    film_next_ = FilmNext::kNone;
    if (next == FilmNext::kGoPassMenu) {
        const int64_t first = L + load_waits::frames(184, 1);
        go_pass_on_ = true;
        go_pass_log_ = {};
        go_pass_.practice_in_len = practice_lens_.gp_in;
        go_pass_.practice_out_len = practice_lens_.gp_out;
        go_pass_.open_from_parking(first, *save_, film_course_);
        const bool day = save_->usable() && save_->u8(0xD14) == 0;
        if (day) go_pass_.menu_cursor = 0;   // as after the course page by day
        audio::sound().music(rival_waits() ? audio::kSongRivalWaits : day ? audio::kSongHomeDay : audio::kSongHomeNight, 0,
                             static_cast<int>(first - L) + 16);
    } else if (next == FilmNext::kStartBattle) {
        film_black_to_ = L + 1;
        start_race(L, L + 1);
    } else if (next == FilmNext::kDayHome) {
        if (parking_rng_ == 0) {
            parking_rng_ = static_cast<uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count());
            if (parking_rng_ == 0) parking_rng_ = 1u;
        }
        if (save_) game::advance_day(*save_, parking_rng_, *game_);
        go_pass_on_ = false;
        parking_on_ = false;
        notice_on_ = false;
        practice_on_ = false;
        practice_race_ = false;
        if (r_) parking_3d_.unload(*r_);
        film_home_at_ = L + load_waits::frames(85, 1);
        const bool day = save_->usable() && save_->u8(0xD14) == 0;
        audio::sound().music(rival_waits() ? audio::kSongRivalWaits : day ? audio::kSongHomeDay : audio::kSongHomeNight, 0,
                             static_cast<int>(film_home_at_ - L) + 16);
    }
}

void GarageScene::open_parking_after_battle(int64_t first) {
    parking_on_ = true;
    parking_log_ = {};
    parking_from_ = first;
    parking_.open_after_battle(first, notice_course_, notice_area_, *save_);
    if (log_) log_info("parking: after the battle, area %d from label %lld", notice_area_, static_cast<long long>(first));
}

// The car or the prize of a page is read while the ring turns.
void GarageScene::begin_notice_page() {
    const WonItem& it = notice_.item();
    if (log_) log_info("notice: kind %d value %d from label %lld", static_cast<int>(it.kind), it.value, static_cast<long long>(notice_.from));
    if (it.kind != WonItem::Kind::kCar) return;
    dealer_ring_from_ = notice_.from;
    dealer_ring_first_ = true;
    dealer_ring_ready_ = -1;
    dealer_car_wait_until_ = notice_.from + load_waits::frames(BattleNotice::kCarRead, 1);
    saveio::SaveData sv = save_with_car(it.value);
    dealer_silent_load_ = std::async(std::launch::async, [this, sv = std::move(sv)] {
        std::string err;
        return Garage3D::read_car(toc_, *game_, sv, err);
    });
    save_generation_ = save_->generation - 1;   // GARAGE reads its own car again
}

void GarageScene::tick_notice(int64_t L, const PadFrame& in) {
    if (notice_.out >= 0 && notice_.last() && L >= notice_.end()) {
        notice_on_ = false;
        dealer_ring_from_ = dealer_ring_ready_ = dealer_turn_from_ = dealer_car_wait_until_ = -1;
        if (notice_to_category_) {
            notice_to_category_ = false;
            const int64_t first = notice_.next_from();
            category_on_ = true;
            category_log_ = {};
            if (notice_to_gym_) {
                category_.open_gymkhana_after_race(first, category_race_ev_.course, category_race_gym_level_, category_race_ev_.kind == 8 ? 1 : 0, *save_, category_lens_);
            } else {
                category_.open_after_race(first, category_race_ev_.course, category_race_screen_type_,
                                          category_race_index_, category_table_, *save_, category_lens_);
                category_.settled = true;
            }
            const bool day = save_->usable() && save_->u8(0xD14) == 0;
            audio::sound().music(rival_waits() ? audio::kSongRivalWaits : day ? audio::kSongHomeDay : audio::kSongHomeNight,
                                 0, static_cast<int>(first - L) + 16);
        } else {
            open_parking_after_battle(notice_.next_from());
        }
        return;
    }
    if (notice_.update(L)) begin_notice_page();
    if (notice_.ready < 0 && L >= notice_.from) {
        if (notice_.item().kind == WonItem::Kind::kPrize) {
            if (L >= notice_.from + load_waits::frames(BattleNotice::kPrizeRead)) notice_.ready = L;
        } else if (dealer_ring_ready_ >= 0 || !g3d_ok_) {
            notice_.ready = L;
        }
    }
    if (notice_.tick(L, in.triggered) != BattleNotice::Event::kNone) audio::sound().cue(audio::kCueOk);
    notice_log_.keep(L, notice_);
}

void GarageScene::draw_notice(int64_t L, GsBatch& gs) {
    const BattleNotice& v = notice_log_.at(L, notice_);
    if (L < v.from || (v.out >= 0 && L >= v.end())) {
        gs.clear_target(fb_);
        return;
    }
    const bool car = v.item().kind == WonItem::Kind::kCar, prize = v.item().kind == WonItem::Kind::kPrize;
    const int64_t cover_from = v.ready >= 0 ? v.ready + load_waits::frames(BattleNotice::kPrizeHold) : INT64_MAX;
    const double cover = !prize || L < cover_from ? 1.0 : art_.car_select().cover_alpha(art_.kit(), L - cover_from);
    const auto under = [&](const GpuTexture& target) {
        std::vector<GsDraw> d;
        BattleNoticeArt::backdrop(art_.kit(), L, v, target, d, 1.0 - cover);
        for (const GsDraw& e : d) emit_draw(e, gs);
    };
    gs.clear_target(fb_);
    std::vector<GsDraw> ui;
    if (car) {
        update_dealer_car(L);
        const bool ready = dealer_ring_ready_ >= 0 && L >= dealer_ring_ready_;
        if (g3d_ok_ && car_ok_ && ready) {
            use_reflection(Garage3D::kRoomNotice);
            g3d_.emit(gs, modelxf::turntable_yaw_deg(static_cast<int>(L - dealer_turn_from_ + BattleNotice::kTurnLead)), kStageAll, [&]() { under(g3d_.target()); });
            composite_3d(gs);
        } else {
            under(fb_);
        }
        const double hide = ready ? art_.car_select().cover_alpha(art_.kit(), L - dealer_ring_ready_) : 0.0;
        if (hide > 0.0) {
            BattleNoticeArt::backdrop(art_.kit(), L, v, fb_, ui, 0.0);
            for (GsDraw& d : ui)
                for (GsVtx& p : d.verts) p.a = static_cast<int32_t>(std::floor(p.a * hide + 0.5));
        }
        art_.car_select().loading(art_.kit(), L, dealer_ring_from_, dealer_ring_ready_, fb_, ui, false, true);
    } else {
        under(fb_);
        if (prize) {
            if (v.ready >= 0) draw_prize_model(L, gs, v.item().value, true, v.ready, cover_from);
            art_.car_select().loading(art_.kit(), L, v.from, v.ready >= 0 ? cover_from : -1, fb_, ui, false, true);
        }
    }
    BattleNoticeArt::draw(art_.kit(), L, v, art_.car_pages().catalog().parts(), dealer_data_, fb_, ui);
    for (const GsDraw& d : ui) emit_draw(d, gs);
}

// Back to GO PASS, on its menu.
void GarageScene::retry_practice(int64_t L) {
    close_race();
    practice_load_at_ = L + 1 + load_waits::frames(82, 0);   // the same race once more
}

void GarageScene::start_replay(int64_t L) {
    if (!kept_) kept_ = std::make_unique<KeptRace>(KeptRace{battle_, battle_result_, battle_hud_state_, race_hud_state_});
    replay_ = true;
    replay_at_ = 0;
    replay_goal_ = -1;
    replay_view_ = 2;
    audio::sound().race_end();
    start_race(L, L + 1);
    battle_result_.set_replay();
    driver_view_.reset(false);
    race_hud_state_.seat = race_hud_state_.mirror = false;
    load_replay_cameras();
    replay_cam_.reset(replay_pick_);
    if (log_) log_info("replay: from tick=%llu, %zu steps", static_cast<unsigned long long>(clock_), record_.size());
}

void GarageScene::load_replay_cameras() {
    if (replay_cam_.loaded()) return;   // the same cameras until the race is left
    std::string err;
    if (replay_cam_.load(*game_, replay_course_, battle_.road(), err)) replay_pick_ = replay_cam_.pick(static_cast<uint32_t>(clock_));
    else log_info("replay: %s", err.c_str());
}

void GarageScene::start_file(const game::CourseSelect& sel, const game::BattleSetup& bs, bool practice) {
    file_ = replayio::Race{};
    speed_sum_ = 0.0;
    const saveio::SaveData& save = art_.kit().save();
    if (!save.usable()) return;
    file_.course = sel.course;
    file_.dir = sel.dir;
    file_.weather = sel.weather;
    file_.night = sel.night;
    file_.start_entry = sel.start_entry;
    file_.goal_entry = sel.goal_entry;
    file_.ca_open = sel.ca_open;
    file_.practice = practice;
    file_.kind = practice ? (practice_.kind == 1 ? 1u : 2u) : bs.battle_kind;
    const uint8_t* own = save.car_record();
    file_.cars.push_back({std::vector<uint8_t>(own, own + game::kSaveCarBytes), false, !race_hud_state_.mt, 12000});
    if (!practice) {
        if (!bs.solo) file_.cars.push_back({std::vector<uint8_t>(bs.rival_record.begin(), bs.rival_record.end()), true, true, 12000});
        file_.rival_id = bs.rival_id;
        file_.ability = bs.ability;
        file_.speed_factor = bs.speed_factor;
        if (bs.limit_ticks >= 0) file_.limit_ms = bs.limit_ticks * 1000 / 60;
        file_.target_points = std::max(bs.target_points, 0);
        if (const uint8_t* row = art_.info().rivals().raw_row(bs.rival_id)) file_.mark = row[0x17D] & 15u;
    }
}

// One step of the file; n counts from the start of the line-up, GO = 210. ended: the race was over before this step.
void GarageScene::record_step(int64_t n, const PadFrame& in, bool ended) {
    if (file_.cars.empty()) return;
    if (!ended) file_.end_step = static_cast<uint32_t>(file_.steps.size()) + 1;
    else if (file_.steps.size() >= file_.end_step + kStepsAfterEnd) return;
    const game::CarPhysicsState& st = player_car().state();
    replayio::Step s;
    if (ended) {
        s.brake = s.handbrake = 255;
        s.type = 2;   // the steering is that of the computer
    } else {
        const auto level = [](float x) { return static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(x * 255.0f)), 0, 255)); };
        s.throttle = level(st.throttle);
        // The car holds its brake up to GO; the file has the pedal from GO on (SEEN: 210 in four files of the original).
        s.brake = n < 210 ? 255 : n == 210 && game::drive_input(in, drive_setup_).brake <= 0.0f ? 0 : level(st.brake);
        s.handbrake = level(st.handbrake);
    }
    s.steer = replayio::steer_byte(st.steer_pad);
    const auto edge = [&](int f, uint16_t bit) { if (game::edge(in, drive_setup_, f)) s.buttons |= bit; };
    const auto held = [&](int f, uint16_t bit) { if (game::held(in, drive_setup_, f)) s.buttons |= bit; };
    edge(11, replayio::kShiftUp);
    edge(10, replayio::kShiftDown);
    held(11, replayio::kShiftHeld);
    held(10, replayio::kShiftHeld);
    edge(6, replayio::kView);
    held(15, replayio::kLookBack);
    held(12, replayio::kPassing);
    held(7, replayio::kReverse);
    edge(14, replayio::kLight);
    file_.steps.push_back(s);
    if (ended || n < 210) return;
    const float kmh = st.speed_ms * 3.6f;
    file_.max_kmh = std::max(file_.max_kmh, kmh);
    if ((n - 210) % 60 == 59) {
        speed_sum_ += kmh;
        ++file_.samples;
    }
}

void GarageScene::open_replay_save(int64_t L, bool ghost) {
    load_replay_cameras();
    replay_bytes_.clear();
    replayio::Preview own;
    const saveio::SaveData& save = art_.kit().save();
    if (save.usable() && !file_.cars.empty()) {
        const game::BattleSpState& sp = battle_.sp();
        file_.won = sp.player_won;
        for (size_t i = 0; i < file_.cars.size(); ++i) file_.cars[i].sp = sp.sp[i];
        file_.time_ms = sp.goal_ms >= 0 ? sp.goal_ms : sp.clock_ticks * 1000 / 60;
        file_.mean_kmh = file_.samples > 0 ? static_cast<float>(speed_sum_ / file_.samples) : 0.0f;
        file_.distance_km = sp.distance_km;
        file_.power_diff = file_.cars.size() > 1 ? sp.power_diff : 0.0f;
        file_.gap_m = file_.cars.size() > 1 ? battle_hud_state_.gap_m : 0.0f;
        file_.days = save.days();
        file_.cp_k = save.cp_k();
        for (int i = 0; i < 2; ++i) file_.nick[i] = static_cast<uint8_t>(save.nick_word(i));
        if (record_race_) {
            const game::RecordRun run = record_run();
            file_.record = true;
            file_.practice = false;
            file_.kind = run.kind == 1 ? 1 : 2;
            file_.nick[0] = file_.nick[1] = 0;
            file_.category = run.category;
            file_.hits = run.hits;
            file_.points = battle_result_.record_info().points;
            file_.loss_ms = run.loss_ms;
            file_.sections = run.sections;
            const game::RecordTarget target = game::record_target(*game_, run.course, run.dir);
            std::copy(target.row, target.row + 6, file_.targets);
            file_.tour = tour_race_;
        }
        const std::time_t now = std::time(nullptr);
        if (const std::tm* t = std::localtime(&now)) {
            const int v[6] = {std::min(t->tm_sec, 59), t->tm_min, t->tm_hour, t->tm_mday, t->tm_mon + 1, t->tm_year - 100};
            for (int i = 0; i < 6; ++i) file_.date[i] = static_cast<uint8_t>(v[i]);
        }
        const uint32_t pick[5] = {replay_pick_.parts[0], replay_pick_.parts[1], static_cast<uint32_t>(replay_pick_.line_up),
                                  static_cast<uint32_t>(replay_pick_.start), static_cast<uint32_t>(replay_pick_.end)};
        std::copy(pick, pick + 5, file_.cameras);
        std::string err;
        if (!replayio::build(*game_, file_, replay_bytes_, err)) log_info("replay: no file: %s", err.c_str());
        else replayio::parse(replay_bytes_, own);
    }
    replay_save_.open(L, own, ghost);
}

void GarageScene::tick_replay_save(int64_t L, const PadFrame& in) {
    replay_save_.update(L, in);
    if (replay_save_.wants_list()) {
        replay_save_.set_list(replayio::list(saveio::save_root(memcard_, memcard_write_, game_dir_), replayio::set_of(replay_save_.own, replay_save_.ghost), replay_save_.own));
    } else if (replay_save_.wants_write()) {
        const std::string root = saveio::save_root(memcard_, memcard_write_, game_dir_);
        std::string backup, err = "no recorded race";
        const bool ok = !replay_bytes_.empty() && replayio::write(root, *game_, replay_save_.slot(), replay_bytes_, backup, err, replay_save_.ghost);
        if (ok) log_info("replay: number %d written to %s, backup %s", replay_save_.slot() + 1, root.c_str(), backup.empty() ? "(none)" : backup.c_str());
        else log_info("replay: saving FAILED (%s)", err.c_str());
        replay_save_.written(ok);
    }
    if (replay_save_.finished(L)) {
        replay_save_.close();
        battle_result_.reopen();
    }
}

void GarageScene::end_replay() {
    if (log_) log_info("replay: end tick=%llu", static_cast<unsigned long long>(clock_));
    if (kept_) {
        battle_ = kept_->battle;
        battle_result_ = kept_->result;
        battle_hud_state_ = kept_->bhud;
        race_hud_state_ = kept_->hud;
        kept_.reset();
    }
    replay_ = again_ = false;
    category_result_set_ = true;
    retire_at_ = -1;
    pause_.reset();
    hist_.clear();
    audio::sound().race_end();
    battle_result_.reopen();
}

void GarageScene::drop_replay() {
    replay_ = again_ = false;
    record_.clear();
    kept_.reset();
    replay_save_.close();
    replay_cam_ = game::ReplayCamera{};
}

void GarageScene::leave_practice(int64_t L) {
    close_race();
    practice_race_ = false;
    audio::sound().loop_cue(audio::kCueCapRise, false);
    if (record_race_) {
        restore_car();
        record_race_ = false;
        if (tour_race_) {
            leave_tour_race(L);
            return;
        }
        record_race_exit_ = L + load_waits::frames(1, 1);
        return;
    }
    const int64_t first = L + load_waits::frames(300, modesel::kDisplayLag + 2) - modesel::kDisplayLag - 1;
    go_pass_on_ = true;
    go_pass_log_ = {};
    go_pass_.practice_in_len = practice_lens_.gp_in;
    go_pass_.practice_out_len = practice_lens_.gp_out;
    go_pass_.open_from_parking(first, *save_, practice_.course);   // SEEN pr8: the menu, on ENTER PARKING
    const bool day = save_->usable() && save_->u8(0xD14) == 0;
    audio::sound().music(rival_waits() ? audio::kSongRivalWaits : day ? audio::kSongHomeDay : audio::kSongHomeNight, 0, static_cast<int>(first - L) + 16);
    if (log_) log_info("practice: left tick=%llu, GO PASS from label %lld", static_cast<unsigned long long>(clock_), static_cast<long long>(first));
}

void GarageScene::close_race() {
    audio::sound().race_end();
    if (r_) {
        if (hud_ready_) race_hud_.unload(*r_);
        if (battle_hud_ready_) battle_hud_.unload(*r_);
        if (rival_g3d_ok_) rival_g3d_.unload(*r_);
        if (course_.loaded()) course_.unload(*r_);
    }
    course_ = race::RaceCourse{};
    race_hud_ = race::RaceHud{};
    battle_hud_ = race::BattleHud{};
    battle_hud_state_ = race::BattleHudState{};
    battle_result_.reset();
    rival_g3d_ = Garage3D{};
    if (g3d_ok_ && r_ && game_) g3d_.set_night_plate(*r_, toc_, *game_, art_.kit().save(), false);
    rival_lamps_ = {};
    arrows_ = game::CornerArrows{};
    hud_ready_ = battle_hud_ready_ = rival_g3d_ok_ = race_ready_ = phys_ready_ = battle_on_ = false;
    dev_battle_id_ = -1;
    parking_battle_ = false;
    battle_rival_id_ = -1;
    battle_ = game::Battle{};
    car_phys_.set_collision(nullptr);
    race_first_ = retire_at_ = -1;
    hist_.clear();
    pause_.reset();
    drop_replay();
}

void GarageScene::leave_category_race(int64_t L, bool retired) {
    const bool won = battle_.sp().player_won;
    const bool was_gym = category_race_gym_;
    const int gym_lv = category_race_gym_level_;
    const int gym_mode = category_race_ev_.kind == 8 ? 1 : 0;
    const int32_t points = was_gym ? battle_.gym_points() : battle_.ca().total();
    const int64_t time_frames = battle_.sp().clock_ticks;
    const int32_t sponsor_bonus = category_race_sponsor_bonus_;
    close_race();
    category_race_ = false;
    category_race_gym_ = false;
    category_result_set_ = false;
    retired_result_ = false;
    audio::sound().loop_cue(audio::kCueCapRise, false);

    const int rnk = game::category_rank(category_race_ev_, won, retired, points, time_frames);
    std::vector<WonItem> won_items;
    const game::CategoryAward aw = was_gym
        ? game::gymkhana_apply_award(*save_, category_table_, category_race_ev_, category_race_ev_.course, gym_lv, gym_mode == 1, rnk, sponsor_bonus)
        : game::category_apply_award(*save_, category_table_, category_race_table_, category_race_index_, rnk, sponsor_bonus, dealer_data_, won_items);
    if (was_gym && aw.level_up) won_items.push_back({WonItem::Kind::kLevel, aw.new_level});   // the other races add it themselves
    if (!won_items.empty()) art_.kit().cars_changed();
    log_info("category: rank=%d won=%d retired=%d pts=%d frames=%lld award cp=%d bonus=%d c_exp=%d lv=%d%s",
             rnk, won ? 1 : 0, retired ? 1 : 0, points, static_cast<long long>(time_frames),
             aw.cp_prize, aw.sponsor_bonus, aw.c_exp_added, aw.new_level, aw.level_up ? " LEVEL_UP" : "");

    if (!won_items.empty()) {
        notice_on_ = true;
        notice_to_category_ = true;
        notice_to_gym_ = was_gym;
        notice_.open(L + load_waits::frames(BattleNotice::kNoticeAfterRace, modesel::kDisplayLag + 2) - modesel::kDisplayLag - 1, std::move(won_items));
        notice_log_ = {};
        begin_notice_page();
        return;
    }

    const int64_t first = L + load_waits::frames(1, 1);
    category_on_ = true;
    category_log_ = {};
    if (was_gym) {
        category_.open_gymkhana_after_race(first, category_race_ev_.course, gym_lv, gym_mode, *save_, category_lens_);
    } else {
        category_.open_after_race(first, category_race_ev_.course, category_race_screen_type_,
                                  category_race_index_, category_table_, *save_, category_lens_);
    }
    const bool day = save_->usable() && save_->u8(0xD14) == 0;
    audio::sound().music(rival_waits() ? audio::kSongRivalWaits : day ? audio::kSongHomeDay : audio::kSongHomeNight,
                         0, static_cast<int>(first - L) + 16);
}

void GarageScene::leave_race(int64_t L) {
    if (category_race_) {
        leave_category_race(L, true);
        return;
    }
    if (practice_race_) {
        leave_practice(L);
        return;
    }
    close_race();
    // Black until the tiles of TEST RUN; one label is enough without the loading time of the original.
    const int64_t first = L + load_waits::frames(107, modesel::kDisplayLag + 2) - modesel::kDisplayLag - 1;
    test_.after_race(L, first);
    const bool day = save_->usable() && save_->u8(0xD14) == 0;
    audio::sound().music(rival_waits() ? audio::kSongRivalWaits : day ? audio::kSongHomeDay : audio::kSongHomeNight, 0, static_cast<int>(first - L) + 16);
    if (log_) log_info("race: left tick=%llu, TEST RUN from label %lld", static_cast<unsigned long long>(clock_), static_cast<long long>(first));
}

void GarageScene::step_race(int64_t n, const PadFrame& in) {
    race_stepped_ = true;
    // Release of the car (N -> 1st) at rule counter 210 (= GO). The needle of the PCSX2 recording starts to fall on the
    // frame that matches n = 210.
    const bool go = (n >= 210);
    if (go && !phys_go_logged_) {
        phys_go_logged_ = true;
        if (log_) log_info("race: GO at tick=%llu (n=%lld)", static_cast<unsigned long long>(clock_),
                           static_cast<long long>(n));
    }
    if (phys_ready_) {
        game::CarInput cin = game::drive_input(in, drive_setup_);
        cin.automatic = !race_hud_state_.mt;
        // Shift buttons reach the car one frame later than the analogue axes (oracle: shift step = press vsync + 2,
        // throttle 0.07 one step after the R2 press), so the state of the previous tick is used.
        if (cin.automatic) {
            cin.shift_hold = shift_hold_prev_;
        } else {
            cin.cross_up = shift_up_edge_prev_;
            cin.square_down = shift_down_edge_prev_;
        }
        shift_up_edge_prev_ = game::edge(in, drive_setup_, 11);
        shift_down_edge_prev_ = game::edge(in, drive_setup_, 10);
        shift_hold_prev_ = game::held(in, drive_setup_, 11) || game::held(in, drive_setup_, 10);
        if (!replay_) {
            if (!battle_on_ || !battle_result_.result_active()) record_.push_back(cin);
        } else {
            cin = replay_at_ < record_.size() ? record_[replay_at_] : game::CarInput{};
            ++replay_at_;
        }
        const bool hold = player_car().state().idle_frames >= 60;   // brake hold of the previous step
        const bool ended = battle_on_ && battle_.sp().ended;
        if (battle_on_) battle_.step(cin, go);
        else car_phys_.step(cin, go);
        if (battle_on_ && !replay_) record_step(n, in, ended);
        if (replay_) {
            const bool was_seat = replay_view_ == 0;
            if (game::edge(in, drive_setup_, 6)) replay_view_ = (replay_view_ + 1) % 3;
            driver_view_.step(false, was_seat != (replay_view_ == 0), player_car_mut());
            const game::AiCarView& v = battle_.view(0);
            const auto at = player_car().body_origin();
            const float pos[3] = {at.x.v, at.y.v, at.z.v};
            if (battle_.solo() && battle_.sp().ended) ++replay_goal_;
            if (replay_cam_.loaded()) replay_cam_.step(n, replay_goal_, pos, player_car().state().rot, v.course_idx, v.course_frac);
        } else {
            driver_view_.step(game::held(in, drive_setup_, 15), game::edge(in, drive_setup_, 6), player_car_mut());
        }
        {
            const game::CarPhysicsState& s = player_car().state();
            const auto along = [&s](int row) { return s.vel[0] * s.rot[row] + s.vel[1] * s.rot[row + 1] + s.vel[2] * s.rot[row + 2]; };
            lens_.step(along(0), along(6), s.speed_ms * 3.6f);
        }
        race_hud_state_.seat = driver_view_.view().seat();
        race_hud_state_.handbrake = player_car().state().handbrake > 0.0f && !(battle_on_ && battle_.sp().ended);   // the car that stops by itself lights no lamp (SEEN pr5)
        race_hud_state_.mirror = course_.mirror_on() && driver_view_.view().driver && !driver_view_.view().back;
        step_smoke();
        if (go && vibration_on_ && !replay_) vibration_ = race_vibration_.step(player_car().state(), player_car().body_origin());

        const game::CarPhysicsState& st = player_car().state();
        const auto org = player_car().body_origin();
        const float org3[3] = {org.x.v, org.y.v, org.z.v};
        const race::RaceCamera& rc = course_.start_camera();
        audio::Listener ear = audio::chase_listener(org3, st.rot, st.cam_q, rc.follow_back, rc.follow_up, rc.hub_drop);
        if (const game::ViewState& view = driver_view_.view(); view.seat()) {
            double pos[3], rot[9], eye[3], target[3];
            for (int i = 0; i < 3; ++i) pos[i] = org3[i];
            for (int i = 0; i < 9; ++i) rot[i] = st.rot[i];
            game::seat_camera(rc.seat, view, pos, rot, eye, target);
            for (int i = 0; i < 3; ++i) {
                ear.eye[i] = static_cast<float>(eye[i]);
                ear.target[i] = static_cast<float>(target[i]);
                ear.up[i] = st.rot[3 + i];
            }
            ear.seat = true;
        }
        audio::sound().race_tick(n, st, player_car().spec(), ear);
        // phys+0x40 (length of the displacement velocity), truncated to km/h.
        race_hud_state_.speed_kmh = static_cast<int>(st.speed_ms * 3.6f);
        race_hud_state_.gear = st.gear > 0 && player_car().spec().gear_count == 1 ? 9 : st.gear;
        race_hud_state_.throttle = st.throttle;
        if (course_.cones().any()) {
            race_hud_state_.plan = true;
            course_.cones().plan(org.x.v, org.z.v, race_hud_state_.plan_at);
            race_hud_state_.plan_deg = std::atan2(st.rot[0], -st.rot[2]) * 180.0 / 3.14159265358979323846;   // the plan has -z up
            if (battle_on_ && battle_.gymkhana()) {
                int ga = 0, gb = 0;
                float yaw_deg = 0.0f;
                if (battle_.gym().current_gate(ga, gb) && ga >= 0 && gb >= 0 && ga < 25 && gb < 25 &&
                    game::gymkhana_arrow_yaw(ga, gb, yaw_deg)) {
                    const float* pa = course_.cones().grid_point(ga);
                    const float* pb = course_.cones().grid_point(gb);
                    const float mid[3] = {0.5f * (pa[0] + pb[0]), 0.5f * (pa[1] + pb[1]), 0.5f * (pa[2] + pb[2])};
                    course_.set_gate_arrow(true, mid, yaw_deg);
                } else {
                    course_.set_gate_arrow(false, nullptr, 0.0f);
                }
            } else {
                course_.set_gate_arrow(false, nullptr, 0.0f);
            }
        }
        if (has_wrong_way_) wrong_way_.step(st.speed_ms * 3.6f, st.vel, arrows_.direction());
        if (wrong_way_.beep() && !replay_) audio::sound().cue(audio::kCueWrongWay);
        race_hud_state_.wrong_way = wrong_way_.age();
        arrows_.step(org.x.v, org.z.v, st.speed_ms * 3.6f, wrong_way_.on(), wrong_way_.age() >= 0);
        if (arrows_.has_tunnel()) audio::sound().tunnel(arrows_.in_tunnel());
        race_hud_state_.arrows = arrows_.shown();
        race_hud_state_.tach_deg = race::step_meter(race_hud_state_.tach_deg, st.rpm, 0.0, race::tach_max_rpm(player_car().spec().tach_type), -114.0, 127.0, 10.0);
        race_hud_state_.speed_deg = race::step_meter(race_hud_state_.speed_deg, st.speed_ms * 3.6, 0.0, race::speed_dial_max(player_car().spec().speed_dial), -181.0, 40.0, 5.0);
        race_hud_state_.boost_deg =
            race::step_meter(race_hud_state_.boost_deg, st.boost_bar - 1.0f, -1.0, 2.0, -180.0, 90.0, 10.0);
        // Tail-lamp brake intensity (FUN_0013AE20): +0.2/frame while the brake input byte is nonzero, -0.2 when zero.
        // The input byte is L2, or the auto-brake hold (FUN_001BDCF0: 60 frames without a throttle below 3 km/h -> brake 1.0, also
        // after GO, so the lamps stay lit at a standstill); the previous step's throttle releases it (oracle: throttle 0.07
        // at vsync 4501, brake byte 0 at 4502). Before GO the hold brake is on.
        // The reversing lamps (bit 0x80, gear -1) use the same ramp.
        const bool brake_on = !go || cin.brake > 0.0f || hold;
        lamps_.brake = std::clamp(lamps_.brake + (brake_on ? 0.2f : -0.2f), 0.0f, 1.0f);
        lamps_.reverse = std::clamp(lamps_.reverse + (st.gear < 0 ? 0.2f : -0.2f), 0.0f, 1.0f);
        // hud+0x5C = mean tyre wear, hud BRAKE bar = heat of the brakes (CarPhysics).
        race_hud_state_.tire_frac = st.tyre_wear;
        race_hud_state_.brake_frac = st.brake_heat / 100.0f;
        if (battle_on_) {
            battle_hud_.step_trails(battle_, pause_.holds());
            const game::BattleSpState& sp = battle_.sp();
            const game::AiCarView& pv = battle_.view(0);
            const game::AiCarView& rv = battle_.view(1);
            const game::CarPhysicsState& rst = battle_.car(1).state();
            battle_hud_state_.sp[0] = sp.sp[0];
            battle_hud_state_.sp[1] = sp.sp[1];
            battle_hud_state_.trail[0] = battle_hud_.trail(0);
            battle_hud_state_.trail[1] = battle_hud_.trail(1);
            if (race_hud_state_.sp >= 0.0) {
                race_hud_state_.sp = std::max(0.0, sp.sp[0] / 12000.0);
                race_hud_state_.sp_trail = std::max(0.0, battle_hud_.trail(0) / 12000.0);
            }
            battle_hud_state_.dist[0] = pv.dist;
            battle_hud_state_.dist[1] = rv.dist;
            battle_hud_state_.race_length = battle_.race_length();
            battle_hud_state_.gap_m = pv.dist - rv.dist;
            race::BattleHud::step_warnings(battle_hud_state_);
            battle_hud_state_.clock_ticks = sp.clock_ticks;
            battle_hud_state_.goal_ms = sp.goal_ms;
            if (battle_on_ && battle_.gymkhana()) {
                race_hud_state_.gym_next_gate = battle_.gym().next();
                race_hud_state_.gym_points = battle_.gym_points();
            }
            if (battle_on_ && battle_.next_cap_mark() > 0) race_hud_state_.next_cap = battle_.next_cap_mark();
            if (race_hud_state_.caps && !replay_) {
                const bool rose = race_hud_state_.ca.rising();
                race_hud_state_.ca.tick(battle_.ca(), sp.ended);
                battle_hud_state_.points = battle_.ca().total();
                using Sound = game::CaView::Sound;
                if (race_hud_state_.ca.sound == Sound::kAction) audio::sound().cue(audio::kCueCapIn);
                if (race_hud_state_.ca.sound == Sound::kGood) audio::sound().cue(audio::kCueCapGood);
                if (race_hud_state_.ca.sound == Sound::kLost) audio::sound().cue(audio::kCueCapLost);
                if (race_hud_state_.ca.rising() != rose) audio::sound().loop_cue(audio::kCueCapRise, !rose);
            }
            race_hud_state_.loss_ms = sp.loss_ms;
            race_hud_state_.hits = sp.hits;
            if (tour_race_) race_hud_state_.sections = sp.sections;
            race_hud_state_.check = 0;
            if (record_race_ && !sp.ended && !sp.sections.empty()) {   // CHECK POINT n for 60 ticks
                int64_t end_ms = 0;
                for (int64_t s : sp.sections) end_ms += s;
                const size_t n = sp.sections.size();
                const auto& best = record_request_.best_parts;   // LOSS TIME comes first
                const std::vector<int64_t>& done = record_request_.kind == 1 ? sp.cap_sections : sp.sections;
                if (sp.clock_ticks - (end_ms * 60 + 999) / 1000 < 60) {
                    race_hud_state_.check = static_cast<int>(n);
                    race_hud_state_.check_ms = done.back();
                    race_hud_state_.check_best = n < best.size();
                    race_hud_state_.check_diff = race_hud_state_.check_best ? done.back() - best[n] : 0;
                }
            }
            if (battle_.solo()) race_hud_state_.time_ms = sp.goal_ms >= 0 ? sp.goal_ms : sp.clock_ticks * 1000 / 60;
            for (int i = 0; i < 3; ++i) {
                battle_hud_state_.player_pos[i] = pv.pos[i];
                battle_hud_state_.rival_pos[i] = rv.pos[i];
            }
            for (int i = 0; i < 9; ++i) {
                battle_hud_state_.player_rot[i] = st.rot[i];
                battle_hud_state_.rival_rot[i] = rst.rot[i];
            }
            battle_hud_state_.ended = sp.ended;
            battle_hud_state_.player_won = sp.player_won;
            const bool r_brake = go && ((!battle_.solo() && sp.ended) || battle_.rival_brakes() || rst.held);   // dark while it waits for GO (SEEN gp2)
            rival_lamps_.brake = std::clamp(rival_lamps_.brake + (r_brake ? 0.2f : -0.2f), 0.0f, 1.0f);
            rival_lamps_.reverse = std::clamp(rival_lamps_.reverse + (rst.gear < 0 ? 0.2f : -0.2f), 0.0f, 1.0f);
        }

        if (log_phys_env_ || log_phys_fp_) {
            // Mapping: native tick t reads script at vsync V = t + input_vsync_offset_ (oracle frame = V - 13 approx).
            const uint64_t vsync_eq = clock_ + static_cast<uint64_t>(input_vsync_offset_) + 1;   // + 1: oracle trace row V = tick + 17 (= label)
            if (log_phys_env_) {
                std::printf("%llu spd%.4f z%.4f x%.4f y%.3f hdg%.4f yr%.4f sa%.4f rpm%.0f g%d thr%.2f clu%.2f b%.3f tw%.6f bh%.4f\n",
                            static_cast<unsigned long long>(vsync_eq), st.speed_ms, st.pos[2], st.pos[0], st.pos[1],
                            st.yaw_rad, st.yaw_rate, st.steer_angle, st.rpm, st.gear, st.throttle, st.clutch,
                            st.boost_bar, st.tyre_wear, st.brake_heat);
            }
            if (log_phys_fp_) {
                std::fprintf(log_phys_fp_,
                             "%llu spd%.4f z%.4f x%.4f y%.3f hdg%.4f yr%.4f sa%.4f rpm%.0f g%d thr%.2f clu%.2f b%.3f tw%.6f bh%.4f smk%zu sl%.1f,%.1f,%.1f,%.1f vib%u k%u%u%u%u ch%.3f fl%.4f w%.2f,%.2f,%.2f,%.2f\n",
                             static_cast<unsigned long long>(vsync_eq), st.speed_ms, st.pos[2], st.pos[0], st.pos[1],
                             st.yaw_rad, st.yaw_rate, st.steer_angle, st.rpm, st.gear, st.throttle, st.clutch,
                             st.boost_bar, st.tyre_wear, st.brake_heat, smoke_.particles().size(), st.wheel_slip_speed[0],
                             st.wheel_slip_speed[1], st.wheel_slip_speed[2], st.wheel_slip_speed[3], static_cast<unsigned>(vibration_),
                             st.wheel_kind[0], st.wheel_kind[1], st.wheel_kind[2], st.wheel_kind[3], st.flame_charge, st.flame_scale,
                             st.wheel_omega[0], st.wheel_omega[1], st.wheel_omega[2], st.wheel_omega[3]);
            }
            if (battle_on_) {
                const game::CarPhysicsState& rs = battle_.car(1).state();
                const game::AiCarView& rv = battle_.view(1);
                const game::RivalAiState& ai = battle_.ai().state();
                const game::BattleSpState& sp = battle_.sp();
                const float hdg_deg = rs.yaw_rad * 57.29578f;
                const auto write_r = [&](FILE* fp) {
                    std::fprintf(fp,
                                 "R %llu %.4f %.4f %.4f %.2f %.2f %.4f %.3f %.3f %d %.0f %d %.4f %.2f %.4f %.4f %d %d %d %d 0x%x %.3f %.4f %.3f %.3f %.3f\n",
                                 static_cast<unsigned long long>(vsync_eq), rv.pos[0], rv.pos[1], rv.pos[2],
                                 rv.speed_kmh, hdg_deg, ai.steer, ai.throttle, ai.brake, rs.gear, rs.rpm,
                                 rv.course_idx, rv.lateral, rv.dist, rs.grip_mult, rs.torque_mult,
                                 sp.sp[0], sp.sp[1], ai.seg, ai.line_mode, ai.flags, rv.travel_deg, rv.yaw_rate_deg,
                                 battle_.ai().state().target[0], battle_.ai().state().target[2], battle_.ai().state().steer_gain);
                };
                if (log_phys_env_) write_r(stdout);
                if (log_phys_fp_) write_r(log_phys_fp_);
            }
        }
        push_history(n);
    }
}

// Tyre smoke, dirt dust (fx3, FUN_00372F90), and skid marks (FUN_00371cf0): contact points from the car frame,
// slip speed, wheel spin, and surface kind from the physics.
void GarageScene::step_smoke() {
    const game::CarPhysicsState& st = player_car().state();
    if (!st.started) {
        smoke_.reset();
        rival_smoke_.reset();
        flame_.reset();
        skids_.reset();
        return;
    }
    float contact[4][3] = {};
    bool grounded[4] = {};
    const auto wheels = [&](const game::CarPhysics& car, const garage::Garage3D& body) {
        const game::CarPhysicsState& st = car.state();
        const std::array<double, 3> bp = car.spec().body_position(st.pos, st.rot);
        for (int w = 0; w < 4; ++w) {
            float loc[3];
            const float radius = w < 2 ? car.spec().wheel_radius_f : car.spec().wheel_radius_r;
            if (!body.wheel_contact_local(w, radius, loc)) continue;
            loc[1] += st.susp_z[w];
            for (int i = 0; i < 3; ++i)
                contact[w][i] = static_cast<float>(bp[i]) + loc[0] * st.rot[i] + loc[1] * st.rot[3 + i] + loc[2] * st.rot[6 + i];
            if (course_col_.loaded()) {
                game::GroundHit gh;
                if (course_col_.query_ground(contact[w][0], contact[w][1] + radius, contact[w][2], gh) && gh.hit) {
                    contact[w][1] = gh.surface_y;
                }
            }
            grounded[w] = st.wheel_load[w] > 0.0f;
        }
    };
    if (battle_on_ && rival_g3d_ok_ && !battle_.solo()) {
        const game::CarPhysicsState& rst = battle_.car(1).state();
        wheels(battle_.car(1), rival_g3d_);
        rival_smoke_.step(contact, rst.wheel_slip_speed, rst.wheel_omega, grounded, rst.wheel_kind);
        std::fill(&contact[0][0], &contact[0][0] + 12, 0.0f);
        std::fill(grounded, grounded + 4, false);
    }
    wheels(player_car(), g3d_);
    smoke_.step(contact, st.wheel_slip_speed, st.wheel_omega, grounded, st.wheel_kind);
    flame_.step(st.flame_scale);
    skids_.step(static_cast<int64_t>(clock_) - held_ticks_, contact, st.wheel_slip_speed, grounded, st.wheel_kind, st.rot + 6, st.road_normal);
}

void GarageScene::push_history(int64_t n) {
    RaceSnap sn;
    sn.tick = static_cast<int64_t>(clock_);
    sn.n = n;
    sn.pause = pause_.view();
    sn.st = player_car().state();
    sn.hud = race_hud_state_;
    if (battle_on_) {
        sn.bhud = battle_hud_state_;
        sn.rival_st = battle_.car(1).state();
        sn.rival_lamps = rival_lamps_;
    }
    sn.lamps = lamps_;
    sn.view = driver_view_.view();
    if (replay_ && replay_view_ == 2) sn.shot = replay_cam_.shot();
    sn.lens = lens_.drops();
    sn.smoke = smoke_.particles();
    if (battle_on_ && !battle_.solo()) sn.smoke.insert(sn.smoke.end(), rival_smoke_.particles().begin(), rival_smoke_.particles().end());
    sn.flame = flame_.particles();
    hist_.push_back(sn);
    while (hist_.size() > 64) hist_.pop_front();
}

const GarageScene::RaceSnap* GarageScene::snap_at(int64_t tick) const {
    if (hist_.empty()) return nullptr;
    if (tick <= hist_.front().tick) return &hist_.front();
    if (tick >= hist_.back().tick) return &hist_.back();
    return &hist_[static_cast<size_t>(tick - hist_.front().tick)];
}

void GarageScene::tick_car_select(int64_t L, const PadFrame& in) {
    using Cmd = CarSelectTimeline::Cmd;
    using Outcome = CarSelectTimeline::Outcome;
    static constexpr std::pair<uint16_t, Cmd> kButtons[] = {{pad::kLeft, Cmd::kLeft}, {pad::kRight, Cmd::kRight}, {pad::kUp, Cmd::kUp},
                                                            {pad::kDown, Cmd::kDown}, {pad::kCross, Cmd::kOk}, {pad::kTriangle, Cmd::kCancel}, {pad::kR1, Cmd::kList}};
    for (const auto& [bit, cmd] : kButtons) {
        if ((in.triggered & bit) == 0) continue;
        const Outcome o = cars_.press(L, cmd);
        if (o == Outcome::kNone) continue;
        audio::sound().cue(cmd == Cmd::kOk || cmd == Cmd::kList ? audio::kCueOk : cmd == Cmd::kCancel ? audio::kCueCancel : audio::kCueMove);
        if (o == Outcome::kCar) show_car(cars_.index(), L);
        if (o == Outcome::kList || o == Outcome::kState) {
            open_car_pages(L, o == Outcome::kState);
            return;
        }
        if (o == Outcome::kChange) {
            save_->select_car(cars_.index());
            if (log_) log_info("garage: car %d is the current one (label %lld)", cars_.index(), static_cast<long long>(L));
        }
        if (o == Outcome::kLeave) {
            // GARAGE plays its entry again; another car than the current one leaves the turntable.
            if (cars_.index() != save_->current_index()) show_car(save_->current_index(), L);
            tl_.reset(cars_.end(), kPlayersCarItem, garage_mask());
            fade_in_ = false;
            stats_ = true;
            return;
        }
    }
}

void GarageScene::open_car_pages(int64_t L, bool state_car) {
    pages_ = {};
    const int64_t from = L + kCancelFade + car_pages_open_delay();
    const CarCatalog& catalog = art_.car_pages().catalog();
    if (state_car) pages_.now.open_sheet(from, std::make_shared<const CarSheet>(catalog.sheet(*save_, cars_.index())), save_->current_index());
    else pages_.now.open_list(from, std::make_shared<const OwnedCars>(catalog.owned(*save_)), save_->current_index(), cars_.index());
    pages_.keep(L);
    pages_on_ = true;
    cars_sorted_ = false;
    info_pad_.reset();
    if (log_) log_info("garage: %s (label %lld)", state_car ? "STATE CAR" : "car list", static_cast<long long>(L));
}

void GarageScene::tick_car_pages(int64_t L, const PadFrame& in) {
    using Event = CarPages::Event;
    CarPages& p = pages_.now;
    if (p.update(L)) {
        const CarCatalog& catalog = art_.car_pages().catalog();
        save_->reorder_cars(catalog.sorted(*p.cars, p.sorts.cursor));
        art_.kit().cars_changed();
        cars_.set_current(save_->current_index());
        p.resorted(std::make_shared<const OwnedCars>(catalog.owned(*save_)), save_->current_index());
        cars_sorted_ = true;
        if (car_load_.valid()) load_index_ = INT_MIN;   // what is being read is a car of the old order
    }
    const Event e = p.tick(L, info_pad_.edges(in));
    pages_.keep(L);
    if (e == Event::kNone) return;
    audio::sound().cue(e == Event::kMove ? audio::kCueMove : e == Event::kBlocked ? audio::kCueBlocked : e == Event::kOk || e == Event::kChosen ? audio::kCueOk : audio::kCueCancel);
    if (e != Event::kLeave && e != Event::kChosen) return;
    pages_on_ = false;
    const int64_t still = p.end() - p.first + 1;   // the car stands still behind the page
    if (p.sheet) {
        turntable_from_ = turntable_start() + still;
        cars_.resume_menu(p.end());
        return;
    }
    // After sorting the first car is on show, or the rival car while that one is in use.
    const int index = e == Event::kChosen ? p.list.cursor : cars_sorted_ ? std::min(save_->current_index(), 0) : cars_.index();
    if (cars_sorted_ || index != cars_.index()) bring_back_car(p.end(), index, true);
    else turntable_from_ = turntable_start() + still;
    cars_.resume(p.end(), index);
}

void GarageScene::open_dealer_pages(int64_t L, DealerPagesHost host, bool state_car, int owned_index, const uint8_t* record) {
    pages_ = {};
    const int64_t from = L + kCancelFade + car_pages_open_delay();
    const CarCatalog& catalog = art_.car_pages().catalog();
    if (state_car) {
        CarSheet sh = record != nullptr ? catalog.sheet(*save_, record) : catalog.sheet(*save_, owned_index);
        sh.in_shop = true;
        std::fill_n(sh.rec.begin() + 0xCC, 8, uint8_t{0});   // SEEN: the distance and the days of an owned car are shown as 0 here
        pages_.now.open_sheet(from, std::make_shared<const CarSheet>(sh), save_->current_index());
    } else {
        pages_.now.open_list(from, std::make_shared<const OwnedCars>(catalog.owned(*save_)), save_->current_index(), owned_index);
    }
    pages_.keep(L);
    dealer_pages_on_ = true;
    dealer_pages_host_ = host;
    dealer_pages_from_ = L + kCancelFade;
    dealer_pages_list_ = !state_car;
    dealer_pages_chosen_ = false;
    dealer_pages_sorted_ = false;
    info_pad_.reset();
    if (host == DealerPagesHost::kDayShop) {
        day_shop_.fade_out_at = L;
        day_shop_log_.keep(L, day_shop_);
    } else if (host == DealerPagesHost::kUsed) {
        used_dealer_.fade_out_at = L;
        used_dealer_log_.keep(L, used_dealer_);
    } else if (host == DealerPagesHost::kTuning) {
        tuning_dealer_.fade_out_at = L;
        tuning_dealer_log_.keep(L, tuning_dealer_);
    }
}

constexpr int kDemoTurnLag = 4, kSheetTurnLag = 12;   // FIT: the turntable starts this many labels after the panels

// DEMONSTRATION MODEL: the TEST RUN screens and their races with the car on sale, whose record is already in the place of a car that is not owned.
void GarageScene::open_demo(int64_t L, DealerPagesHost host) {
    demo_host_ = host;
    demo_index_ = save_->current_index();
    save_->select_car(-1);
    if (host == DealerPagesHost::kUsed) {
        used_dealer_.fade_out_at = L;
        used_dealer_log_.keep(L, used_dealer_);
    } else {
        tuning_dealer_.fade_out_at = L;
        tuning_dealer_log_.keep(L, tuning_dealer_);
    }
    open_test_run(L);
}

void GarageScene::keep_dealer(int64_t L, DealerPagesHost host) {
    if (host == DealerPagesHost::kDayShop) day_shop_log_.keep(L, day_shop_);
    else if (host == DealerPagesHost::kUsed) used_dealer_log_.keep(L, used_dealer_);
    else if (host == DealerPagesHost::kTuning) tuning_dealer_log_.keep(L, tuning_dealer_);
}

void GarageScene::tick_demo(int64_t L, const PadFrame& in) {
    if (test_.back_first() < 0 || L < test_.back_first()) keep_dealer(L, demo_host_);
    const int64_t back = test_.back_first();
    if (back < 0) {
        tick_test_run(L, in);
        return;
    }
    if (L < back) return;
    save_->select_car(demo_index_);
    test_on_ = false;
    dealer_turn_from_ = back + kDemoTurnLag;
    day_shop_pad_.reset();
    if (demo_host_ == DealerPagesHost::kUsed) {
        used_dealer_.resume(back, day_shop_lens_);
        used_dealer_log_.keep(L, used_dealer_);
    } else {
        tuning_dealer_.resume(back, day_shop_lens_);
        tuning_dealer_log_.keep(L, tuning_dealer_);
    }
    demo_host_ = DealerPagesHost::kNone;
}

void GarageScene::open_test_run(int64_t L) {
    test_on_ = true;
    if (save_->usable()) test_.set_courses(save_->u32(0x49C4));
    test_.set_assist(save_->usable() && save_->u32(0x21D40) == 1);
    test_.enter(L);
}

void GarageScene::tick_dealer_pages(int64_t L, const PadFrame& in) {
    using Event = CarPages::Event;
    CarPages& p = pages_.now;
    if (p.leave < 0 || L < p.end()) keep_dealer(L, dealer_pages_host_);
    if (p.leave >= 0) {
        pages_.keep(L);
        if (L < p.end()) return;
        // The turntable starts again after the list; it stood still behind STATE CAR.
        if (dealer_pages_list_) dealer_turn_from_ = p.end();
        else dealer_turn_from_ += p.end() - dealer_pages_from_ + kSheetTurnLag;
        const DealerPagesHost host = dealer_pages_host_;
        const bool is_list = dealer_pages_list_;
        const bool chosen = dealer_pages_chosen_;
        const bool sorted = dealer_pages_sorted_;
        dealer_pages_on_ = false;
        dealer_pages_host_ = DealerPagesHost::kNone;
        day_shop_pad_.reset();
        if (host == DealerPagesHost::kDayShop) {
            const int before = day_shop_.trade_car_cursor;
            if (is_list && chosen) day_shop_.trade_car_cursor = p.list.cursor;
            day_shop_.resume(p.end(), day_shop_lens_);
            day_shop_log_.keep(L, day_shop_);
            if (is_list && (sorted || day_shop_.trade_car_cursor != before)) {
                load_dealer_car(L, true, false, dayshop::car_load_move_wait());
            }
        } else if (host == DealerPagesHost::kUsed) {
            const bool sell = used_dealer_.state == dayshop::UsedDealerState::kSellList;
            const int before = sell ? used_dealer_.sell_car_cursor : used_dealer_.trade_car_cursor;
            if (is_list && chosen) {
                if (sell) used_dealer_.sell_car_cursor = p.list.cursor;
                else used_dealer_.trade_car_cursor = p.list.cursor;
            }
            const int after = used_dealer_.current_owned_index();
            used_dealer_.resume(p.end(), day_shop_lens_);
            used_dealer_log_.keep(L, used_dealer_);
            if (is_list && (sorted || after != before)) {
                load_used_car(L, true, after, nullptr, dayshop::owned_load_move_wait());
            }
        } else if (host == DealerPagesHost::kTuning) {
            const int before = tuning_dealer_.trade_car_cursor;
            if (is_list && chosen) tuning_dealer_.trade_car_cursor = p.list.cursor;
            tuning_dealer_.resume(p.end(), day_shop_lens_);
            tuning_dealer_log_.keep(L, tuning_dealer_);
            if (is_list && (sorted || tuning_dealer_.trade_car_cursor != before)) {
                load_used_car(L, true, tuning_dealer_.trade_car_cursor, nullptr, dayshop::owned_load_move_wait());
            }
        }
        return;
    }
    if (p.update(L)) {
        const CarCatalog& catalog = art_.car_pages().catalog();
        save_->reorder_cars(catalog.sorted(*p.cars, p.sorts.cursor));
        art_.kit().cars_changed();
        p.resorted(std::make_shared<const OwnedCars>(catalog.owned(*save_)), save_->current_index());
        dealer_pages_sorted_ = true;
    }
    const Event e = p.tick(L, info_pad_.edges(in));
    pages_.keep(L);
    if (e == Event::kNone) return;
    audio::sound().cue(e == Event::kMove ? audio::kCueMove : e == Event::kBlocked ? audio::kCueBlocked
                       : e == Event::kOk || e == Event::kChosen ? audio::kCueOk : audio::kCueCancel);
    if (e == Event::kChosen || e == Event::kLeave) dealer_pages_chosen_ = (e == Event::kChosen);
}

void GarageScene::bring_back_car(int64_t first, int index, bool reload) {
    if (reload) {
        swap_from_ = swap_ready_ = -1;
        show_car(index, first - load_waits::frames(kInfoRingLead));
        swap_earliest_ = first + load_waits::frames(kInfoCarRead, 1);
    } else {
        swap_from_ = first - load_waits::frames(kInfoRingLead);
        swap_ready_ = first + load_waits::frames(kInfoCarRead);
        turntable_from_ = swap_ready_ + kSwapTurntable;
    }
    old_from_ = old_ready_ = -1;
}

void GarageScene::tick_info(int64_t L, const PadFrame& in) {
    const uint16_t edges = info_pad_.edges(in);
    if (info_.item == kPrizeInfoItem) {
        const PrizeInfo::Event e = info_.prize.tick(L, edges);
        info_.keep(L);
        switch (e) {
            case PrizeInfo::Event::kNone: return;
            case PrizeInfo::Event::kMove: audio::sound().cue(audio::kCueMove); return;
            case PrizeInfo::Event::kBlocked: audio::sound().cue(audio::kCueBlocked); return;
            case PrizeInfo::Event::kOk: audio::sound().cue(audio::kCueOk); return;
            case PrizeInfo::Event::kCancel: audio::sound().cue(audio::kCueCancel); return;
            case PrizeInfo::Event::kLeave: audio::sound().cue(audio::kCueCancel); break;
        }
    } else if (info_.item == kCourseInfoItem) {
        const CourseInfo::Event e = info_.course.tick(L, edges);
        info_.keep(L);
        if (e == CourseInfo::Event::kNone) return;
        audio::sound().cue(e == CourseInfo::Event::kMove ? audio::kCueMove : e == CourseInfo::Event::kBlocked ? audio::kCueBlocked
                           : e == CourseInfo::Event::kOk ? audio::kCueOk : audio::kCueCancel);
        if (e != CourseInfo::Event::kLeave) return;
    } else if (info_.item == kRivalInfoItem) {
        RivalInfo& ri = info_.rival;
        const int64_t turned = ri.turn, left = ri.page_out;
        const RivalInfo::Event e = ri.tick(L, edges, [&](int id) { return InfoArt::profile_lines(art_.kit(), id); });
        info_.keep(L);
        if (e == RivalInfo::Event::kNone) return;
        audio::sound().cue(e == RivalInfo::Event::kMove ? audio::kCueMove : e == RivalInfo::Event::kBlocked ? audio::kCueBlocked
                           : e == RivalInfo::Event::kOk || e == RivalInfo::Event::kRace ? audio::kCueOk : audio::kCueCancel);
        const bool entered = ri.page_out != left && ri.next == RivalInfo::Page::kRival && ri.page == RivalInfo::Page::kList;
        if ((entered || (ri.turn != turned && ri.turn >= 0)) && RivalTable::known(*save_, ri.id())) {
            rival_car_ = true;
            show_car(kRivalCar + ri.id(), entered ? ri.next_from() : ri.turn + RivalInfo::kSwap);
            ring_grown_ = entered;   // it is there with the page
        }
        if (ri.theater && (e == RivalInfo::Event::kLeave || e == RivalInfo::Event::kRace)) {
            info_.leave = L;
            info_on_ = false;
            info_.keep(L);
            const int64_t dark = L + kCancelFade + load_waits::frames(1, 1);
            if (e == RivalInfo::Event::kRace) theater_race_at_ = dark;
            else theater_exit_ = dark;
            if (rival_car_) bring_back_car(dark, save_->current_index(), true);
            rival_car_ = false;
            return;
        }
        if (e != RivalInfo::Event::kLeave) return;
    } else if (info_.item == kSponsorInfoItem) {
        info_.sponsor.update(L, save_.get());
        const SponsorInfo::Event e = info_.sponsor.tick(L, edges);
        info_.keep(L);
        if (e == SponsorInfo::Event::kNone) return;
        const bool ok_cue = e == SponsorInfo::Event::kOk || (e == SponsorInfo::Event::kLeave && info_.sponsor.leave_ok);
        audio::sound().cue(e == SponsorInfo::Event::kMove ? audio::kCueMove : e == SponsorInfo::Event::kBlocked ? audio::kCueBlocked
                           : ok_cue ? audio::kCueOk : audio::kCueCancel);
        if (e != SponsorInfo::Event::kLeave) return;
    } else {
        if (L < info_.first + kInfoInput) return;
        const bool ok = (edges & pad::kCross) != 0;
        if (!ok && (edges & pad::kTriangle) == 0) return;
        audio::sound().cue(ok ? audio::kCueOk : audio::kCueCancel);
    }
    info_.leave = L;
    info_on_ = false;
    // GARAGE is built anew, with the cursor on the item.
    enter_ = info_.end();
    tl_.reset(enter_, info_.item, garage_mask());
    bring_back_car(enter_, save_->current_index(), rival_car_ || (info_.item == kSponsorInfoItem && info_.sponsor.written > 0));
    rival_car_ = false;
    fade_in_ = stats_ = true;
    if (log_) log_info("garage: item %d left (label %lld)", info_.item, static_cast<long long>(L));
}

// The 3D layer of PRIZE INFO, between the backdrop and the plates: the backdrop goes into T3, the model of the prize on it, and T3 comes back
// as the field copy of the 3D target. While the model is read the backdrop covers it and the ring turns.
void GarageScene::draw_prize(int64_t L, GsBatch& gs) {
    if (!g3d_ok_ || !r_) return;
    const PrizeInfo& v = info_.prize_at(L);
    const bool shown = v.model(L) && PrizeInfo::owned(*save_, v.list.cursor);
    draw_prize_model(L, gs, v.list.cursor, shown, v.path_from(), v.fade_from());
    if (!shown || !load_waits::reference) return;
    std::vector<GsDraw> ring;
    art_.car_select().loading(art_.kit(), L, v.asked() - (v.turn < 0 ? 0 : 1), v.fade_from(), fb_, ring, false, v.turn < 0);
    for (const GsDraw& d : ring) emit_draw(d, gs);
}

void GarageScene::draw_prize_model(int64_t L, GsBatch& gs, int prize, bool shown, int64_t path_from, int64_t cover_from) {
    if (!g3d_ok_ || !r_) return;
    const float W = static_cast<float>(Renderer::kTargetW), H = static_cast<float>(Renderer::kTargetH);
    const auto copy = [&](const GpuTexture& to, const GpuTexture& from, float flags, float a = 128.0f) {
        const auto vtx = [&](float x, float y) { return GsVertex{x * W, y * H, x, y, 128, 128, 128, a, flags}; };
        const GsVertex t1[3] = {vtx(0, 0), vtx(1, 0), vtx(0, 1)}, t2[3] = {vtx(1, 0), vtx(0, 1), vtx(1, 1)};
        gs.add_triangle(to, &from, GsBlend::kNormal, t1);
        gs.add_triangle(to, &from, GsBlend::kNormal, t2);
    };
    copy(g3d_.target(), fb_, 32);
    const double cover = art_.car_select().cover_alpha(art_.kit(), L - cover_from);
    if (shown && L >= path_from && cover < 1.0) {
        copy(fb_, g3d_.target(), 32);   // the same picture with alpha 1
        std::string err;
        if (prize_model_.load(*r_, *game_, prize, err)) prize_model_.emit(gs, g3d_.target(), g3d_.depth(), L - path_from + 1);
        else log_info("garage: prize %d: %s", prize, err.c_str());
        if (cover > 0.0) copy(g3d_.target(), fb_, 1, static_cast<float>(128.0 * 128.0 / 255.0 * cover));
    }
    copy(fb_, g3d_.target(), field_phase_odd() ? 192.0f : 64.0f);
}

// The map of COURSE INFO under the texts of the page. The original covers it while it reads the map, also when the tab changes.
void GarageScene::draw_course(int64_t L, GsBatch& gs) {
    if (!g3d_ok_ || !r_) return;
    const CourseInfo& v = info_.course_at(L);
    if (L >= v.map_from()) {
        std::string err;
        if (!course_map_.load(*r_, *game_, v.course, err)) {
            log_info("garage: map of course %d: %s", v.course, err.c_str());
            return;
        }
        CourseMap::View m;
        m.start = v.start();
        m.goal = v.goal();
        m.ca = v.page == CourseInfo::Page::kCaMap;
        m.ca_open = save_->usable() && save_->u8(0xD14) != 0 ? save_->u32(0xCE4 + 4 * static_cast<size_t>(v.course)) : 0;
        m.moves = v.camera;
        course_map_.emit(gs, g3d_.target(), g3d_.depth(), m, L);
        const float W = static_cast<float>(Renderer::kTargetW), H = static_cast<float>(Renderer::kTargetH), f = field_phase_odd() ? 192.0f : 64.0f;
        const auto vtx = [&](float x, float y) { return GsVertex{x * W, y * H, x, y, 128, 128, 128, 128, f}; };
        const GsVertex t1[3] = {vtx(0, 0), vtx(1, 0), vtx(0, 1)}, t2[3] = {vtx(1, 0), vtx(0, 1), vtx(1, 1)};
        gs.add_triangle(fb_, &g3d_.target(), GsBlend::kNormal, t1);
        gs.add_triangle(fb_, &g3d_.target(), GsBlend::kNormal, t2);
    }
    if (!load_waits::reference) return;
    std::vector<GsDraw> ring;
    art_.info().course_cover(art_.kit(), L, v, fb_, ring);
    for (const GsDraw& d : ring) emit_draw(d, gs);
}

// RIVAL INFO: the car of the rival on the turntable of GARAGE, before the backdrop of the screen.
void GarageScene::draw_rival(int64_t L, GsBatch& gs, const std::vector<GsDraw>& ui, size_t under) {
    if (!g3d_ok_ || !r_) return;
    const RivalInfo& v = info_.rival_at(L);
    if (!v.car_page() || !RivalTable::known(*save_, v.shown(L))) return;
    if (car_ok_ && !(swap_from_ >= 0 && L >= swap_from_ && (swap_ready_ < 0 || L < swap_ready_))) {
        reflect_room(false);
        g3d_.emit(gs, turntable_yaw(L), kStageAll, [&]() {
            for (size_t i = 0; i < under; ++i) {
                GsDraw d = ui[i];
                d.target = &g3d_.target();
                emit_draw(d, gs);
            }
        });
        composite_3d(gs);
        const double cover = swap_from_ >= 0 && L >= swap_from_ ? art_.car_select().cover_alpha(art_.kit(), L - swap_ready_) : 0.0;
        for (size_t i = 0; cover > 0.0 && i < under; ++i) {   // the backdrop goes from the car
            GsDraw d = ui[i];
            if (d.clear) continue;
            for (GsVtx& x : d.verts) x.a = static_cast<int32_t>(std::floor(x.a * cover + 0.5));
            emit_draw(d, gs);
        }
    }
    if (swap_from_ < 0) return;
    const bool old = L < swap_from_;
    if (old && old_from_ < 0) return;
    std::vector<GsDraw> ring;
    art_.car_select().loading(art_.kit(), L, old ? old_from_ : swap_from_, old ? old_ready_ : swap_ready_, fb_, ring, false, !old && ring_grown_);
    for (const GsDraw& d : ring) emit_draw(d, gs);
}

void GarageScene::composite_3d(GsBatch& gs) {
    const float W = static_cast<float>(Renderer::kTargetW), H = static_cast<float>(Renderer::kTargetH);
    const float cf = field_phase_odd() ? 192.0f : 64.0f;  // 64 composite, +128 odd-field phase
    const auto vtx = [&](float x, float y) { return GsVertex{x * W, y * H, x, y, 128, 128, 128, 128, cf}; };
    const GsVertex c1[3] = {vtx(0, 0), vtx(1, 0), vtx(0, 1)}, c2[3] = {vtx(1, 0), vtx(0, 1), vtx(1, 1)};
    gs.add_triangle(fb_, &g3d_.target(), GsBlend::kNormal, c1);
    gs.add_triangle(fb_, &g3d_.target(), GsBlend::kNormal, c2);
}

saveio::SaveData GarageScene::save_with_car(int index) const {
    saveio::SaveData sv = *save_;
    if (index < kRivalCar) {
        sv.select_car(index);
        return sv;
    }
    // A copy of the save with the car of the rival as its special car.
    const auto record = art_.info().rivals().record(index - kRivalCar);
    if (sv.sys.size() >= 0x3880 + record.size()) std::copy(record.begin(), record.end(), sv.sys.begin() + 0x3880);
    sv.select_car(-1);
    return sv;
}

void GarageScene::show_car(int index, int64_t from) {
    if (!g3d_ok_) return;
    const bool loading = swap_from_ >= 0 && swap_ready_ < 0;
    if (!loading) {   // else the ring goes on
        old_from_ = swap_from_;
        old_ready_ = swap_ready_;
        swap_from_ = from;
    }
    swap_ready_ = -1;
    ring_grown_ = false;
    swap_earliest_ = from + swap_min_len();
    if (index >= kRivalCar) swap_earliest_ = from + load_waits::frames(kRivalCarRead);
    swap_index_ = index;
    if (car_load_.valid()) return;     // update_car() sees that another car is wanted
    saveio::SaveData sv = save_with_car(index);
    car_load_ = std::async(std::launch::async, [this, index, sv = std::move(sv)] {
        std::string err;
        std::shared_ptr<CarFiles> car = Garage3D::read_car(toc_, *game_, sv, err);
        if (!car) log_error("garage: car %d not loaded: %s", index, err.c_str());
        return car;
    });
    load_index_ = index;
}

void GarageScene::update_car(int64_t L, bool finish) {
    if (!car_load_.valid() || !r_) return;
    const bool wait = finish || CoursePreview::wait_for_pictures;
    if (load_index_ != swap_index_) {
        // The player went on to another car while this one was read.
        if (!wait && car_load_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        car_load_.get();
        const int64_t earliest = swap_earliest_;
        show_car(swap_index_, L);
        swap_earliest_ = earliest;
    }
    if (!finish && L < swap_earliest_) return;
    if (!wait && car_load_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    const std::shared_ptr<CarFiles> car = car_load_.get();
    std::string err;
    car_ok_ = car && g3d_.use_car(*r_, *car, err);
    if (!err.empty()) log_error("garage: car %d not shown: %s", swap_index_, err.c_str());
    swap_ready_ = L;
    turntable_from_ = L + kSwapTurntable;
}

void GarageScene::tick_tune_up(int64_t L, const PadFrame& in) {
    struct Button {
        uint16_t bit;
        TuneUpTimeline::Cmd cmd;
        const char* name;
    };
    static const Button kButtons[] = {{pad::kLeft, TuneUpTimeline::Cmd::kLeft, "left"},
                                      {pad::kRight, TuneUpTimeline::Cmd::kRight, "right"},
                                      {pad::kUp, TuneUpTimeline::Cmd::kUp, "up"},
                                      {pad::kDown, TuneUpTimeline::Cmd::kDown, "down"},
                                      {pad::kCross, TuneUpTimeline::Cmd::kOk, "cross"},
                                      {pad::kTriangle, TuneUpTimeline::Cmd::kCancel, "cancel"}};
    for (const Button& b : kButtons) {
        if ((in.triggered & b.bit) == 0) continue;
        const TuneUpState before_st = tune_.state(L);
        const int before = before_st.sub_mode == TuneUpSub::kIcons ? tune_.cursor() : before_st.sub_row;
        const bool was_in_sub = before_st.sub_mode != TuneUpSub::kIcons;
        const bool changed = tune_.press(L, b.cmd);
        if (changed) {
            audio::sound().cue(b.cmd == TuneUpTimeline::Cmd::kOk ? audio::kCueOk : b.cmd == TuneUpTimeline::Cmd::kCancel ? audio::kCueCancel : audio::kCueMove);
        } else if (was_in_sub && before_st.sub_mode == TuneUpSub::kMenu && b.cmd == TuneUpTimeline::Cmd::kOk) {
            audio::sound().cue(audio::kCueBlocked);
        }
        if (before_st.icon_popup) continue;
        if (b.cmd == TuneUpTimeline::Cmd::kOk && changed && before_st.sub_mode == TuneUpSub::kMenu) {
            std::string perr;
            if (!parts_data_.valid && !partslib::load_data(*game_, *save_, parts_data_, perr)) log_info("parts: %s", perr.c_str());
            if (parts_data_.valid) partslib::PartsArt::fill_lengths(art_.kit(), parts_data_);
            const uint8_t* rec = save_->usable() ? save_->car_record() : nullptr;
            const bool rival = rec != nullptr && (rec[0xC4] == 2 || rec[0xC4] == 3);
            uint32_t refuse_msg = 0;
            if (before_st.sub_row == 0) {
                if (rival) refuse_msg = 0xDE3u;
            } else if (before_st.sub_row == 1) {
                const bool empty = !parts_data_.valid || !save_->usable() || parts_data_.parts.spares(*save_, rec).empty();
                if (empty) refuse_msg = 0xB20u;
            } else if (before_st.sub_row == 2) {
                const bool none = !parts_data_.valid || !rec || game::removable_parts_count(parts_data_.parts, rec) == 0;
                if (rival || none) refuse_msg = 0xDE4u;
            }
            if (refuse_msg != 0) {
                tune_.open_sub_popup(L, refuse_msg);
                if (log_) log_info("tune_up: PARTS LIBRARY row %d refused (0x%X) tick=%llu (label %lld)",
                                   before_st.sub_row, refuse_msg, static_cast<unsigned long long>(clock_), static_cast<long long>(L));
            } else {
                parts_on_ = true;
                parts_fade_ = L;
                parts_.open(L + partslib::parts_first_delay(before_st.sub_row), before_st.sub_row, save_.get(), parts_data_);
                parts_log_ = {};
                parts_log_.keep(L - 1, parts_);
                parts_log_.keep(L, parts_);
                parts_pad_.reset();
                if (log_) log_info("tune_up: OK on PARTS LIBRARY row %d tick=%llu (label %lld): fade out",
                                   before_st.sub_row, static_cast<unsigned long long>(clock_), static_cast<long long>(L));
            }
            return;
        }
        if (b.cmd == TuneUpTimeline::Cmd::kOk && changed && !was_in_sub) {
            if (tune_.cursor() == 0) {
                setting::CarData cd;
                std::string serr;
                if (!setting::read_car(*game_, *save_, cd, serr)) log_info("setting: %s", serr.c_str());
                setting_on_ = true;
                setting_fade_ = L;
                setting_.open(L + setting::setting_first_delay(), save_.get(), cd);
                setting_log_ = {};
                setting_log_.keep(L - 1, setting_);
                setting_log_.keep(L, setting_);
                setting_pad_.reset();
                if (log_) log_info("tune_up: OK on SETTING tick=%llu (label %lld): fade out",
                                   static_cast<unsigned long long>(clock_), static_cast<long long>(L));
                return;
            }
            if (tune_.cursor() == 1) {
                std::string rerr;
                if (!romset::load_data(*game_, *save_, rom_data_, rerr)) log_info("rom: %s", rerr.c_str());
                rom_on_ = true;
                rom_fade_ = L;
                rom_.open(L + romset::rom_first_delay(), save_.get(), rom_data_);
                rom_log_ = {};
                rom_log_.keep(L - 1, rom_);
                rom_log_.keep(L, rom_);
                rom_pad_.reset();
                if (log_) log_info("tune_up: OK on ROM SETTING tick=%llu (label %lld): fade out",
                                   static_cast<unsigned long long>(clock_), static_cast<long long>(L));
                return;
            }
            if (tune_.cursor() == 2) {
                if (log_) log_info("tune_up: OK on PARTS LIBRARY tick=%llu (label %lld): open sub menu",
                                   static_cast<unsigned long long>(clock_), static_cast<long long>(L));
                return;
            }
            if (tune_.cursor() == 3) {
                const uint8_t* rec = save_->usable() ? save_->car_record() : nullptr;
                if (rec != nullptr && rec[0xC4] >= 3) {
                    tune_.open_icon_popup(L, 0xB1Fu);
                    if (log_) log_info("tune_up: NUMBER PLATE refused (0xB1F) tick=%llu (label %lld)",
                                       static_cast<unsigned long long>(clock_), static_cast<long long>(L));
                } else {
                    plate_on_ = true;
                    plate_fade_ = L;
                    plate_.open(L + plateedit::plate_first_delay(), save_.get(), plate_lens_);
                    plate_log_ = {};
                    plate_log_.keep(L - 1, plate_);
                    plate_log_.keep(L, plate_);
                    plate_pad_.reset();
                    if (log_) log_info("tune_up: OK on NUMBER PLATE tick=%llu (label %lld): fade out",
                                       static_cast<unsigned long long>(clock_), static_cast<long long>(L));
                }
                return;
            }
            // OK on TEST RUN (row 4): 40-frame fade out of TUNE UP, then TEST RUN state 0 (tune_up.md 9.2).
            open_test_run(L);
            if (log_) log_info("tune_up: OK on TEST RUN tick=%llu (label %lld): fade out",
                               static_cast<unsigned long long>(clock_), static_cast<long long>(L));
            return;
        }
        if (b.cmd == TuneUpTimeline::Cmd::kCancel && changed && !was_in_sub) {
            // CANCEL: back to GARAGE with the cursor on TUNE UP (item 1). No fade is in the spec; OPEN (tune_up.md 10.2).
            tune_on_ = false;
            tl_.resume();
            if (log_) log_info("tune_up: CANCEL tick=%llu (label %lld): back to GARAGE",
                               static_cast<unsigned long long>(clock_), static_cast<long long>(L));
            return;
        }
        if (log_) {
            log_info("tune_up: %s tick=%llu (label %lld): %s cursor %d -> %d", b.name,
                     static_cast<unsigned long long>(clock_), static_cast<long long>(L), changed ? "moved" : "no change",
                     before, tune_.cursor());
        }
    }
}

void GarageScene::tick_setting(int64_t L, const PadFrame& in) {
    using Event = setting::Setting::Event;
    if (setting_.leave >= 0) {
        setting_log_.keep(L, setting_);
        if (L >= tune_build_ + kTestFadeInLen) {
            setting_on_ = false;
        }
        return;
    }
    setting_.update(L, save_.get());
    const uint16_t edges = setting_pad_.edges(in);
    const Event e = setting_.tick(L, edges, save_.get());
    setting_log_.keep(L, setting_);
    switch (e) {
    case Event::kNone: break;
    case Event::kMove: audio::sound().cue(audio::kCueMove); break;
    case Event::kBlocked: audio::sound().cue(audio::kCueBlocked); break;
    case Event::kOk: audio::sound().cue(audio::kCueOk); break;
    case Event::kCancel: audio::sound().cue(audio::kCueCancel); break;
    case Event::kLeave: {
        audio::sound().cue(audio::kCueCancel);
        const int64_t back_first = L + setting::setting_back_delay();
        tune_.reset(back_first, 0);
        tune_build_ = back_first;
        show_car(save_->current_index(), back_first);   // TUNE UP reads the car again, also without a change
        swap_earliest_ = back_first + load_waits::frames(kSettingCarRead);
        if (log_) log_info("setting: CANCEL tick=%llu (label %lld): back to TUNE UP at %lld (written %d)",
                           static_cast<unsigned long long>(clock_), static_cast<long long>(L),
                           static_cast<long long>(back_first), setting_.written);
        break;
    }
    }
}

void GarageScene::tick_rom(int64_t L, const PadFrame& in) {
    using Event = romset::Rom::Event;
    if (rom_.leave >= 0) {
        rom_log_.keep(L, rom_);
        if (L >= tune_build_ + kTestFadeInLen) {
            rom_on_ = false;
        }
        return;
    }
    rom_.update(L, save_.get(), rom_data_);
    const uint16_t edges = rom_pad_.edges(in);
    const Event e = rom_.tick(L, edges, save_.get(), rom_data_);
    rom_log_.keep(L, rom_);
    switch (e) {
    case Event::kNone: break;
    case Event::kMove: audio::sound().cue(audio::kCueMove); break;
    case Event::kBlocked: audio::sound().cue(audio::kCueBlocked); break;
    case Event::kOk: audio::sound().cue(audio::kCueOk); break;
    case Event::kCancel: audio::sound().cue(audio::kCueCancel); break;
    case Event::kLeave: {
        audio::sound().cue(audio::kCueCancel);
        const int64_t back_first = L + romset::rom_back_delay();
        tune_.reset(back_first, 1);
        tune_build_ = back_first;
        show_car(save_->current_index(), back_first);   // TUNE UP reads the car again, also without a change
        swap_earliest_ = back_first + load_waits::frames(kSettingCarRead);
        if (log_) log_info("rom: CANCEL tick=%llu (label %lld): back to TUNE UP at %lld (written %d)",
                           static_cast<unsigned long long>(clock_), static_cast<long long>(L),
                           static_cast<long long>(back_first), rom_.written);
        break;
    }
    }
}

void GarageScene::tick_parts(int64_t L, const PadFrame& in) {
    using Event = partslib::Parts::Event;
    if (parts_.leave >= 0) {
        parts_log_.keep(L, parts_);
        if (L >= tune_build_ + kTestFadeInLen) {
            parts_on_ = false;
        }
        return;
    }
    parts_.update(L, save_.get(), parts_data_);
    const uint16_t edges = parts_pad_.edges(in);
    const Event e = parts_.tick(L, edges, save_.get(), parts_data_);
    parts_log_.keep(L, parts_);
    switch (e) {
    case Event::kNone: break;
    case Event::kMove: audio::sound().cue(audio::kCueMove); break;
    case Event::kBlocked: audio::sound().cue(audio::kCueBlocked); break;
    case Event::kOk: audio::sound().cue(audio::kCueOk); break;
    case Event::kCancel: audio::sound().cue(audio::kCueCancel); break;
    case Event::kLeave: {
        audio::sound().cue(audio::kCueCancel);
        const int64_t back_first = L + partslib::parts_back_delay();
        tune_.reset_sub(back_first, tune_.sub_row());
        tune_build_ = back_first;
        parts_preview_.reset();
        show_car(save_->current_index(), back_first);   // TUNE UP reads the car again, also without a change
        swap_earliest_ = back_first + load_waits::frames(parts_.written > 0 ? kSettingCarRead : kPartsCarRead);
        if (log_) log_info("parts: leave tick=%llu (label %lld): back to TUNE UP sub menu at %lld (written %d)",
                           static_cast<unsigned long long>(clock_), static_cast<long long>(L),
                           static_cast<long long>(back_first), parts_.written);
        break;
    }
    }
}

void GarageScene::tick_doll(int64_t L, const PadFrame& in) {
    using Event = doll::Doll::Event;
    if (doll_.leave_at >= 0) {
        doll_log_.keep(L, doll_);
        if (L >= doll_.exit_end(doll_lens_)) {
            doll_on_ = false;
        }
        return;
    }
    doll_.update(L, save_.get(), doll_lens_);
    const uint16_t edges = doll_pad_.edges(in);
    const Event e = doll_.tick(L, edges, save_.get(), doll_lens_);
    doll_log_.keep(L, doll_);
    switch (e) {
    case Event::kNone: break;
    case Event::kMove: audio::sound().cue(audio::kCueMove); break;
    case Event::kBlocked: audio::sound().cue(audio::kCueBlocked); break;
    case Event::kOk: audio::sound().cue(audio::kCueOk); break;
    case Event::kCancel: audio::sound().cue(audio::kCueCancel); break;
    case Event::kLeave: {
        audio::sound().cue(audio::kCueCancel);
        const int64_t back_first = doll_.exit_end(doll_lens_);
        tl_.reset(back_first, kDollItem, garage_mask());
        fade_in_ = false;
        stats_ = true;
        if (log_) log_info("doll: CANCEL tick=%llu (label %lld): back to GARAGE at %lld (written %d)",
                           static_cast<unsigned long long>(clock_), static_cast<long long>(L),
                           static_cast<long long>(back_first), doll_.written);
        break;
    }
    }
}

void GarageScene::tick_plate(int64_t L, const PadFrame& in) {
    using Event = plateedit::PlateEdit::Event;
    if (plate_.leave >= 0) {
        plate_log_.keep(L, plate_);
        if (plate_.from_dealer) {
            if (L >= plate_.leave + plateedit::kFadeOut) {
                plate_on_ = false;
                art_.kit().refresh_variant();
                art_.kit().cars_changed();
                if (plate_from_used_) {
                    plate_from_used_ = false;
                    used_dealer_.after_plate(L, save_.get());
                    used_dealer_log_.keep(L, used_dealer_);
                    used_dealer_on_ = true;
                } else if (plate_from_tuning_) {
                    plate_from_tuning_ = false;
                    tuning_dealer_.after_plate(L, save_.get());
                    tuning_dealer_log_.keep(L, tuning_dealer_);
                    tuning_dealer_on_ = true;
                } else {
                    day_shop_.after_plate(L, save_.get());
                    day_shop_log_.keep(L, day_shop_);
                    day_shop_on_ = true;
                    load_menu_car(L);
                }
            }
        } else if (L >= tune_build_ + kTestFadeInLen) {
            plate_on_ = false;
        }
        return;
    }
    plate_.update(L, plate_lens_);
    const uint16_t edges = plate_pad_.edges(in);
    const Event e = plate_.tick(L, edges, save_.get(), plate_lens_);
    plate_log_.keep(L, plate_);
    switch (e) {
    case Event::kNone: break;
    case Event::kMove: audio::sound().cue(audio::kCueMove); break;
    case Event::kBlocked: audio::sound().cue(audio::kCueBlocked); break;
    case Event::kOk: audio::sound().cue(audio::kCueOk); break;
    case Event::kCancel: audio::sound().cue(audio::kCueCancel); break;
    case Event::kLeave: {
        if (plate_.from_dealer) {
            audio::sound().cue(audio::kCueOk);
            break;
        }
        audio::sound().cue(audio::kCueCancel);
        const int64_t back_first = L + plateedit::plate_back_delay();
        tune_.reset(back_first, 3);
        tune_build_ = back_first;
        show_car(save_->current_index(), back_first);   // TUNE UP reads the car again, also without a change
        swap_earliest_ = back_first + load_waits::frames(kSettingCarRead);
        if (log_) log_info("plate: leave tick=%llu (label %lld): back to TUNE UP at %lld (written %d)",
                           static_cast<unsigned long long>(clock_), static_cast<long long>(L),
                           static_cast<long long>(back_first), plate_.written);
        break;
    }
    }
}

void GarageScene::start_day_shop(int64_t first_label) {
    tape_left_ = false;
    started_ = true;
    day_shop_on_ = true;
    used_dealer_on_ = false;
    tuning_dealer_on_ = false;
    parts_shop_on_ = false;
    plate_from_used_ = false;
    plate_from_tuning_ = false;
    plate_on_ = false;
    dealer_saved_special_ok_ = false;
    dealer_ring_from_ = dealer_ring_ready_ = dealer_turn_from_ = dealer_car_wait_until_ = -1;
    if (save_ && save_->sys.size() >= 0x3880 + 0xD8) {
        std::copy_n(save_->sys.begin() + 0x3880, 0xD8, dealer_saved_special_.begin());
        dealer_saved_special_ok_ = true;
    }
    art_.kit().refresh_variant();
    art_.kit().cars_changed();
    day_shop_.open(first_label, save_.get(), dealer_data_, day_shop_lens_);
    day_shop_log_ = {};
    day_shop_log_.keep(first_label - 1, day_shop_);
    day_shop_pad_.reset();
    load_menu_car(first_label);
    if (log_) log_info("day_shop: start, first draw label %lld", static_cast<long long>(first_label));
}

void GarageScene::start_record_cars(int64_t first_label, int category, bool exchange, int versus, int kind) {
    start_day_shop(first_label);
    dealer_silent_load_ = {};   // no car behind the first page
    dealer_ring_from_ = -1;
    record_cars_on_ = true;
    if (exchange) day_shop_.open_exchange(first_label, save_.get(), dealer_data_, day_shop_lens_);
    else day_shop_.open_record(first_label, category, versus != 0 || (save_ && save_->usable() && save_->u8(0x21D40) != 0), save_.get(), dealer_data_, day_shop_lens_);
    day_shop_.versus = versus;
    day_shop_.record_kind = kind;
    day_shop_log_ = {};
    day_shop_log_.keep(first_label - 1, day_shop_);
    if (category != 0 && !exchange) load_dealer_car(first_label, true, false, dayshop::car_load_first_wait());
}

GarageScene::RecordCar GarageScene::leave_record_cars(int64_t L) {
    RecordCar c;
    day_shop_.take_car(save_.get());
    if (day_shop_.record_left == dayshop::DayShop::Left::kChosen && save_) {
        c.chosen = true;
        c.assist = day_shop_.ask_cursor == 0;
        if (day_shop_.record_category == 0) {
            c.rec = game::new_car_record(day_shop_.current_model(), day_shop_.colour, dealer_data_.car_db);
        } else if (const uint8_t* rec = game::owned_car_record(*save_, day_shop_.trade_car_cursor)) {
            std::copy_n(rec, c.rec.size(), c.rec.begin());
        }
        c.model = c.rec[8] | c.rec[9] << 8;
        const size_t at = static_cast<size_t>(c.model) * cardb::kCarDbRecBytes;
        if (at + cardb::kCarDbRecBytes <= dealer_data_.car_db.size()) {
            c.maker = dealer_data_.car_db[at + 0x2F5];
            c.drive = dealer_data_.car_db[at + 0x2F6];
        }
    }
    restore_dealer_special();
    record_cars_on_ = day_shop_on_ = false;
    record_cars_end_ = L;
    update_car(L, true);   // our own car again
    return c;
}

void GarageScene::restore_dealer_special() {
    if (dealer_saved_special_ok_ && save_ && save_->sys.size() >= 0x3880 + 0xD8) {
        std::copy(dealer_saved_special_.begin(), dealer_saved_special_.end(), save_->sys.begin() + 0x3880);
        dealer_saved_special_ok_ = false;
        art_.kit().cars_changed();
    }
}

void GarageScene::load_dealer_car(int64_t L, bool owned, bool silent, int64_t min_wait) {
    if (!g3d_ok_ || !save_ || !save_->usable()) return;
    dealer_car_is_owned_ = owned;
    saveio::SaveData sv = *save_;
    if (owned) {
        dealer_car_index_ = day_shop_.trade_car_cursor;
        sv.select_car(dealer_car_index_);
    } else {
        dealer_car_index_ = -1;
        const auto rec = game::new_car_record(day_shop_.current_model(), day_shop_.colour, dealer_data_.car_db);
        if (save_->sys.size() >= 0x3880 + 0xD8) {
            std::copy(rec.begin(), rec.end(), save_->sys.begin() + 0x3880);
            art_.kit().cars_changed();
        }
        if (sv.sys.size() >= 0x3880 + 0xD8) std::copy(rec.begin(), rec.end(), sv.sys.begin() + 0x3880);
        sv.select_car(-1);
    }
    if (day_shop_.versus) {
        std::vector<uint8_t> now;
        if (!owned && sv.sys.size() >= 0x3880 + 0xD8) now.assign(sv.sys.begin() + 0x3880, sv.sys.begin() + 0x3880 + 0xD8);
        const bool same = day_shop_.versus == 2 && min_wait == dayshop::car_load_first_wait() && !silent && !now.empty() && now == versus_car_;
        versus_car_ = std::move(now);
        if (same) {   // the car is still in place: no ring, it turns from here
            dealer_ring_from_ = dealer_ring_ready_ = -1;
            dealer_turn_from_ = L;
            day_shop_.set_car_ready(true);
            silent = true;
        }
    }
    if (silent) {
        dealer_silent_load_ = std::async(std::launch::async, [this, sv = std::move(sv)] {
            std::string err;
            return Garage3D::read_car(toc_, *game_, sv, err);
        });
        return;
    }
    dealer_ring_from_ = L;
    dealer_ring_first_ = L <= day_shop_.entry_from;   // it turns already under the black screen
    dealer_ring_ready_ = -1;
    dealer_car_wait_until_ = L + min_wait + (record_cars_on_ ? load_waits::frames(!owned ? (day_shop_.exchange && min_wait != dayshop::car_load_first_wait() ? 3 : day_shop_.versus ? 11 : 14) : min_wait == dayshop::car_load_first_wait() ? 37 : 24) : 0);
    day_shop_.set_car_ready(false);
    dealer_silent_load_ = std::async(std::launch::async, [this, sv = std::move(sv)] {
        std::string err;
        return Garage3D::read_car(toc_, *game_, sv, err);
    });
}

void GarageScene::load_menu_car(int64_t L) {
    if (!g3d_ok_ || !save_ || !save_->usable() || game::no_car_yet(*save_) || save_->owned_cars() <= 0) return;
    dealer_car_is_owned_ = true;
    dealer_car_index_ = save_->current_index();
    saveio::SaveData sv = *save_;
    dealer_ring_from_ = L;
    dealer_ring_first_ = true;
    dealer_ring_ready_ = -1;
    dealer_car_wait_until_ = L + dayshop::car_load_first_wait();
    dealer_silent_load_ = std::async(std::launch::async, [this, sv = std::move(sv)] {
        std::string err;
        return Garage3D::read_car(toc_, *game_, sv, err);
    });
}

void GarageScene::load_used_car(int64_t L, bool owned, int owned_index,
                                const std::array<uint8_t, game::kCarRecSize>* record, int64_t min_wait, bool silent) {
    if (!g3d_ok_ || !save_ || !save_->usable()) return;
    dealer_car_is_owned_ = owned;
    saveio::SaveData sv = *save_;
    if (owned) {
        dealer_car_index_ = owned_index;
        sv.select_car(owned_index);
    } else if (record != nullptr) {
        dealer_car_index_ = -1;
        if (save_->sys.size() >= 0x3880 + 0xD8) {
            std::copy(record->begin(), record->end(), save_->sys.begin() + 0x3880);
            art_.kit().cars_changed();
        }
        if (sv.sys.size() >= 0x3880 + 0xD8) std::copy(record->begin(), record->end(), sv.sys.begin() + 0x3880);
        sv.select_car(-1);
    } else {
        return;
    }
    if (silent) {
        dealer_silent_load_ = std::async(std::launch::async, [this, sv = std::move(sv)] {
            std::string err;
            return Garage3D::read_car(toc_, *game_, sv, err);
        });
        return;
    }
    const int64_t entry = tuning_dealer_on_ ? tuning_dealer_.entry_from : used_dealer_.entry_from;
    dealer_ring_from_ = L;
    dealer_ring_first_ = L <= entry;
    dealer_ring_ready_ = -1;
    dealer_car_wait_until_ = L + min_wait;
    if (tuning_dealer_on_) tuning_dealer_.set_car_ready(false);
    else used_dealer_.set_car_ready(false);
    dealer_silent_load_ = std::async(std::launch::async, [this, sv = std::move(sv)] {
        std::string err;
        return Garage3D::read_car(toc_, *game_, sv, err);
    });
}

void GarageScene::reflect_room(bool shop) {
    use_reflection(shop ? Garage3D::kRoomShop : save_ && save_->night() ? Garage3D::kRoomNight : Garage3D::kRoomDay);
}

void GarageScene::use_reflection(int room) {
    if (!r_ || !game_) return;
    std::string err;
    if (!g3d_.use_room(*r_, toc_, *game_, room, err) && log_) log_info("garage: no room picture %d: %s", room, err.c_str());
}

void GarageScene::update_dealer_car(int64_t L) {
    if (!dealer_silent_load_.valid() || !r_) return;
    const bool wait = CoursePreview::wait_for_pictures;
    if (dealer_ring_from_ >= 0 && dealer_ring_ready_ < 0 && L < dealer_car_wait_until_) return;
    if (!wait && dealer_silent_load_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    const std::shared_ptr<CarFiles> car = dealer_silent_load_.get();
    std::string err;
    car_ok_ = car && g3d_.use_car(*r_, *car, err);
    if (dealer_ring_from_ >= 0 && dealer_ring_ready_ < 0) {
        dealer_ring_ready_ = L;
        dealer_turn_from_ = L;
        day_shop_.set_car_ready(car_ok_);
        used_dealer_.set_car_ready(car_ok_);
        tuning_dealer_.set_car_ready(car_ok_);
    }
}

void GarageScene::tick_day_shop(int64_t L, const PadFrame& in) {
    using Event = dayshop::DayShop::Event;
    using Mode = dayshop::Mode;
    using St = dayshop::DealerState;
    const Mode prev_mode = day_shop_.mode;
    const St prev_state = day_shop_.state;
    const int64_t ex = day_shop_.exit_label();
    if (record_cars_on_ && ex >= 0 && L >= ex) return;   // leave_record_cars
    if (ex >= 0 && L >= ex) {
        restore_dealer_special();
        day_shop_on_ = false;
        return;
    }
    day_shop_.update(L, save_.get(), dealer_data_, day_shop_lens_);
    if (day_shop_.consume_enter_used()) {
        day_shop_on_ = false;
        used_dealer_on_ = true;
        dealer_ring_from_ = dealer_ring_ready_ = dealer_turn_from_ = dealer_car_wait_until_ = -1;
        used_dealer_.open(L, save_.get(), day_shop_lens_);
        used_dealer_log_ = {};
        used_dealer_log_.keep(L - 1, used_dealer_);
        used_dealer_log_.keep(L, used_dealer_);
        day_shop_pad_.reset();
        return;
    }
    if (day_shop_.consume_enter_tuning()) {
        day_shop_on_ = false;
        tuning_dealer_on_ = true;
        dealer_ring_from_ = dealer_ring_ready_ = dealer_turn_from_ = dealer_car_wait_until_ = -1;
        tuning_dealer_.open(L, save_.get(), day_shop_lens_);
        tuning_dealer_log_ = {};
        tuning_dealer_log_.keep(L - 1, tuning_dealer_);
        tuning_dealer_log_.keep(L, tuning_dealer_);
        day_shop_pad_.reset();
        return;
    }
    if (day_shop_.consume_enter_parts_shop()) {
        day_shop_on_ = false;
        parts_shop_on_ = true;
        parts_preview_.reset();
        dealer_ring_from_ = dealer_ring_ready_ = dealer_turn_from_ = dealer_car_wait_until_ = -1;
        parts_shop_.open(L, save_.get(), dealer_data_, parts_shop_lens_);
        parts_shop_log_ = {};
        parts_shop_log_.keep(L - 1, parts_shop_);
        parts_shop_log_.keep(L, parts_shop_);
        day_shop_pad_.reset();
        return;
    }
    if (day_shop_.consume_enter_dress_up()) {
        day_shop_on_ = false;
        dress_up_on_ = true;
        dealer_ring_from_ = dealer_ring_ready_ = dealer_turn_from_ = dealer_car_wait_until_ = -1;
        dress_up_.default_colour = [this](int side, int id) { return sheets::default_colour(*game_, toc_, side, id); };
        dress_up_.colour_ready = true;
        dress_up_.sticker_ready = true;
        dress_up_.open(L, save_.get(), dealer_data_, dress_up_presets_, dress_up_lens_);
        dress_up_log_ = {};
        dress_up_log_.keep(L - 1, dress_up_);
        dress_up_log_.keep(L, dress_up_);
        day_shop_pad_.reset();
        return;
    }
    if (day_shop_.mode == Mode::kMenu && prev_mode != Mode::kMenu) {
        load_menu_car(L);
    }
    // Trigger 3D car load when entering state 1 or state 6 via fade/panel transition.
    if ((day_shop_.mode == Mode::kNewCar && day_shop_.state == St::kCars) &&
        (prev_mode != Mode::kNewCar || (prev_state != St::kCars && prev_state != St::kColours && prev_state != St::kPayment && prev_state != St::kShift && prev_state != St::kBuyCar && prev_state != St::kCarShort))) {
        load_dealer_car(L, false, false, dayshop::car_load_first_wait());
    } else if (day_shop_.mode == Mode::kNewCar && day_shop_.state == St::kTradeCar && prev_state != St::kTradeCar &&
               prev_state != St::kTradeChoice && prev_state != St::kShift) {
        load_dealer_car(L, true, false, dayshop::car_load_first_wait());
    }
    const Event e = day_shop_.tick(L, day_shop_pad_.edges(in), save_.get(), dealer_data_, day_shop_lens_);
    day_shop_log_.keep(L, day_shop_);
    switch (e) {
    case Event::kNone: break;
    case Event::kMove: audio::sound().cue(audio::kCueMove); break;
    case Event::kBlocked: audio::sound().cue(audio::kCueBlocked); break;
    case Event::kOk: audio::sound().cue(audio::kCueOk); break;
    case Event::kCancel: audio::sound().cue(audio::kCueCancel); break;
    case Event::kLoadNewCar:
        audio::sound().cue(audio::kCueMove);
        load_dealer_car(L, false, false, dayshop::car_load_move_wait());
        break;
    case Event::kSwapColour:
        audio::sound().cue(audio::kCueMove);
        load_dealer_car(L, false, true, 0);
        break;
    case Event::kLoadOwnedCar:
        audio::sound().cue(audio::kCueMove);
        load_dealer_car(L, true, false, dayshop::car_load_move_wait());
        break;
    case Event::kStateCar:
        audio::sound().cue(audio::kCueOk);
        open_dealer_pages(L, DealerPagesHost::kDayShop, true, day_shop_.state_car_owned_index());
        break;
    case Event::kCarList:
        audio::sound().cue(audio::kCueOk);
        open_dealer_pages(L, DealerPagesHost::kDayShop, false, day_shop_.state_car_owned_index());
        break;
    case Event::kPurchaseCommit:
        audio::sound().cue(audio::kCueOk);
        art_.kit().refresh_variant();
        art_.kit().cars_changed();
        break;
    case Event::kOpenPlate:
        audio::sound().cue(audio::kCueOk);
        art_.kit().refresh_variant();
        art_.kit().cars_changed();
        keep_behind_plate(day_shop_log_, day_shop_, L);
        plate_from_used_ = false;
        plate_from_tuning_ = false;
        plate_on_ = true;
        plate_fade_ = L;
        plate_.open(L + plateedit::plate_first_delay(), save_.get(), plate_lens_, true);
        plate_log_ = {};
        plate_log_.keep(L - 1, plate_);
        plate_log_.keep(L, plate_);
        plate_pad_.reset();
        day_shop_on_ = false;
        break;
    case Event::kExitHome:
    case Event::kExitHomeMenu:
        audio::sound().cue(audio::kCueCancel);
        break;
    }
}

void GarageScene::draw_day_shop(int64_t L, GsBatch& gs) {
    update_dealer_car(L);
    const dayshop::DayShop& v = day_shop_log_.at(L);
    const bool show_menu_3d = v.mode == dayshop::Mode::kMenu && !game::no_car_yet(art_.kit().save());
    const bool show_3d = v.mode == dayshop::Mode::kNewCar && v.state != dayshop::DealerState::kMakers;
    std::vector<GsDraw> ui;
    if (show_menu_3d) {
        const Garage3D::View mv = partslib::preset_b_view();
        const bool loading = dealer_ring_from_ >= 0 && (dealer_ring_ready_ < 0 || L < dealer_ring_ready_);
        if (g3d_ok_ && car_ok_ && !loading) {
            const double yaw = modelxf::turntable_yaw_deg(dealer_turn_from_ >= 0 ? static_cast<int>(L - dealer_turn_from_) : 0);
            reflect_room(false);
            g3d_.emit(gs, yaw, kStageAll, [&]() {
                std::vector<GsDraw> bd;
                dayshop::DayShopArt::menu_backdrop(art_.kit(), L, v, day_shop_lens_, g3d_.target(), bd);
                for (const GsDraw& d : bd) emit_draw(d, gs);
            }, true, &mv);
            composite_3d(gs);
        } else {
            GsDraw clear;
            clear.clear = true;
            clear.target = &fb_;
            ui.push_back(clear);
            dayshop::DayShopArt::menu_backdrop(art_.kit(), L, v, day_shop_lens_, fb_, ui);
        }
        if (dealer_ring_from_ >= 0) {
            const double cover = dealer_ring_ready_ >= 0 && L >= dealer_ring_ready_ ? art_.car_select().cover_alpha(art_.kit(), L - dealer_ring_ready_) : 0.0;
            if (cover > 0.0) dayshop::DayShopArt::menu_backdrop(art_.kit(), L, v, day_shop_lens_, fb_, ui, cover);
            std::vector<GsDraw> ring;
            art_.car_select().loading(art_.kit(), L, dealer_ring_from_, dealer_ring_ready_, fb_, ring, false, dealer_ring_first_);
            const int32_t sx = gs_q16(mv.shift - 8.0);
            for (GsDraw& d : ring) {
                for (GsVtx& p : d.verts) {
                    p.x += sx;
                    p.y += gs_q16(16.0);
                }
                ui.push_back(std::move(d));
            }
        }
    } else if (show_3d) {
        const bool loading = dealer_ring_from_ >= 0 && L >= dealer_ring_from_ && (dealer_ring_ready_ < 0 || L < dealer_ring_ready_);
        if (g3d_ok_ && car_ok_ && !loading) {
            const double yaw = modelxf::turntable_yaw_deg(dealer_turn_from_ >= 0 ? static_cast<int>(L - dealer_turn_from_) : 0);
            if (v.record && !v.exchange) use_reflection(Garage3D::kRoomNotice);
            else reflect_room(true);
            g3d_.emit(gs, yaw, kStageAll, [&]() {
                std::vector<GsDraw> bd;
                dayshop::DayShopArt::backdrop(art_.kit(), L, g3d_.target(), bd, 1.0, v.record, v.versus);
                for (const GsDraw& d : bd) emit_draw(d, gs);
            });
            composite_3d(gs);
        } else {
            GsDraw clear;
            clear.clear = true;
            clear.target = &fb_;
            ui.push_back(clear);
            dayshop::DayShopArt::backdrop(art_.kit(), L, fb_, ui, 1.0, v.record, v.versus);
        }
        if (dealer_ring_from_ >= 0) {
            // The cover of the ring is the backdrop of the dealer.
            const double cover = dealer_ring_ready_ >= 0 && L >= dealer_ring_ready_ ? art_.car_select().cover_alpha(art_.kit(), L - dealer_ring_ready_) : 0.0;
            if (cover > 0.0) dayshop::DayShopArt::backdrop(art_.kit(), L, fb_, ui, cover, v.record, v.versus);
            art_.car_select().loading(art_.kit(), L, dealer_ring_from_, dealer_ring_ready_, fb_, ui, false, dealer_ring_first_);
        }
    } else {
        GsDraw clear;
        clear.clear = true;
        clear.target = &fb_;
        ui.push_back(clear);
    }
    const bool own = (v.record && v.record_category == 1) || v.state == dayshop::DealerState::kTradeCar || v.state == dayshop::DealerState::kTradeChoice ||
                     v.state == dayshop::DealerState::kTradeConfirm || v.state == dayshop::DealerState::kNoMoneyTrade;
    game::CarStats stats;
    if (show_3d && !own) stats = dayshop::DayShopArt::catalogue_stats(art_.kit(), v.current_model(), dealer_data_);
    dayshop::DayShopArt::draw(art_.kit(), L, v, dealer_data_, day_shop_lens_, show_3d && !own ? &stats : nullptr, fb_, ui,
                              !show_menu_3d);
    for (const GsDraw& d : ui) emit_draw(d, gs);
}

void GarageScene::tick_used_dealer(int64_t L, const PadFrame& in) {
    using Event = dayshop::UsedDealer::Event;
    using St = dayshop::UsedDealerState;
    const St prev_state = used_dealer_.state;
    const int64_t ex = used_dealer_.exit_label();
    if (ex >= 0 && L >= ex) {
        if (used_dealer_.exit_to_home_first_car()) {
            restore_dealer_special();
            used_dealer_on_ = false;
            day_shop_on_ = false;
        } else {
            used_dealer_on_ = false;
            day_shop_.return_from_used_dealer(L, save_.get(), day_shop_lens_, 1);
            day_shop_log_ = {};
            day_shop_log_.keep(L - 1, day_shop_);
            day_shop_log_.keep(L, day_shop_);
            day_shop_on_ = true;
            load_menu_car(L);
        }
        return;
    }
    used_dealer_.update(L, save_.get(), dealer_data_, day_shop_lens_);
    const St st = used_dealer_.state;
    if (st == St::kListings && prev_state == St::kTop) {
        const game::UsedListing* l = used_dealer_.current_listing();
        load_used_car(L, false, 0, l ? &l->record : nullptr, dayshop::used_load_wait());
    } else if (st == St::kSellList && prev_state == St::kTop) {
        load_used_car(L, true, used_dealer_.sell_car_cursor, nullptr, dayshop::owned_load_first_wait());
    } else if (st == St::kTradeCar && prev_state == St::kPayment) {
        load_used_car(L, true, used_dealer_.trade_car_cursor, nullptr, dayshop::owned_load_first_wait());
    } else if (st == St::kPayment && prev_state == St::kTradeCar) {
        const game::UsedListing* l = used_dealer_.current_listing();
        load_used_car(L, false, 0, l ? &l->record : nullptr, dayshop::used_load_wait());
    } else if (prev_state == St::kTradeConfirm && (st == St::kChangeCar || st == St::kNumberPlate)) {
        load_used_car(L, false, 0, &used_dealer_.pending_listing.record, dayshop::used_load_wait());
    }
    const Event e = used_dealer_.tick(L, day_shop_pad_.edges(in), save_.get(), dealer_data_, day_shop_lens_);
    used_dealer_log_.keep(L, used_dealer_);
    switch (e) {
    case Event::kNone: break;
    case Event::kMove: audio::sound().cue(audio::kCueMove); break;
    case Event::kBlocked: audio::sound().cue(audio::kCueBlocked); break;
    case Event::kOk: audio::sound().cue(audio::kCueOk); break;
    case Event::kCancel: audio::sound().cue(audio::kCueCancel); break;
    case Event::kLoadListing: {
        audio::sound().cue(audio::kCueMove);
        const game::UsedListing* l = used_dealer_.current_listing();
        load_used_car(L, false, 0, l ? &l->record : nullptr, dayshop::used_load_wait());
        break;
    }
    case Event::kLoadOwnedCar:
        audio::sound().cue(audio::kCueMove);
        load_used_car(L, true, used_dealer_.current_owned_index(), nullptr, dayshop::owned_load_move_wait());
        break;
    case Event::kStateCar:
        audio::sound().cue(audio::kCueOk);
        open_dealer_pages(L, DealerPagesHost::kUsed, true, used_dealer_.state_car_owned_index());
        break;
    case Event::kDemo:
        audio::sound().cue(audio::kCueOk);
        open_demo(L, DealerPagesHost::kUsed);
        break;
    case Event::kCarList:
        audio::sound().cue(audio::kCueOk);
        open_dealer_pages(L, DealerPagesHost::kUsed, false, used_dealer_.state_car_owned_index());
        break;
    case Event::kPurchaseCommit:
        audio::sound().cue(audio::kCueOk);
        art_.kit().refresh_variant();
        art_.kit().cars_changed();
        break;
    case Event::kSaleCommit:
        audio::sound().cue(audio::kCueOk);
        break;
    case Event::kOpenPlate:
        audio::sound().cue(audio::kCueOk);
        art_.kit().refresh_variant();
        art_.kit().cars_changed();
        keep_behind_plate(used_dealer_log_, used_dealer_, L);
        plate_from_used_ = true;
        plate_on_ = true;
        plate_fade_ = L;
        plate_.open(L + plateedit::plate_first_delay(), save_.get(), plate_lens_, true);
        plate_log_ = {};
        plate_log_.keep(L - 1, plate_);
        plate_log_.keep(L, plate_);
        plate_pad_.reset();
        used_dealer_on_ = false;
        break;
    case Event::kExitShop:
    case Event::kExitHome:
        audio::sound().cue(audio::kCueCancel);
        break;
    }
}

void GarageScene::draw_used_dealer(int64_t L, GsBatch& gs) {
    update_dealer_car(L);
    const dayshop::UsedDealer& v = used_dealer_log_.at(L);
    const bool show_3d = v.shows_car();
    std::vector<GsDraw> ui;
    if (show_3d) {
        const bool loading = dealer_ring_from_ >= 0 && L >= dealer_ring_from_ && (dealer_ring_ready_ < 0 || L < dealer_ring_ready_);
        if (g3d_ok_ && car_ok_ && !loading) {
            const double yaw = modelxf::turntable_yaw_deg(dealer_turn_from_ >= 0 ? static_cast<int>(L - dealer_turn_from_) : 0);
            reflect_room(true);
            g3d_.emit(gs, yaw, kStageAll, [&]() {
                std::vector<GsDraw> bd;
                dayshop::UsedDealerArt::backdrop(art_.kit(), L, g3d_.target(), bd);
                for (const GsDraw& d : bd) emit_draw(d, gs);
            });
            composite_3d(gs);
        } else {
            GsDraw clear;
            clear.clear = true;
            clear.target = &fb_;
            ui.push_back(clear);
            dayshop::UsedDealerArt::backdrop(art_.kit(), L, fb_, ui);
        }
        if (dealer_ring_from_ >= 0) {
            const double cover = dealer_ring_ready_ >= 0 && L >= dealer_ring_ready_ ? art_.car_select().cover_alpha(art_.kit(), L - dealer_ring_ready_) : 0.0;
            if (cover > 0.0) dayshop::UsedDealerArt::backdrop(art_.kit(), L, fb_, ui, cover);
            art_.car_select().loading(art_.kit(), L, dealer_ring_from_, dealer_ring_ready_, fb_, ui, false, dealer_ring_first_);
        }
    } else {
        GsDraw clear;
        clear.clear = true;
        clear.target = &fb_;
        ui.push_back(clear);
    }
    dayshop::UsedDealerArt::draw(art_.kit(), L, v, dealer_data_, day_shop_lens_, fb_, ui);
    for (const GsDraw& d : ui) emit_draw(d, gs);
}

void GarageScene::tick_tuning_dealer(int64_t L, const PadFrame& in) {
    using Event = dayshop::TuningDealer::Event;
    using St = dayshop::TuningDealerState;
    const St prev_state = tuning_dealer_.state;
    const int64_t ex = tuning_dealer_.exit_label();
    if (ex >= 0 && L >= ex) {
        if (tuning_dealer_.exit_to_home_first_car()) {
            restore_dealer_special();
            tuning_dealer_on_ = false;
            day_shop_on_ = false;
        } else {
            tuning_dealer_on_ = false;
            day_shop_.return_from_used_dealer(L, save_.get(), day_shop_lens_, 2);
            day_shop_log_ = {};
            day_shop_log_.keep(L - 1, day_shop_);
            day_shop_log_.keep(L, day_shop_);
            day_shop_on_ = true;
            load_menu_car(L);
        }
        return;
    }
    tuning_dealer_.update(L, save_.get(), dealer_data_, day_shop_lens_);
    const St st = tuning_dealer_.state;
    if (st == St::kCar && prev_state == St::kTop) {
        load_used_car(L, false, 0, &tuning_dealer_.selected_record, dayshop::used_load_wait());
    } else if (st == St::kTradeCar && prev_state == St::kPayment) {
        load_used_car(L, true, tuning_dealer_.trade_car_cursor, nullptr, dayshop::owned_load_first_wait());
    } else if (st == St::kPayment && prev_state == St::kTradeCar) {
        load_used_car(L, false, 0, &tuning_dealer_.selected_record, dayshop::used_load_wait());
    } else if (prev_state == St::kTradeConfirm && (st == St::kChangeCar || st == St::kNumberPlate)) {
        load_used_car(L, false, 0, &tuning_dealer_.pending_record, dayshop::used_load_wait());
    }
    const Event e = tuning_dealer_.tick(L, day_shop_pad_.edges(in), save_.get(), dealer_data_, day_shop_lens_);
    tuning_dealer_log_.keep(L, tuning_dealer_);
    switch (e) {
    case Event::kNone: break;
    case Event::kMove: audio::sound().cue(audio::kCueMove); break;
    case Event::kBlocked: audio::sound().cue(audio::kCueBlocked); break;
    case Event::kOk: audio::sound().cue(audio::kCueOk); break;
    case Event::kCancel: audio::sound().cue(audio::kCueCancel); break;
    case Event::kLoadCar:
        audio::sound().cue(audio::kCueMove);
        load_used_car(L, false, 0, &tuning_dealer_.selected_record, dayshop::used_load_wait());
        break;
    case Event::kSwapColour:
        audio::sound().cue(audio::kCueMove);
        load_used_car(L, false, 0, &tuning_dealer_.selected_record, 0, true);
        break;
    case Event::kLoadOwnedCar:
        audio::sound().cue(audio::kCueMove);
        load_used_car(L, true, tuning_dealer_.current_owned_index(), nullptr, dayshop::owned_load_move_wait());
        break;
    case Event::kStateCar: {
        audio::sound().cue(audio::kCueOk);
        const int idx = tuning_dealer_.state_car_owned_index();
        open_dealer_pages(L, DealerPagesHost::kTuning, true, idx,
                          idx < 0 ? tuning_dealer_.state_car_record().data() : nullptr);
        break;
    }
    case Event::kDemo:
        audio::sound().cue(audio::kCueOk);
        open_demo(L, DealerPagesHost::kTuning);
        break;
    case Event::kCarList:
        audio::sound().cue(audio::kCueOk);
        open_dealer_pages(L, DealerPagesHost::kTuning, false, tuning_dealer_.state_car_owned_index());
        break;
    case Event::kPurchaseCommit:
        audio::sound().cue(audio::kCueOk);
        art_.kit().refresh_variant();
        art_.kit().cars_changed();
        break;
    case Event::kOpenPlate:
        audio::sound().cue(audio::kCueOk);
        art_.kit().refresh_variant();
        art_.kit().cars_changed();
        keep_behind_plate(tuning_dealer_log_, tuning_dealer_, L);
        plate_from_used_ = false;
        plate_from_tuning_ = true;
        plate_on_ = true;
        plate_fade_ = L;
        plate_.open(L + plateedit::plate_first_delay(), save_.get(), plate_lens_, true);
        plate_log_ = {};
        plate_log_.keep(L - 1, plate_);
        plate_log_.keep(L, plate_);
        plate_pad_.reset();
        tuning_dealer_on_ = false;
        break;
    case Event::kExitShop:
    case Event::kExitHome:
        audio::sound().cue(audio::kCueCancel);
        break;
    }
}

void GarageScene::draw_tuning_dealer(int64_t L, GsBatch& gs) {
    update_dealer_car(L);
    const dayshop::TuningDealer& v = tuning_dealer_log_.at(L);
    const bool show_3d = v.shows_car();
    std::vector<GsDraw> ui;
    if (show_3d) {
        const bool loading = dealer_ring_from_ >= 0 && L >= dealer_ring_from_ && (dealer_ring_ready_ < 0 || L < dealer_ring_ready_);
        if (g3d_ok_ && car_ok_ && !loading) {
            const double yaw = modelxf::turntable_yaw_deg(dealer_turn_from_ >= 0 ? static_cast<int>(L - dealer_turn_from_) : 0);
            reflect_room(true);
            g3d_.emit(gs, yaw, kStageAll, [&]() {
                std::vector<GsDraw> bd;
                dayshop::TuningDealerArt::backdrop(art_.kit(), L, g3d_.target(), bd);
                for (const GsDraw& d : bd) emit_draw(d, gs);
            });
            composite_3d(gs);
        } else {
            GsDraw clear;
            clear.clear = true;
            clear.target = &fb_;
            ui.push_back(clear);
            dayshop::TuningDealerArt::backdrop(art_.kit(), L, fb_, ui);
        }
        if (dealer_ring_from_ >= 0) {
            const double cover = dealer_ring_ready_ >= 0 && L >= dealer_ring_ready_ ? art_.car_select().cover_alpha(art_.kit(), L - dealer_ring_ready_) : 0.0;
            if (cover > 0.0) dayshop::TuningDealerArt::backdrop(art_.kit(), L, fb_, ui, cover);
            art_.car_select().loading(art_.kit(), L, dealer_ring_from_, dealer_ring_ready_, fb_, ui, false, dealer_ring_first_);
        }
    } else {
        GsDraw clear;
        clear.clear = true;
        clear.target = &fb_;
        ui.push_back(clear);
    }
    dayshop::TuningDealerArt::draw(art_.kit(), L, v, dealer_data_, day_shop_lens_, fb_, ui);
    for (const GsDraw& d : ui) emit_draw(d, gs);
}

void GarageScene::tick_parts_shop(int64_t L, const PadFrame& in) {
    using Event = partsshop::PartsShop::Event;
    const int64_t ex = parts_shop_.exit_label();
    if (ex >= 0 && L >= ex) {
        parts_shop_on_ = false;
        parts_preview_.reset();
        day_shop_.return_from_used_dealer(L, save_.get(), day_shop_lens_, 3);
        day_shop_log_ = {};
        day_shop_log_.keep(L - 1, day_shop_);
        day_shop_log_.keep(L, day_shop_);
        day_shop_on_ = true;
        art_.kit().cars_changed();
        load_menu_car(L);
        return;
    }
    parts_shop_.update(L, save_.get(), dealer_data_, parts_shop_lens_);
    const Event e = parts_shop_.tick(L, day_shop_pad_.edges(in), save_.get(), dealer_data_, parts_shop_lens_);
    parts_shop_log_.keep(L, parts_shop_);
    switch (e) {
    case Event::kNone: break;
    case Event::kMove: audio::sound().cue(audio::kCueMove); break;
    case Event::kBlocked: audio::sound().cue(audio::kCueBlocked); break;
    case Event::kOk: audio::sound().cue(audio::kCueOk); break;
    case Event::kCancel: audio::sound().cue(audio::kCueCancel); break;
    case Event::kExitShop: audio::sound().cue(audio::kCueCancel); break;
    case Event::kWrite:
        audio::sound().cue(audio::kCueOk);
        art_.kit().cars_changed();
        break;
    }
}

void GarageScene::tick_dress_up(int64_t L, const PadFrame& in) {
    using Event = dressup::DressUp::Event;
    const int64_t ex = dress_up_.exit_label();
    if (ex >= 0 && L >= ex) {
        dress_up_on_ = false;
        day_shop_.return_from_used_dealer(L, save_.get(), day_shop_lens_, 4);
        day_shop_log_ = {};
        day_shop_log_.keep(L - 1, day_shop_);
        day_shop_log_.keep(L, day_shop_);
        day_shop_on_ = true;
        art_.kit().cars_changed();
        load_menu_car(L);
        return;
    }
    const bool car_shown = dress_up_.shows_car();
    dress_up_.update(L, save_.get(), dealer_data_, dress_up_presets_, dress_up_lens_);
    if (dress_up_.leave_to_colour && dress_up_.fade_out_at < 0) {
        dress_up_on_ = false;
        body_color_on_ = true;
        body_color_paint_dirty_ = true;
        dealer_ring_from_ = dealer_ring_ready_ = dealer_turn_from_ = dealer_car_wait_until_ = -1;
        body_color_.open(L, save_.get(), dealer_data_, dress_up_.colour_kind, body_color_lens_);
        body_color_log_ = {};
        body_color_log_.keep(L - 1, body_color_);
        body_color_log_.keep(L, body_color_);
        day_shop_pad_.reset();
        load_menu_car(L);
        return;
    }
    if (dress_up_.leave_to_sticker && dress_up_.fade_out_at < 0) {
        dress_up_on_ = false;
        sticker_tune_on_ = true;
        sticker_cam_snapped_ = false;
        sticker_cam_label_ = -1;
        sticker_tex_written_ = 0;
        dealer_ring_from_ = dealer_ring_ready_ = dealer_turn_from_ = dealer_car_wait_until_ = -1;
        sticker_tune_.open(L, save_.get(), sticker_tune_lens_);
        sticker_tune_log_ = {};
        sticker_tune_log_.keep(L - 1, sticker_tune_);
        sticker_tune_log_.keep(L, sticker_tune_);
        day_shop_pad_.reset();
        load_menu_car(L);
        return;
    }
    if (dress_up_.shows_car() && !car_shown) load_menu_car(L);   // read again with the sheets of the record
    const Event e = dress_up_.tick(L, day_shop_pad_.edges(in), save_.get(), dealer_data_, dress_up_presets_, dress_up_lens_);
    dress_up_log_.keep(L, dress_up_);
    switch (e) {
    case Event::kNone: break;
    case Event::kMove: audio::sound().cue(audio::kCueMove); break;
    case Event::kCategory: audio::sound().cue(3); break;
    case Event::kBlocked: audio::sound().cue(audio::kCueBlocked); break;
    case Event::kOk: audio::sound().cue(audio::kCueOk); break;
    case Event::kCancel: audio::sound().cue(audio::kCueCancel); break;
    case Event::kExitShop: audio::sound().cue(audio::kCueCancel); break;
    case Event::kWrite:
        audio::sound().cue(audio::kCueOk);
        art_.kit().cars_changed();
        break;
    case Event::kEnterColour:
        audio::sound().cue(audio::kCueOk);
        break;
    case Event::kEnterSticker:
        audio::sound().cue(audio::kCueOk);
        break;
    }
}

void GarageScene::repaint_body_color(const bodycolor::BodyColor& v) {
    if (!g3d_ok_ || !dealer_data_.valid) return;
    const auto rec = v.preview_rec();
    const int model = static_cast<int>(rec[8] | (rec[9] << 8));
    const size_t off = static_cast<size_t>(model) * carsetup::kRecBytes;
    if (off + carsetup::kRecBytes > dealer_data_.car_db.size()) return;
    carsetup::CarSetup s;
    s.carbon_bonnet = (rec[0x32] == 1);
    s.carbon_boot = (rec[0x33] == 1);
    carsetup::build_paint_records(dealer_data_.car_db.data() + off, rec.data(), s.paint, s.maziora);
    g3d_.repaint(carmat::PaintTable::from_setup(s));
}

void GarageScene::tick_body_color(int64_t L, const PadFrame& in) {
    using Event = bodycolor::BodyColor::Event;
    const int64_t ex = body_color_.exit_label();
    if (ex >= 0 && L >= ex) {
        body_color_on_ = false;
        body_color_paint_dirty_ = false;
        dress_up_on_ = true;
        dress_up_.return_from_colour(L, body_color_.kind, save_.get(), dealer_data_, dress_up_lens_);
        dress_up_log_ = {};
        dress_up_log_.keep(L - 1, dress_up_);
        dress_up_log_.keep(L, dress_up_);
        art_.kit().cars_changed();
        day_shop_pad_.reset();
        return;
    }
    body_color_.update(L, save_.get(), body_color_lens_);
    const Event e = body_color_.tick(L, day_shop_pad_.edges(in), save_.get(), dealer_data_, body_color_lens_);
    body_color_log_.keep(L, body_color_);
    switch (e) {
    case Event::kNone: break;
    case Event::kMove: audio::sound().cue(audio::kCueMove); break;
    case Event::kBlocked: audio::sound().cue(audio::kCueBlocked); break;
    case Event::kOk: audio::sound().cue(audio::kCueOk); break;
    case Event::kCancel:
    case Event::kExit:
        audio::sound().cue(audio::kCueCancel);
        break;
    case Event::kPreview:
        audio::sound().cue(audio::kCueMove);
        body_color_paint_dirty_ = true;
        break;
    case Event::kWrite:
        audio::sound().cue(audio::kCueOk);
        art_.kit().cars_changed();
        break;
    }
}

void GarageScene::draw_body_color(int64_t L, GsBatch& gs) {
    const bodycolor::BodyColor& v = body_color_log_.at(L);
    std::vector<GsDraw> ui;
    size_t under = bodycolor::BodyColorArt::draw(art_.kit(), L, v, dealer_data_, body_color_lens_, day_shop_lens_, fb_, ui);
    update_dealer_car(L);
    const bool ready = dealer_ring_ready_ >= 0 && L >= dealer_ring_ready_;
    const auto backdrop = [&]() {
        for (size_t i = 0; i < under; ++i) {
            GsDraw d = ui[i];
            d.target = &g3d_.target();
            emit_draw(d, gs);
        }
    };
    if (g3d_ok_ && car_ok_ && ready) {
        repaint_body_color(v);
        use_reflection(Garage3D::kRoomDressUp);
        g3d_.emit(gs, modelxf::turntable_yaw_deg(static_cast<int>(L - dealer_turn_from_)), kStageAll, backdrop);
        composite_3d(gs);
    } else {
        gs.clear_target(fb_);
        for (size_t i = 0; i < under; ++i) emit_draw(ui[i], gs);
    }
    if (dealer_ring_from_ >= 0) {
        std::vector<GsDraw> ring;
        art_.car_select().loading(art_.kit(), L, dealer_ring_from_, dealer_ring_ready_, fb_, ring, false, dealer_ring_first_);
        for (const GsDraw& d : ring) emit_draw(d, gs);
    }
    for (size_t i = under; i < ui.size(); ++i) emit_draw(ui[i], gs);
}

void GarageScene::tick_sticker_tune(int64_t L, const PadFrame& in) {
    using Event = stickertune::StickerTune::Event;
    const int64_t ex = sticker_tune_.exit_label();
    if (ex >= 0 && L >= ex) {
        sticker_tune_on_ = false;
        sticker_tex_written_ = 0;
        dress_up_on_ = true;
        dress_up_.return_from_sticker(L, save_.get(), dealer_data_, dress_up_lens_);
        dress_up_log_ = {};
        dress_up_log_.keep(L - 1, dress_up_);
        dress_up_log_.keep(L, dress_up_);
        art_.kit().cars_changed();
        day_shop_pad_.reset();
        return;
    }
    sticker_tune_.update(L, sticker_tune_lens_);
    const Event e = sticker_tune_.tick(L, day_shop_pad_.edges(in), save_.get(), sticker_tune_lens_);
    sticker_tune_log_.keep(L, sticker_tune_);
    switch (e) {
    case Event::kNone: break;
    case Event::kMove: audio::sound().cue(audio::kCueMove); break;
    case Event::kBlocked: audio::sound().cue(audio::kCueBlocked); break;
    case Event::kOk: audio::sound().cue(audio::kCueOk); break;
    case Event::kCancel:
    case Event::kExit:
        audio::sound().cue(audio::kCueCancel);
        break;
    case Event::kWrite:
        audio::sound().cue(audio::kCueOk);
        art_.kit().cars_changed();
        break;
    }
}

void GarageScene::draw_sticker_tune(int64_t L, GsBatch& gs) {
    const stickertune::StickerTune& v = sticker_tune_log_.at(L);
    std::vector<GsDraw> ui;
    size_t under = stickertune::StickerTuneArt::draw(art_.kit(), L, v, sticker_bonus_, sticker_tune_lens_, fb_, ui);
    update_dealer_car(L);
    const bool ready = dealer_ring_ready_ >= 0 && L >= dealer_ring_ready_;
    const auto backdrop = [&]() {
        for (size_t i = 0; i < under; ++i) {
            GsDraw d = ui[i];
            d.target = &g3d_.target();
            emit_draw(d, gs);
        }
    };
    if (g3d_ok_ && car_ok_ && ready) {
        if (v.written != sticker_tex_written_ && r_) {
            std::string serr;
            if (!g3d_.set_stickers(*r_, toc_, *game_, v.car.data() + stickertune::kStickerOff, serr)) {
                log_info("sticker_tune: sticker refresh failed: %s", serr.c_str());
            }
            sticker_tex_written_ = v.written;
        }
        // Camera views 1..4 (sticker_tune.md sections 4, 6), eased with parts_library.md 8.2 (no turntable).
        constexpr float kPiF = 3.14159265358979323846f;
        static constexpr float kViewYaw[5] = {0.0f, -0.5f * kPiF, 0.5f * kPiF, -kPiF, 0.0f};
        const float target_yaw = kViewYaw[stickertune::view_of_point(v.point)];
        if (!sticker_cam_snapped_) {
            sticker_cam_yaw_ = target_yaw;
            sticker_cam_snapped_ = true;
            sticker_cam_label_ = L;
        } else {
            int64_t steps = (L > sticker_cam_label_) ? std::min<int64_t>(L - sticker_cam_label_, 300) : 0;
            for (int64_t i = 0; i < steps; ++i) {
                float d = target_yaw - sticker_cam_yaw_;
                while (d > kPiF) d -= 2.0f * kPiF;
                while (d < -kPiF) d += 2.0f * kPiF;
                sticker_cam_yaw_ += d / 10.0f;
            }
            sticker_cam_label_ = L;
        }
        const Garage3D::View cam = partslib::preset_a_view(0.0f, sticker_cam_yaw_, 0.0f, 0.0f, 0.0f);
        use_reflection(Garage3D::kRoomDressUp);
        g3d_.emit(gs, 0.0, kStageAll, backdrop, true, &cam);
        composite_3d(gs);
    } else {
        gs.clear_target(fb_);
        for (size_t i = 0; i < under; ++i) emit_draw(ui[i], gs);
    }
    if (dealer_ring_from_ >= 0) {
        std::vector<GsDraw> ring;
        art_.car_select().loading(art_.kit(), L, dealer_ring_from_, dealer_ring_ready_, fb_, ring, false, dealer_ring_first_);
        for (const GsDraw& d : ring) emit_draw(d, gs);
    }
    for (size_t i = under; i < ui.size(); ++i) emit_draw(ui[i], gs);
}

void GarageScene::draw_dress_up(int64_t L, GsBatch& gs) {
    const dressup::DressUp& v = dress_up_log_.at(L);
    std::vector<GsDraw> ui;
    const auto sheet = [&](home::HomeArt::Ctx& cx, std::vector<GsDraw>& out, bool second) {
        (void)cx;
        if (!second) {
            sheet_preview_.sync(*r_, *game_, toc_, v.current_side(), v.placing_side(), v.work_side(v.current_side()),
                                v.state == dressup::State::kInspectSheet);
        }
        sheet_preview_.draw(out, fb_, second);
    };
    size_t under = dressup::DressUpArt::draw(art_.kit(), L, v, dress_up_lens_, fb_, ui, sheet);
    if (v.shows_car()) {
        update_dealer_car(L);
        const bool ready = dealer_ring_ready_ >= 0 && L >= dealer_ring_ready_;
        const auto backdrop = [&]() {
            for (size_t i = 0; i < under; ++i) {
                GsDraw d = ui[i];
                d.target = &g3d_.target();
                emit_draw(d, gs);
            }
        };
        if (g3d_ok_ && car_ok_ && ready) {
            use_reflection(Garage3D::kRoomDressUp);
            g3d_.emit(gs, modelxf::turntable_yaw_deg(static_cast<int>(L - dealer_turn_from_)), kStageAll, backdrop);
            composite_3d(gs);
        } else {
            gs.clear_target(fb_);
            for (size_t i = 0; i < under; ++i) emit_draw(ui[i], gs);
        }
        if (dealer_ring_from_ >= 0) {
            std::vector<GsDraw> ring;
            art_.car_select().loading(art_.kit(), L, dealer_ring_from_, dealer_ring_ready_, fb_, ring, false, dealer_ring_first_);
            for (const GsDraw& d : ring) emit_draw(d, gs);
        }
    } else if (under > 0 && g3d_ok_) {   // the full-height stage goes through the vertical filter of the field copy
        gs.clear_target(g3d_.target());
        for (size_t i = 0; i < under; ++i) {
            GsDraw d = ui[i];
            d.target = &g3d_.target();
            emit_draw(d, gs);
        }
        composite_3d(gs);
    } else {
        under = 0;
        gs.clear_target(fb_);
    }
    for (size_t i = under; i < ui.size(); ++i) emit_draw(ui[i], gs);
}

void GarageScene::draw_parts_shop(int64_t L, GsBatch& gs) {
    const partsshop::PartsShop& v = parts_shop_log_.at(L);
    const bool show_3d = g3d_ok_ && r_ && v.uses_3d_preview();
    partslib::PartsPreview::Kind kind = partslib::PartsPreview::Kind::kNone;
    if (show_3d) {
        const partsshop::State active = partsshop::PartsShop::is_popup_state(v.state) ? v.under : v.state;
        // Hand the preview record (hovered part fitted) to the existing PARTS LIBRARY preview path.
        partslib::Parts pv;
        pv.entry = 2;   // 10 dress-up rows (0x1D..0x26), matching game::shop_row_to_cat
        pv.rec = v.preview_rec();
        pv.selected_part = v.hovered_id();
        pv.preview_view = v.wheel_view;
        pv.cat = v.g;
        pv.row = v.row;
        pv.side = v.side;
        pv.opt_cursor[0] = v.opt_cursor[0];
        pv.opt_cursor[1] = v.opt_cursor[1];
        pv.opt_cursor[2] = v.opt_cursor[2];
        if (active == partsshop::State::kMufflerList) pv.page = partslib::Parts::Page::kMufflerList;
        else if (active == partsshop::State::kMufflerTip) pv.page = partslib::Parts::Page::kMufflerTip;
        else if (v.g == 6) pv.page = partslib::Parts::Page::kWheelList;
        else if (active == partsshop::State::kFixedItem) pv.page = partslib::Parts::Page::kDressPreview;
        else if (active == partsshop::State::kItemList) pv.page = partslib::Parts::Page::kPartList;
        else pv.page = partslib::Parts::Page::kOptionList;
        pv.under = pv.page;
        kind = partslib::PartsPreview::kind_of(pv);
        if (!parts_data_.valid) {
            std::string perr;
            partslib::load_data(*game_, *save_, parts_data_, perr);
        }
        if (kind != partslib::PartsPreview::Kind::kNone) {
            parts_preview_.sync(*r_, g3d_, toc_, *game_, *save_, pv, parts_data_);
        }
        parts_preview_.step(L, pv, g3d_, parts_data_);
    }
    std::vector<GsDraw> ui;
    const size_t under = partsshop::PartsShopArt::draw(art_.kit(), L, v, dealer_data_, parts_shop_lens_,
                                                       game_, save_.get(), fb_, ui);
    if (show_3d && kind != partslib::PartsPreview::Kind::kNone && parts_preview_.ready()) {
        auto backdrop = [&]() {
            for (size_t i = 0; i < under; ++i) {
                GsDraw d = ui[i];
                d.target = &g3d_.target();
                emit_draw(d, gs);
            }
        };
        if (kind == partslib::PartsPreview::Kind::kMuffler) {
            g3d_.emit_muffler(gs, parts_preview_.view(), parts_preview_.muffler_class(),
                              parts_preview_.muffler_mesh(), backdrop);
        } else {
            const garage::Garage3D::View view = parts_preview_.view();
            reflect_room(false);
            g3d_.emit(gs, parts_preview_.yaw_deg(), kStageAll, backdrop, true, &view);
        }
        composite_3d(gs);
        for (size_t i = under; i < ui.size(); ++i) emit_draw(ui[i], gs);
    } else {
        gs.clear_target(fb_);
        for (const GsDraw& d : ui) emit_draw(d, gs);
    }
}

void GarageScene::tick_test_run(int64_t L, const PadFrame& in) {
    struct Button {
        uint16_t bit;
        TestRunTimeline::Cmd cmd;
        const char* name;
    };
    static const Button kButtons[] = {{pad::kLeft, TestRunTimeline::Cmd::kLeft, "left"},
                                      {pad::kRight, TestRunTimeline::Cmd::kRight, "right"},
                                      {pad::kUp, TestRunTimeline::Cmd::kUp, "up"},
                                      {pad::kDown, TestRunTimeline::Cmd::kDown, "down"},
                                      {pad::kCross, TestRunTimeline::Cmd::kOk, "cross"},
                                      {pad::kTriangle, TestRunTimeline::Cmd::kCancel, "cancel"}};
    for (const Button& b : kButtons) {
        if ((in.triggered & b.bit) == 0) continue;
        const int screen_before = test_.view(L).screen;
        const TestRunTimeline::Outcome o = test_.press(L, b.cmd);
        if (o != TestRunTimeline::Outcome::kNone) audio::sound().cue(b.cmd == TestRunTimeline::Cmd::kOk ? audio::kCueOk : b.cmd == TestRunTimeline::Cmd::kCancel ? audio::kCueCancel : audio::kCueMove);
        // The course lists and their option pages have their own song (FUN_0020C640), by the day / night byte of the save. PCSX2_ref starts it
        // while the screen is black: as soon as its data is there. The song of the tiles is heard again 16 frames after their first picture.
        if (o == TestRunTimeline::Outcome::kScreen && screen_before == kScreenTiles && test_.opens_list()) audio::sound().music(course_song(), 41, 42);
        if (o == TestRunTimeline::Outcome::kScreen && screen_before == kScreenList && b.cmd == TestRunTimeline::Cmd::kCancel) audio::sound().music_again(42, static_cast<int>(kTestFadeLen + test_black()) + 16);
        if (o == TestRunTimeline::Outcome::kBackToTune) {
            // CANCEL on state 0: TUNE UP is rebuilt at the fade-in label with its cursor on TEST RUN (row 4).
            tune_.reset(test_.back_first(), kTuneItems - 1);
            tune_build_ = test_.back_first();
            if (log_) log_info("test_run: CANCEL tick=%llu (label %lld): back to TUNE UP at %lld", static_cast<unsigned long long>(clock_),
                               static_cast<long long>(L), static_cast<long long>(tune_build_));
        } else if (o == TestRunTimeline::Outcome::kRaceRequested) {
            if (load_waits::reference) {
                start_race(L, L + kRaceShowAfterPress);
            } else {
                audio::sound().music(audio::kSongNone, audio::kRaceFadeOut);
                race_load_at_ = L + kTestFadeLen + modesel::kDisplayLag + 1;
            }
        } else if (log_ && o != TestRunTimeline::Outcome::kNone) {
            log_info("test_run: %s tick=%llu (label %lld): %s", b.name, static_cast<unsigned long long>(clock_),
                     static_cast<long long>(L), o == TestRunTimeline::Outcome::kMoved ? "moved" : "screen");
        }
    }
}

void GarageScene::tick_go_pass(int64_t L, const PadFrame& in) {
    using Event = GoPassState::Event;
    const int64_t ex = go_pass_.fade_exit_label();
    if (ex >= 0 && L >= ex) {
        if (go_pass_.fade_to_category) {
            go_pass_on_ = false;
            category_on_ = true;
            category_log_ = {};
            std::string ecat;
            if (!CategoryArt::load_course(art_.kit(), *game_, go_pass_.course, ecat)) {
                log_info("category: course %d art not loaded: %s", go_pass_.course, ecat.c_str());
            }
            category_.open(ex, go_pass_.course, go_pass_.category_type, category_table_, *save_, category_lens_);
            log_info("category: open course=%d type=%d table=%d events=%zu (label %lld)",
                     go_pass_.course, go_pass_.category_type, category_.table_idx,
                     category_.event_list.size(), static_cast<long long>(ex));
        } else if (go_pass_.fade_to_parking) {
            go_pass_on_ = false;
            parking_on_ = true;
            parking_log_ = {};
            if (parking_rng_ == 0) {
                parking_rng_ = static_cast<uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count());
                if (parking_rng_ == 0) parking_rng_ = 1u;
            }
            fill_parked_rivals(save_->sys, art_.info().rivals(), go_pass_.course, parking_rng_);
            parking_.open_from_go_pass(ex, go_pass_.course, *save_);
            if (log_) log_info("go_pass: ENTER PARKING course=%d (label %lld)", go_pass_.course, static_cast<long long>(ex));
        } else if (go_pass_.fade_to_practice) {
            go_pass_on_ = false;
            practice_on_ = true;
            practice_log_ = {};
            practice_.open(ex, go_pass_.course, go_pass_.practice_kind, *save_, practice_lens_);
            if (log_) log_info("go_pass: PRACTICE course=%d kind=%d (label %lld)", go_pass_.course, go_pass_.practice_kind, static_cast<long long>(ex));
        } else if (go_pass_.fade_to_film) {
            go_pass_on_ = false;
            film_course_ = go_pass_.course;
            film_next_ = FilmNext::kGoPassMenu;
            if (r_) preview_.close(*r_);   // the course film starts again after it
            char path[64];
            std::snprintf(path, sizeof(path), "MOV/MV0/03_CRS%02d.PSS", go_pass_.course + 1);
            film_.open(*game_, {path}, ex + load_waits::frames(37, 1));
        } else {
            go_pass_on_ = false;
        }
        return;
    }
    const uint32_t raw_cat_mask = category_table_.loaded() ? category_table_.type_mask(*save_, go_pass_.course) : 0u;
    const Event e = go_pass_.tick(L, in.triggered, *save_, parts_data_.valid ? &parts_data_.parts : nullptr, raw_cat_mask);
    if (go_pass_.tyre_committed) {
        go_pass_.tyre_committed = false;
        art_.kit().cars_changed();
        if (log_) log_info("go_pass: tyre side=%d part=%d", go_pass_.tyre_side, go_pass_.tyre_part);
    }
    switch (e) {
    case Event::kNone: break;
    case Event::kMove: audio::sound().cue(audio::kCueMove); break;
    case Event::kBlocked: audio::sound().cue(audio::kCueBlocked); break;
    case Event::kOk:
    case Event::kEnterCategory:
    case Event::kEnterParking:
    case Event::kEnterPractice: audio::sound().cue(audio::kCueOk); break;
    case Event::kEnterFilm:
        audio::sound().cue(audio::kCueOk);
        audio::sound().music(audio::kSongNone, audio::kRaceFadeOut);
        break;
    case Event::kCancel:
    case Event::kExitHome: audio::sound().cue(audio::kCueCancel); break;
    }
}

void GarageScene::tick_parking(int64_t L, const PadFrame& in) {
    using Event = ParkingState::Event;
    const int64_t ex = parking_.fade_exit_label();
    if (ex >= 0 && L >= ex && !parking_.fade_to_battle) {
        parking_on_ = false;
        go_pass_on_ = true;
        go_pass_log_ = {};
        go_pass_.open_from_parking(ex, *save_, parking_.course);
        if (r_) parking_3d_.unload(*r_);
        if (log_) log_info("parking: back to GO PASS course=%d (label %lld)", parking_.course, static_cast<long long>(ex));
        return;
    }
    if (parking_.info_at >= 0) {
        tick_course_data(L, in);
        return;
    }
    const Event e = parking_.tick(L, in.triggered, *save_, art_.info().rivals());
    if (e == Event::kOk && parking_.state == ParkingState::State::kProfile)
        parking_.text_steps = std::max(InfoArt::profile_lines(art_.kit(), parking_.current_rival(*save_)) - kProfileLines + 1, 0);
    switch (e) {
    case Event::kNone: break;
    case Event::kCourseData:
        audio::sound().cue(audio::kCueOk);
        open_course_data(L);
        break;
    case Event::kMove:
    case Event::kSlotChanged: audio::sound().cue(audio::kCueMove); break;
    case Event::kBlocked: audio::sound().cue(audio::kCueBlocked); break;
    case Event::kOk:
    case Event::kAreaChanged: audio::sound().cue(audio::kCueOk); break;
    case Event::kCancel:
    case Event::kBackToGoPass: audio::sound().cue(audio::kCueCancel); break;
    case Event::kStartBattle:
        audio::sound().cue(audio::kCueOk);
        audio::sound().music(audio::kSongNone, audio::kRaceFadeOut);
        parking_race_load_at_ = L + kGoPassFadeLen + modesel::kDisplayLag + 1;
        if (r_) parking_3d_.unload(*r_);
        break;
    }
}

// COURSE DATA of the parking area or TIE-UP SPONSOR: the map page of COURSE INFO for the race against this rival (FUN_0024A640).
void GarageScene::open_course_data_rival(int64_t first, int rival_id, int course) {
    const RivalTable::BattleParams bp = art_.info().rivals().battle_params(rival_id);
    info_ = {};
    info_.item = kCourseInfoItem;
    info_.first = first;
    if (rival_id >= 0x1BF)   // rivals of the story and bosses: always the whole course downhill
        info_.course.open_battle(info_.first, course, 9, 0, false);
    else if (bp.course == 0x14)   // the race is a GYMKHANA level
        info_.course.open_gymkhana(info_.first, std::clamp(static_cast<int>(bp.points[0]) - 1, 0, 9));
    else
        info_.course.open_battle(info_.first, course, static_cast<int16_t>(bp.start_pos[0]), static_cast<int16_t>(bp.start_pos[1]),
                                 bp.battle_kind == 1 || bp.battle_kind == 6);
    info_pad_.reset();
}

void GarageScene::open_course_data(int64_t L) {
    const int id = parking_.current_rival(*save_);
    open_course_data_rival(L + kCancelFade + load_waits::frames(41, 1), id, parking_.course);
    info_.keep(L);
    if (log_) log_info("parking: COURSE DATA of rival %d, course %d, points %d to %d (label %lld)", id, parking_.course, info_.course.start(),
                       info_.course.goal(), static_cast<long long>(L));
}

void GarageScene::tick_course_data(int64_t L, const PadFrame& in) {
    const uint16_t edges = info_pad_.edges(in);
    if (info_.leave >= 0) {
        if (L >= info_.end()) {
            if (sponsor_course_on_) {
                sponsor_course_exit_ = info_.end();
                sponsor_course_on_ = false;
                info_ = {};
            } else if (tour_course_on_) {
                const int64_t back = info_.leave + kCancelFade + load_waits::frames(30, 1);
                if (L + 1 < back) return;
                tour_course_on_ = false;
                back_to_tour(back);
                info_ = {};
            } else if (category_on_) category_.back_from_info(info_.end(), category_lens_);
            else if (practice_on_) practice_.back_from_info(info_.end(), practice_lens_);
            else parking_.back_from_info(info_.end());   // the original reads the cars again
        }
        return;
    }
    const CourseInfo::Event e = info_.course.tick(L, edges);
    info_.keep(L);
    if (e == CourseInfo::Event::kNone) return;
    const bool left = e == CourseInfo::Event::kLeave;
    audio::sound().cue(e == CourseInfo::Event::kMove ? audio::kCueMove : e == CourseInfo::Event::kBlocked ? audio::kCueBlocked
                       : left && info_.course.leave_ok ? audio::kCueOk : audio::kCueCancel);
    if (left) info_.leave = L;
}

void GarageScene::tick_practice(int64_t L, const PadFrame& in) {
    using Event = PracticeState::Event;
    const int64_t ex = practice_.fade_exit_label();
    if (ex >= 0 && L >= ex && practice_.fade_to_go_pass) {
        practice_on_ = false;
        go_pass_on_ = true;
        go_pass_log_ = {};
        go_pass_.practice_in_len = practice_lens_.gp_in;
        go_pass_.practice_out_len = practice_lens_.gp_out;
        go_pass_.open_from_practice(ex, *save_, practice_.course, practice_.kind);
        if (log_) log_info("practice: back to GO PASS course=%d kind=%d (label %lld)",
                           practice_.course, practice_.kind, static_cast<long long>(ex));
        return;
    }
    if (practice_.info_at >= 0) {
        tick_course_data(L, in);
        return;
    }
    const Event e = practice_.tick(L, in.triggered, *save_, practice_lens_);
    switch (e) {
    case Event::kNone: break;
    case Event::kMove: audio::sound().cue(audio::kCueMove); break;
    case Event::kBlocked: audio::sound().cue(audio::kCueBlocked); break;
    case Event::kOk: audio::sound().cue(audio::kCueOk); break;
    case Event::kCancel:
    case Event::kBackToGoPass: audio::sound().cue(audio::kCueCancel); break;
    case Event::kCourseData:
        audio::sound().cue(audio::kCueOk);
        open_course_data_practice(L);
        break;
    case Event::kStartPractice:
        start_practice(practice_.course, practice_.start, practice_.goal, practice_.kind, 1 - practice_.assist);
        break;
    }
}

void GarageScene::open_course_data_practice(int64_t L) {
    info_ = {};
    info_.item = kCourseInfoItem;
    info_.first = L + kCancelFade + load_waits::frames(1, 1);
    info_.course.open_battle(info_.first, practice_.course, practice_.start, practice_.goal, practice_.kind == 1);
    info_.keep(L);
    info_pad_.reset();
    if (log_) log_info("practice: COURSE DATA course=%d points %d to %d kind=%d (label %lld)",
                       practice_.course, practice_.start, practice_.goal, practice_.kind, static_cast<long long>(L));
}

void GarageScene::start_practice(int course, int start, int goal, int kind, int assist) {
    audio::sound().cue(audio::kCueOk);
    practice_load_at_ = static_cast<int64_t>(clock_) + modesel::kLabelOfTick + kGoPassFadeLen + modesel::kDisplayLag + 1 + load_waits::frames(practice_.kind == 1 ? 359 : 357, 0);
    log_info("practice: start course=%d start=%d goal=%d kind=%d assist=%d",
             course, start, goal, kind, assist);
}

void GarageScene::tick_category(int64_t L, const PadFrame& in) {
    using Event = CategoryState::Event;
    const int64_t ex = category_.fade_exit_label();
    if (ex >= 0 && L >= ex && category_.fade_to_go_pass) {
        category_on_ = false;
        go_pass_on_ = true;
        go_pass_log_ = {};
        go_pass_.practice_in_len = practice_lens_.gp_in;
        go_pass_.practice_out_len = practice_lens_.gp_out;
        go_pass_.category_type_in_len = category_lens_.type_in;
        go_pass_.category_type_out_len = category_lens_.type_out;
        const uint32_t raw_mask = category_table_.loaded() ? category_table_.type_mask(*save_, category_.course) : 0u;
        go_pass_.open_from_category(ex, *save_, category_.course, category_.screen_type, raw_mask);
        log_info("category: back to GO PASS course=%d type=%d (label %lld)",
                 category_.course, category_.screen_type, static_cast<long long>(ex));
        return;
    }
    if (category_.info_at >= 0) {
        tick_course_data(L, in);
        return;
    }
    game::CategoryCarMetrics metrics;
    if (save_->usable()) {
        game::CarStats cs;
        std::string merr;
        if (game::car_stats(*game_, static_cast<uint32_t>(static_cast<uint16_t>(save_->car_model())),
                            save_->car_record(), cs, merr)) {
            metrics.weight_kg = cs.weight_kg;
            metrics.ps = cs.ps;
            metrics.torque_kgm = cs.torque_x10 / 10;
            metrics.valid = true;
        }
    }
    const Event e = category_.tick(L, in.triggered, category_table_, *save_,
                                   dealer_data_.car_db, metrics.valid ? &metrics : nullptr, category_lens_);
    switch (e) {
    case Event::kNone: break;
    case Event::kMove:
        audio::sound().cue(audio::kCueMove);
        log_info("category: event table=%d idx=%d cursor=%d",
                 category_.table_idx, category_.current_event_index(), category_.cursor);
        break;
    case Event::kBlocked:
        audio::sound().cue(audio::kCueBlocked);
        if (category_.state == CategoryState::State::kRefused) {
            log_info("category: refused state=%d msg=0x%X param=%u",
                     category_.refused_state, category_.refused_msg, category_.refused_param);
        }
        break;
    case Event::kOk: audio::sound().cue(audio::kCueOk); break;
    case Event::kCancel:
    case Event::kBackToGoPass: audio::sound().cue(audio::kCueCancel); break;
    case Event::kCourseData:
        audio::sound().cue(audio::kCueOk);
        open_course_data_category(L);
        break;
    case Event::kStartRace:
        if (category_.is_gymkhana()) {
            const game::CategoryEvent ev = gymkhana_table_.make_event(category_.course, category_.gym_level, category_.gym_mode == 1);
            start_category_race(ev, 1 - category_.assist);
        } else if (const auto* ev = category_.current_event(category_table_)) {
            start_category_race(*ev, 1 - category_.assist);
        }
        break;
    }
}

void GarageScene::open_course_data_category(int64_t L) {
    const bool gym = category_.is_gymkhana();
    const auto* ev = gym ? nullptr : category_.current_event(category_table_);
    if (!gym && !ev) return;
    info_ = {};
    info_.item = kCourseInfoItem;
    info_.first = L + kCancelFade + load_waits::frames(1, 1);
    if (gym) {
        info_.first = L + kCancelFade + load_waits::frames(23, 1);
        info_.course.open_gymkhana(info_.first, category_.gym_level);
        info_.keep(L);
        info_pad_.reset();
        log_info("category: COURSE DATA of the gymkhana, level %d (label %lld)", category_.gym_level + 1, static_cast<long long>(L));
        return;
    }
    info_.course.open_battle(info_.first, ev->course, ev->start_pt, ev->goal_pt, ev->kind == 1);
    info_.keep(L);
    info_pad_.reset();
    log_info("category: COURSE DATA course=%d points %u to %u kind=%u (label %lld)",
             ev->course, ev->start_pt, ev->goal_pt, ev->kind, static_cast<long long>(L));
}

void GarageScene::start_category_race(const game::CategoryEvent& ev, int assist) {
    audio::sound().cue(audio::kCueOk);
    category_race_ev_ = ev;
    category_race_table_ = category_.table_idx;
    category_race_gym_ = category_.is_gymkhana();
    category_race_gym_level_ = category_.gym_level;
    category_race_index_ = category_race_gym_ ? category_.gym_level : category_.current_event_index();
    category_race_screen_type_ = category_.screen_type;
    category_race_assist_ = assist;
    const uint8_t* car_rec = save_->usable() ? save_->car_record() : nullptr;
    category_race_sponsor_bonus_ = gymkhana_table_.sponsor_bonus(car_rec, category_race_table_, category_race_gym_level_);
    category_load_at_ = static_cast<int64_t>(clock_) + modesel::kLabelOfTick + kGoPassFadeLen + modesel::kDisplayLag + 1;
    log_info("category: race start table=%d idx=%d course=%u kind=%u start=%u goal=%u assist=%d bonus=%d",
             category_race_table_, category_race_index_, ev.course, ev.kind, ev.start_pt, ev.goal_pt, assist, category_race_sponsor_bonus_);
}

void GarageScene::draw_category_page(int64_t L, GsBatch& gs) {
    const CategoryState& now = category_log_.at(L, category_);
    if (r_) preview_.close(*r_);
    if (L < now.frame_first) {   // the page before it is gone, this one is not there yet
        gs.clear_target(fb_);
        return;
    }
    std::vector<GsDraw> ui;
    GsDraw clear;
    clear.clear = true;
    clear.target = &fb_;
    ui.push_back(clear);
    CategoryArt::draw(art_.kit(), L, now, category_table_, category_lens_,
                      parts_data_.valid ? &parts_data_.parts : nullptr, &dealer_data_.car_db, fb_, ui, &gymkhana_table_);
    for (const GsDraw& d : ui) emit_draw(d, gs);
}

void GarageScene::draw_practice(int64_t L, GsBatch& gs) {
    const PracticeState& now = practice_log_.at(L, practice_);
    if (r_) preview_.close(*r_);
    std::vector<GsDraw> ui;
    GsDraw clear;
    clear.clear = true;
    clear.target = &fb_;
    ui.push_back(clear);
    practice_art_.draw(art_.kit(), L, now, practice_table_, practice_lens_, fb_, ui);
    for (const GsDraw& d : ui) emit_draw(d, gs);
}

void GarageScene::draw_go_pass(int64_t L, GsBatch& gs) {
    const GoPassState& now = go_pass_log_.at(L, go_pass_);
    if (L < now.frame_first) {   // the race before it is gone, it is not there yet
        gs.clear_target(fb_);
        return;
    }
    const bool on_tyre_list = (now.page == GoPassState::Page::kTyreList || now.page == GoPassState::Page::kTyreDone);
    if (r_ && !on_tyre_list) preview_.update(*r_, *game_, true, now.black(L), now.course, now.night, now.frame_first, L);
    std::vector<GsDraw> ui;
    GsDraw clear;
    clear.clear = true;
    clear.target = &fb_;
    ui.push_back(clear);
    GsDraw film;
    const bool has_film = !on_tyre_list && !now.black(L) && preview_.picture(fb_, film);
    parking_art_.draw_go_pass(art_.kit(), L, now, fb_, ui, has_film ? &film : nullptr, save_.get(), &parts_data_);
    for (const GsDraw& d : ui) emit_draw(d, gs);
}

void GarageScene::draw_parking(int64_t L, GsBatch& gs) {
    if (L < parking_from_) {
        gs.clear_target(fb_);
        return;
    }
    const ParkingState& now = parking_log_.at(L, parking_);
    if (r_) preview_.close(*r_);
    std::vector<GsDraw> ui;
    const bool card_view = (now.state != ParkingState::State::kMap);
    if (card_view && g3d_ok_ && r_) {
        std::string e3;
        parking_3d_.load_env(*r_, toc_, *game_, now.env_group, now.night, now.weather, now.area, e3);
        parking_3d_.load_area_cars(*r_, toc_, *game_, *save_, art_.info().rivals(), now.area);
        parking_3d_.emit(gs, g3d_.target(), g3d_.depth(), now, L);
        composite_3d(gs);
        const float cover = now.cars_ready >= 0 ? static_cast<float>(art_.car_select().cover_alpha(art_.kit(), L - now.cars_ready)) : 0.0f;
        if (cover > 0.0f) {   // black at the top, grey 64 at the bottom
            const float W = static_cast<float>(Renderer::kTargetW), H = static_cast<float>(Renderer::kTargetH);
            const float a = std::floor(128.0f * cover + 0.5f);
            const auto vtx = [&](float x, float y) { const float g = y > 0.0f ? 64.0f : 0.0f; return GsVertex{x * W, y * H, 0, 0, g, g, g, a, 0}; };
            const GsVertex c1[3] = {vtx(0, 0), vtx(1, 0), vtx(0, 1)}, c2[3] = {vtx(1, 0), vtx(0, 1), vtx(1, 1)};
            gs.add_triangle(fb_, nullptr, GsBlend::kNormal, c1);
            gs.add_triangle(fb_, nullptr, GsBlend::kNormal, c2);
        }
        if (now.cars_ready >= 0) art_.car_select().loading(art_.kit(), L, now.cars_from, now.cars_ready, fb_, ui, false, true);
    } else {
        GsDraw clear;
        clear.clear = true;
        clear.target = &fb_;
        ui.push_back(clear);
    }
    parking_art_.draw_parking(art_.kit(), L, now, *save_, art_.info().rivals(), fb_, ui);
    for (const GsDraw& d : ui) emit_draw(d, gs);
}

void GarageScene::start_race(int64_t L, int64_t first) {
    const TestRaceRequest r = test_.race();
    const bool cat_vs_rival = !tape_on_ && category_race_ && !category_race_gym_ && (category_race_ev_.kind == 3 || category_race_ev_.kind == 4);
    const int cat_rival_id = cat_vs_rival
        ? (category_race_ev_.rival_offset != 0xFFFF ? 0x1B5 + static_cast<int>(category_race_ev_.rival_offset)
                                                    : 0x1B5 + category_race_index_)
        : -1;
    const bool tape_practice = tape_on_ && tape_.race_type != 2;
    const int active_rival = tape_on_ ? (tape_practice ? -1 : tape_.rival_id)
                           : (dev_battle_id_ >= 0) ? dev_battle_id_ : (parking_battle_ || sponsor_race_ || theater_race_) ? battle_rival_id_ : cat_rival_id;
    const bool solo = tape_on_ ? tape_practice : (practice_race_ || (category_race_ && !cat_vs_rival));
    const bool gym_ta = !tape_on_ && category_race_ && category_race_gym_ && category_race_ev_.kind == 7;
    const bool gym_ca = !tape_on_ && category_race_ && category_race_gym_ && category_race_ev_.kind == 8;
    const bool cat_ca = !tape_on_ && category_race_ && category_race_ev_.kind == 1;
    const bool cat_ta = !tape_on_ && category_race_ && (category_race_ev_.kind == 2 || category_race_ev_.kind == 5);
    const bool cat_tac = !tape_on_ && category_race_ && category_race_ev_.kind == 5;
    const bool is_battle = active_rival >= 0 || solo;
    // Kinds 1 (CA) and 2 (TA): against the clock and a mark. A rival never beaten who failed the level for us asks less (FUN_00327940).
    static constexpr uint32_t kTheaterKind[3] = {0, 3, 4};   // SP, FL, LF
    const bool theater = theater_race_ && !tape_on_;
    const auto battle_params = [&] {
        RivalTable::BattleParams p = art_.info().rivals().battle_params(active_rival);
        if (theater) p.battle_kind = kTheaterKind[info_.rival.type];
        return p;
    };
    const auto params = is_battle && !solo && !tape_on_ ? battle_params() : RivalTable::BattleParams{};
    const uint32_t battle_kind = tape_on_ ? tape_.kind : params.battle_kind;
    const bool sponsor_gym = !tape_on_ && sponsor_race_ && battle_kind == 7;
    const int sponsor_gym_lv = std::clamp(static_cast<int>(params.points[0]) - 1, 0, 9);
    const bool test_tac = !tape_on_ && sponsor_race_ && battle_kind == 5, test_cat = !tape_on_ && sponsor_race_ && battle_kind == 6;   // FUN_002711F0: only kinds 0, 3 and 4 have a rival
    const bool alone = solo || sponsor_gym || test_tac || test_cat || (!cat_vs_rival && (battle_kind == 1 || battle_kind == 2));
    // Table at 0x49CC ends at 0x165: sponsor test rivals (>= 0x165) never set easier.
    const bool easier = is_battle && !theater && !solo && !cat_vs_rival && !tape_on_ && active_rival < 0x165 && save_->usable() &&
                        save_->u32(0x49CC + 6 * static_cast<size_t>(active_rival)) >> 16 == 0 &&
                        (save_->u32(0xCA0 + static_cast<size_t>(active_rival) / 32 * 4) >> (active_rival % 32) & 1u) != 0;
    game::CourseSelect sel;
    if (tape_on_) {
        sel.course = tape_.course;
        sel.dir = tape_.dir;
        sel.weather = tape_.weather;
        sel.night = tape_.night;
        sel.start_entry = tape_.start_entry;
        sel.goal_entry = tape_.goal_entry;
        sel.ca_open = tape_.ca_open;
    } else if (category_race_ && category_race_gym_) {
        const saveio::SaveData& save = art_.kit().save();
        const int go_course = game::course_of_list(category_race_ev_.course);
        sel.course = game::kCourseGymkhana;
        sel.dir = 1;
        sel.start_entry = 0;
        sel.goal_entry = 1;
        sel.weather = save.usable() ? game::course_weather(go_course, save.weather()) : 0;
        sel.night = 0;  // gymkhana is daytime
    } else if (category_race_) {
        const saveio::SaveData& save = art_.kit().save();
        sel.course = game::course_of_list(category_race_ev_.course);
        sel.dir = category_race_ev_.start_pt <= category_race_ev_.goal_pt ? 1 : 0;
        sel.start_entry = category_race_ev_.start_pt;
        sel.goal_entry = category_race_ev_.goal_pt;
        sel.weather = save.usable() ? game::course_weather(sel.course, save.weather()) : 0;
        sel.night = 0;  // category races are daytime
    } else if (record_race_) {   // FUN_002CD0A0: the full course
        sel.course = game::course_of_list(record_request_.course);
        sel.dir = record_request_.dir;
        sel.weather = game::course_weather(sel.course, record_request_.weather);
        sel.night = record_request_.night;
        if (tour_race_) sel.ca_open = tour_run_.mask;   // the CA areas of the stage: loose ground on the road
    } else if (solo) {
        const saveio::SaveData& save = art_.kit().save();
        sel.course = game::course_of_list(practice_.course);
        sel.dir = practice_.start <= practice_.goal ? 1 : 0;
        sel.start_entry = practice_.start;
        sel.goal_entry = practice_.goal;
        sel.weather = save.usable() ? game::course_weather(sel.course, save.weather()) : 0;
        sel.night = save.usable() && save.night() ? 1 : 0;
        if (sel.night) sel.ca_open = save.u32(0xCE4 + 4 * static_cast<size_t>(practice_.course));
    } else if (sponsor_gym) {
        const saveio::SaveData& save = art_.kit().save();
        sel.course = game::kCourseGymkhana;
        sel.dir = 1;
        sel.start_entry = 0;
        sel.goal_entry = 1;
        sel.weather = save.usable() ? game::course_weather(sel.course, save.weather()) : 0;
        sel.night = save.usable() && save.night() ? 1 : 0;
    } else if (theater) {
        const RivalInfo& ri = info_.rival;   // FUN_002D9CC0: the full course
        sel.course = game::course_of_list(params.course);
        sel.dir = ri.dir;
        sel.weather = game::course_weather(sel.course, ri.weather);
        sel.night = ri.night;
    } else if (is_battle) {
        const auto bp = art_.info().rivals().battle_params(active_rival);
        const saveio::SaveData& save = art_.kit().save();
        sel.course = game::course_of_list(bp.course);   // FUN_0022A0C0
        sel.dir = bp.uphill ? 1 : 0;
        sel.start_entry = bp.start_pos[0];
        sel.goal_entry = bp.start_pos[1];
        sel.weather = save.usable() ? game::course_weather(sel.course, save.weather()) : 0;
        sel.night = save.usable() && save.night() ? 1 : 0;
        if (sel.night) sel.ca_open = save.u32(0xCE4 + 4 * static_cast<size_t>(bp.course));
    } else {
        sel.dir = r.dir;
        if (r.tile == kTileGymkhana) {
            sel.course = game::kCourseGymkhana;
            sel.dir = 1;   // FUN_0034D250
            sel.weather = game::gymkhana_weather(r.weather);
        } else {
            if (r.tile != 0) sel.course = game::course_of_list(r.list);
            sel.weather = game::course_weather(sel.course, r.weather);
        }
        sel.night = r.night;
        game::dev_course(sel);
    }
    if (r_ && !course_.loaded()) {
        std::string e;
        const saveio::SaveData& save = art_.kit().save();
        const uint32_t car_id = save.usable() ? static_cast<uint32_t>(static_cast<uint16_t>(save.car_model())) : 247u;
        const uint8_t cam_opt = save.usable() ? save.u8(0x21D69) : 2u;
        race_ready_ = course_.load(*r_, *game_, sel, e, car_id, cam_opt, is_battle && !record_race_);
        if (!race_ready_) log_info("race: course not loaded: %s", e.c_str());
    } else {
        race_ready_ = course_.loaded();
    }
    const int64_t tape_limit_ticks = tape_on_ ? static_cast<int64_t>(std::llround(static_cast<double>(tape_.limit_ms) * 60.0 / 1000.0)) : -1;
    race_hud_state_ = race::HudState{};
    race_hud_state_.time_ms = alone ? 0 : -1;
    race_hud_state_.record = record_race_;
    race_hud_state_.tour = tour_race_;
    race_hud_state_.best_ms = record_race_ ? record_request_.best_ms : -1;
    race_hud_state_.limit_ms = tape_on_ ? (alone && !solo ? tape_.limit_ms : -1)
                             : (cat_ca || gym_ca) ? static_cast<int64_t>(category_race_ev_.ca_limit_frames) * 1000 / 60
                             : (cat_ta || gym_ta) ? static_cast<int64_t>(category_race_ev_.targets[0]) * 1000 / 60
                             : (alone && !solo && !test_cat) ? static_cast<int64_t>(params.limit[easier]) * 1000 / 60 : -1;
    race_hud_state_.target_points = tape_on_ ? tape_.target_points
                                  : (cat_ca || gym_ca) ? static_cast<int>(category_race_ev_.targets[0]) : params.points[easier];
    race_hud_state_.sp = cat_tac || test_tac ? 1.0 : -1.0;
    race_hud_state_.caps = tape_on_ ? (tape_.kind == 1) : category_race_ ? cat_ca : solo ? practice_.kind == 1 : params.battle_kind == 1 || test_cat;
    if (record_race_ && record_request_.kind == 1)
        for (size_t i = 1; i < record_request_.best_parts.size(); ++i) race_hud_state_.best_points += static_cast<int>(record_request_.best_parts[i]);
    race_hud_state_.gym_level = !tape_on_ && category_race_gym_ ? category_race_gym_level_ : sponsor_gym ? sponsor_gym_lv : -1;
    race_hud_state_.gym_ca = gym_ca;
    race_hud_state_.gym_next_gate = 0;
    race_hud_state_.gym_points = 0;
    race_hud_state_.ca.reset();
    battle_hud_state_.points = race_hud_state_.caps ? 0 : -1;
    race_hud_state_.mt = tape_on_ ? !tape_.cars[0].automatic : category_race_ ? category_race_assist_ == 0 : solo ? practice_.assist != 0 : (parking_battle_ || sponsor_race_ || theater_race_) ? !battle_shift_assist_ : !r.shift_assist;
    race_hud_state_.night = sel.night;
    {   // FUN_00313B20(0) + 0x21D44, a 32-bit value: the mirror of the view from the seat
        const saveio::SaveData& save = art_.kit().save();
        course_.set_mirror(!save.usable() || (save.u8(0x21D44) | save.u8(0x21D45) | save.u8(0x21D46) | save.u8(0x21D47)) != 0);
        race_hud_state_.meter = !save.usable() || save.u32(0x21D60) != 0;
        race_hud_state_.caution = !save.usable() || save.u32(0x21D4C) != 0;
        race_hud_state_.corner_arrows = sel.course != game::kCourseGymkhana && (!save.usable() || save.u32(0x21D58) != 0);
        if (save.usable()) {
            drive_setup_.map = keymap::load(save, 0, 0);
            drive_setup_.right_stick = save.u32(0x21DC8) != 0;
            drive_setup_.ramp = save.u32(0x21DC4) != 0;
        } else {
            drive_setup_ = game::DriveSetup{};
            drive_setup_.map = keymap::defaults(0);
            drive_setup_.map.slot[6] = 6;   // TRIANGLE: view change
            drive_setup_.map.slot[7] = 13;  // CIRCLE: side brake
            drive_setup_.map.slot[8] = 11;  // CROSS: shift up
            drive_setup_.map.slot[9] = 10;  // SQUARE: shift down
            drive_setup_.map.slot[10] = 7;  // L1: reverse
            drive_setup_.map.slot[11] = 12; // R1: passing
            drive_setup_.map.slot[12] = 9;  // L2: brake
            drive_setup_.map.slot[13] = 8;  // R2: accel
            drive_setup_.map.slot[14] = 14; // L3: light
            drive_setup_.map.slot[15] = 15; // R3: back view
        }
        driver_view_.reset(save.usable() && save.u8(0x21D68) == 0);
        race_hud_state_.seat = driver_view_.view().seat();
        race_hud_state_.mirror = course_.mirror_on() && driver_view_.view().driver && !driver_view_.view().back;
    }
    // Lamps switched on for the whole race: the headlights at night, the tail and licence-plate lamps also in rain and snow.
    race_weather_ = sel.weather;
    lamps_ = {};
    lamps_.night = sel.night;
    lamps_.head = sel.night ? 1.0f : 0.0f;
    if (const saveio::SaveData& save = art_.kit().save(); save.usable()) lamps_.reach = 0.7f + 0.1f * std::min<int>(save.car_record()[0x3D], 3);
    lamps_.tail = sel.night || sel.weather != 0 ? 1.0f : 0.0f;
    if (g3d_ok_) g3d_.set_night_plate(*r_, toc_, *game_, art_.kit().save(), sel.night);
    rival_lamps_ = {};
    rival_lamps_.night = sel.night;
    rival_lamps_.head = sel.night ? 1.0f : 0.0f;
    rival_lamps_.pool = true;
    rival_lamps_.tail = sel.night || sel.weather != 0 ? 1.0f : 0.0f;
    battle_result_.reset(solo || sponsor_gym, !tape_on_ && category_race_, theater);
    category_result_set_ = false;
    battle_hud_state_ = race::BattleHudState{};
    race_first_ = first;
    race_stepped_ = false;
    phys_go_logged_ = false;
    hist_.clear();
    pause_.reset();
    again_ = false;
    if (!replay_) {
        record_.clear();
        file_ = replayio::Race{};
    }
    lens_.reset(sel.weather);
    wrong_way_.reset();
    has_wrong_way_ = sel.course != 7 && sel.course != 8;
    held_ticks_ = 0;
    retire_at_ = -1;
    shift_up_edge_prev_ = shift_down_edge_prev_ = shift_hold_prev_ = false;
    if (race_ready_) {
        std::string ep;
        const saveio::SaveData& save = art_.kit().save();
        const uint32_t car_id = save.usable() ? static_cast<uint32_t>(static_cast<uint16_t>(save.car_model())) : 247u;
        game::CarTune tune = save.usable()
            ? game::CarTune{save.car_s8(0x58), save.car_s8(0x59), save.car_s8(0x5A), save.car_s8(0x5B), save.car_s8(0x68), save.car_s8(0x69),
                            save.car_s8(0x1B), save.car_record()}
            : game::CarTune{};
        tune.keep_tyres = tour_race_ || (tape_on_ && tape_.tour);
        battle_on_ = false;
        if (is_battle) {
            std::string ec;
            if (!game::load_drive_curves(*game_, ec)) log_info("race: %s", ec.c_str());
            game::CourseInfo ci;
            if (game::load_course_info(*game_, sel, ci, ec)) {
                replay_course_ = ci;
                if (!course_col_.load(*game_, ci.road, sel.ca_open, ec) && log_) log_info("race: course_collision not loaded: %s", ec.c_str());
                if (!arrows_.load(*game_, ci, ec)) log_info("race: %s", ec.c_str());
                const auto& bp = params;
                game::BattleSetup bs;
                bs.rival_id = active_rival;
                bs.player_car_id = car_id;
                bs.player_tune = tune;
                if (category_race_ && !cat_vs_rival) {
                    const race::RaceCamera& sc = course_.start_camera();
                    bs.solo = true;
                    bs.caps = cat_ca;
                    bs.solo_damage = cat_tac;
                    if (category_race_gym_) {
                        bs.gymkhana = true;
                        bs.gymkhana_ca = gym_ca;
                        bs.gymkhana_gates = gymkhana_table_.level(category_race_gym_level_).gates;
                        bs.gymkhana_grid = course_.cones().grid();
                        if (gym_ca) bs.limit_ticks = static_cast<int64_t>(category_race_ev_.ca_limit_frames);
                    } else if (cat_ca) {
                        bs.limit_ticks = static_cast<int64_t>(category_race_ev_.ca_limit_frames);
                    }
                    bs.target_points = -1;  // goal inside limit wins; rank is computed after
                    bs.solo_grid = {sc.slot, sc.slot_ahead, sc.slot_behind, sc.slot_right, sc.slot_left};
                    bs.battle_kind = category_race_ev_.kind;
                } else if (solo) {
                    const race::RaceCamera& sc = course_.start_camera();
                    bs.solo = true;
                    bs.caps = tape_on_ ? (tape_.kind == 1) : practice_.kind == 1;
                    bs.loss_time = record_race_;
                    if (record_race_) bs.best_cap = game::record_best_cap(save);
                    const replayio::Race& ghost_run = record_request_.ghost == 0 ? saved_ghost_ : last_run_;
                    if (record_race_ && !replay_ && record_request_.ghost != 2 && !ghost_run.cars.empty()) {
                        const std::vector<uint8_t>& rec = ghost_run.cars[0].record;
                        bs.ghost_record = rec;
                        bs.ghost_car_id = static_cast<uint32_t>(rec[8] | (rec[9] << 8));
                        bs.ghost_steps = tape_inputs(ghost_run);
                    }
                    bs.solo_grid = {sc.slot, sc.slot_ahead, sc.slot_behind, sc.slot_right, sc.slot_left};
                } else if (sponsor_gym) {
                    const race::RaceCamera& sc = course_.start_camera();
                    bs.solo = true;
                    bs.gymkhana = true;
                    bs.gymkhana_ca = false;
                    bs.gymkhana_gates = gymkhana_table_.level(sponsor_gym_lv).gates;
                    bs.gymkhana_grid = course_.cones().grid();
                    bs.limit_ticks = params.limit[0];
                    bs.target_points = -1;
                    bs.solo_grid = {sc.slot, sc.slot_ahead, sc.slot_behind, sc.slot_right, sc.slot_left};
                    bs.battle_kind = 7;
                } else {
                    bs.solo = alone;
                    bs.caps = battle_kind == 1 || test_cat;
                    bs.solo_damage = test_tac;
                    if (test_cat) bs.cap_marks = game::cap_marks(*game_, bp.limit[0]);
                    if (alone && !test_cat) bs.limit_ticks = tape_on_ ? tape_limit_ticks : bp.limit[easier];
                    if (bs.caps && !test_cat) bs.target_points = tape_on_ ? tape_.target_points : bp.points[easier];
                    bs.easier = easier;
                    bs.ghost = alone && !sponsor_race_ && (!save.usable() || save.u32(0x21D5C) != 0);   // OPTION: GHOST
                    if (const uint8_t* row = art_.info().rivals().raw_row(active_rival)) {
                        bs.rival_car_id = static_cast<uint32_t>(static_cast<int16_t>(row[0x170] | (row[0x171] << 8)));
                    }
                    bs.rival_record = art_.info().rivals().record(active_rival);
                }
                race_hud_state_.next_cap = bs.cap_marks.empty() ? -1 : bs.cap_marks[0];
                bs.battle_kind = tape_on_ ? tape_.kind : cat_vs_rival ? category_race_ev_.kind : bp.battle_kind;
                bs.ability = tape_on_ ? tape_.ability : bp.ability;
                bs.speed_factor = tape_on_ ? tape_.speed_factor : (sel.weather == 0 || sel.weather == 3) ? bp.speed_dry : bp.speed_wet;
                if (easier) bs.speed_factor = (bs.speed_factor == 0.0f ? 1.0f : bs.speed_factor) * 0.8f;
                bs.hard = 0;
                bs.sel = sel;
                battle_on_ = battle_.init(*game_, bs, ci, course_col_.loaded() ? &course_col_ : nullptr, ep);
                phys_ready_ = battle_on_;
                if (battle_on_ && !replay_ && !category_race_) start_file(sel, bs, solo);
                if (battle_on_) {
                    course_.set_hub_drop(battle_.car(0).spec().hub_drop());
                    race_hud_state_.tire_frac = 0.0;
                    race_vibration_.reset();
                    vibration_on_ = !save.usable() || (save.u8(0x21D64) | save.u8(0x21D65) | save.u8(0x21D66) | save.u8(0x21D67)) != 0;
                    race_hud_state_.brake_frac = 0.0;
                    battle_hud_state_.solo = solo || sponsor_gym;
                    battle_hud_state_.gymkhana = !tape_on_ && (category_race_gym_ || sponsor_gym);
                    battle_hud_state_.alone = alone;
                    battle_hud_state_.ghost = battle_.has_ghost();
                    battle_hud_state_.rival_id = active_rival;
                    battle_hud_state_.battle_kind = static_cast<int>(bs.battle_kind);
                    battle_hud_state_.course = sel.course;
                    battle_hud_state_.dir = sel.dir;
                    battle_hud_state_.weather = sel.weather;
                    battle_hud_state_.night = sel.night;
                    battle_hud_state_.race_length = battle_.race_length();
                    const game::AiCarView& pv = battle_.view(0);
                    const game::AiCarView& rv_view = battle_.view(1);
                    battle_hud_state_.dist[0] = pv.dist;
                    battle_hud_state_.dist[1] = rv_view.dist;
                    battle_hud_state_.gap_m = pv.dist - rv_view.dist;
                    for (int i = 0; i < 3; ++i) {
                        battle_hud_state_.player_pos[i] = pv.pos[i];
                        battle_hud_state_.rival_pos[i] = rv_view.pos[i];
                    }
                    for (int i = 0; i < 9; ++i) {
                        battle_hud_state_.player_rot[i] = battle_.car(0).state().rot[i];
                        battle_hud_state_.rival_rot[i] = battle_.car(1).state().rot[i];
                    }
                    // Load rival 3D model from RivalTable::record without mutating the active save.
                    if (r_ && !rival_g3d_ok_ && (!alone || battle_.has_ghost())) {
                        saveio::SaveData rival_sv = bs.ghost_steps.empty() ? save_with_car(kRivalCar + active_rival) : *save_;
                        if (!bs.ghost_steps.empty() && rival_sv.sys.size() >= 0x3880 + bs.ghost_record.size()) {
                            std::copy(bs.ghost_record.begin(), bs.ghost_record.end(), rival_sv.sys.begin() + 0x3880);
                            rival_sv.select_car(-1);
                        }
                        std::string er3;
                        rival_g3d_ok_ = rival_g3d_.load(*r_, *game_, rival_sv, er3);
                        if (!rival_g3d_ok_) log_info("race: rival 3D model not loaded: %s", er3.c_str());
                        else rival_g3d_.set_night_plate(*r_, toc_, *game_, rival_sv, sel.night);
                    }
                    if (r_) {
                        std::string eb;
                        battle_hud_ready_ = battle_hud_.load(*r_, *game_, art_.kit(), sel.course, eb);
                        if (!battle_hud_ready_) log_info("race: battle HUD not loaded: %s", eb.c_str());
                    }
                } else {
                    log_info("race: battle not loaded: %s", ep.c_str());
                }
            } else {
                log_info("race: course info not loaded: %s", ec.c_str());
                phys_ready_ = false;
            }
        } else {
            phys_ready_ = car_phys_.load_spec(*game_, car_id, tune, sel.course, sel.weather, ep);
        }
        audio::RaceSetup rs;
        rs.car.car_id = car_id;
        if (save.usable()) for (int i = 0; i < 3; ++i) rs.car.part_levels[i] = save.car_s8(static_cast<size_t>(0xB + 2 * i));
        smoke_.set_course(sel.course, sel.weather);
        rival_smoke_.set_course(sel.course, sel.weather);
        rs.car.weather = sel.weather;
        rs.car.outside_only = save.usable() && save.u32(0x21D70) != 0;
        rs.course = sel.course;
        rs.night = sel.night;
        if (is_battle && !solo) {
            if (const uint8_t* row = art_.info().rivals().raw_row(active_rival)) rs.mark = row[0x17D];
        }
        rs.pick = static_cast<unsigned>(clock_ % 3);
        audio::sound().race_begin(rs);
        if (phys_ready_ && !battle_on_) {
            std::string ec;
            if (!game::load_drive_curves(*game_, ec)) log_info("race: %s", ec.c_str());
            game::CourseInfo ci;
            if (game::load_course_info(*game_, sel, ci, ec) && course_col_.load(*game_, ci.road, sel.ca_open, ec)) {
                car_phys_.set_collision(&course_col_);
            } else if (log_) {
                log_info("race: course_collision not loaded: %s", ec.c_str());
            }
            if (!arrows_.load(*game_, ci, ec)) log_info("race: %s", ec.c_str());
            const race::RaceCamera& sc = course_.start_camera();
            course_.set_hub_drop(car_phys_.spec().hub_drop());
            car_phys_.reset(sc.slot, sc.slot_ahead, sc.slot_behind, sc.slot_right, sc.slot_left);
            race_hud_state_.tire_frac = 0.0;
            race_vibration_.reset();
            // FUN_00313B20(0) + 0x21D64, a 32-bit value.
            vibration_on_ = !save.usable() || (save.u8(0x21D64) | save.u8(0x21D65) | save.u8(0x21D66) | save.u8(0x21D67)) != 0;
            race_hud_state_.brake_frac = 0.0;
        } else if (!phys_ready_ && !is_battle) {
            log_info("race: car_physics not loaded: %s", ep.c_str());
        }
    }
    race_hud_state_.has_boost = player_car().spec().turbo;
    race_hud_state_.drive_icon = player_car().spec().drive_icon;
    if (r_ && !hud_ready_) {
        std::string eh;
        hud_ready_ = race_hud_.load(*r_, *game_, art_.kit(), player_car().spec().tach_type, player_car().spec().speed_dial, course_.cones().any(), eh,
                                    !tape_on_ && category_race_gym_ ? category_race_gym_level_ : sponsor_gym ? sponsor_gym_lv : -1);
        if (!hud_ready_) log_info("race: HUD not loaded: %s", eh.c_str());
    }
    if (log_) log_info("test_run: race start requested (label %lld): course=%d direction=%d weather=%d night=%d shift_assist=%d",
                       static_cast<long long>(L), sel.course, sel.dir, sel.weather, sel.night, r.shift_assist ? 1 : 0);
}

double GarageScene::turntable_yaw(int64_t L) const {
    if (pin_.on) return modelxf::turntable_yaw_deg(pin_.turntable_n);
    return modelxf::turntable_yaw_deg(static_cast<int>(L - turntable_start()));
}

void GarageScene::draw_gs(GsBatch& gs, uint64_t frame) {
    const int64_t shown_label = static_cast<int64_t>(frame) - modesel::kDisplayLag + modesel::kLabelOfTick;
    if (tape_left_ || film_.active() || film_home_at_ >= 0 || shown_label < film_black_to_) {
        gs.clear_target(fb_);
        const float W = static_cast<float>(Renderer::kTargetW), H = static_cast<float>(Renderer::kTargetH);
        const GsVertex t1[3] = {{0, 0, 0, 0, 128, 128, 128, 128, 32}, {W, 0, 1, 0, 128, 128, 128, 128, 32},
                                {0, H, 0, 1, 128, 128, 128, 128, 32}};
        const GsVertex t2[3] = {{W, 0, 1, 0, 128, 128, 128, 128, 32}, {0, H, 0, 1, 128, 128, 128, 128, 32},
                                {W, H, 1, 1, 128, 128, 128, 128, 32}};
        gs.add_triangle(out_, &fb_, GsBlend::kNormal, t1);
        gs.add_triangle(out_, &fb_, GsBlend::kNormal, t2);
        return;
    }
    bool race_shown = false;
    if (started_ && race_ready_) {
        const int64_t Lr = static_cast<int64_t>(frame) - modesel::kDisplayLag + modesel::kLabelOfTick;
        if (replay_save_.on()) {
            race_shown = true;
            std::vector<GsDraw> page;
            GsDraw clear;
            clear.clear = true;
            clear.target = &fb_;
            page.push_back(clear);
            battle_hud_.draw_replay_save(art_.kit(), static_cast<int64_t>(clock_) - 1 + modesel::kLabelOfTick, replay_save_, fb_, page, record_race_ ? &battle_result_ : nullptr);
            for (const GsDraw& d : page) emit_draw(d, gs);
        } else if (Lr >= race_first_) {
            // The course (sky, 41 sections, hills) from the start camera, composited like the GARAGE 3D layer, then the black fade-in.
            race_shown = true;
            if (g3d_ok_) {
                course_.attach_car(*r_, g3d_, gs);
                if (phys_ready_) {
                    const RaceSnap* sn = snap_at(static_cast<int64_t>(frame) - modesel::kDisplayLag);
                    const game::CarPhysicsState& st = sn ? sn->st : player_car().state();
                    // The drawn car and camera use the body origin; st.pos is the centre of mass (FUN_0016DF60).
                    const std::array<double, 3> body_pos = player_car().spec().body_position(st.pos, st.rot);
                    const int64_t display_tick = sn ? sn->n + race_first_ - modesel::kLabelOfTick : static_cast<int64_t>(clock_);
                    if (battle_on_ && rival_g3d_ok_ && (!battle_.solo() || battle_.has_ghost())) {
                        const game::CarPhysicsState& rst = sn ? sn->rival_st : battle_.car(1).state();
                        const std::array<double, 3> rbody_pos = battle_.car(1).spec().body_position(rst.pos, rst.rot);
                        course_.set_other_car(rbody_pos.data(), rst.rot, (sn ? sn->rival_lamps : rival_lamps_).head);
                    } else {
                        const double none[3] = {};
                        course_.set_other_car(none, st.rot, 0.0f);
                    }
                    course_.set_spectators(!replay_);
                    course_.set_shot(sn && sn->shot.on ? &sn->shot : nullptr);
                    course_.update_car_pose(g3d_, body_pos.data(), st.rot, st.cam_q, st.wheel_spin, sn ? sn->lamps : lamps_,
                                            &st.ground_point[0][0], st.ground_shade, sn ? &sn->smoke : &smoke_.particles(),
                                            st.steer_vis, st.susp_z, &skids_, display_tick, st.wheel_omega,
                                            sn ? &sn->flame : &flame_.particles(), sn ? sn->view : driver_view_.view());
                    if (battle_on_ && rival_g3d_ok_ && (!battle_.solo() || battle_.has_ghost())) {
                        const game::CarPhysicsState& rst = sn ? sn->rival_st : battle_.car(1).state();
                        const std::array<double, 3> rbody_pos = battle_.car(1).spec().body_position(rst.pos, rst.rot);
                        const auto& rsp = battle_.car(1).spec();
                        const float rbox[6] = {rsp.box_min[0], rsp.box_min[1], rsp.box_min[2], rsp.box_max[0], rsp.box_max[1], rsp.box_max[2]};
                        course_.append_rival_car(rival_g3d_, rbody_pos.data(), rst.rot, rst.wheel_spin,
                                                 sn ? sn->rival_lamps : rival_lamps_, &rst.ground_point[0][0], rst.ground_shade,
                                                 rst.steer_vis, rst.susp_z, rst.wheel_omega, battle_.has_ghost() ? rbox : nullptr);
                    }
                }
            }
            course_.emit(gs);
            if (const RaceSnap* sl = phys_ready_ ? snap_at(static_cast<int64_t>(frame) - modesel::kDisplayLag) : nullptr; sl && sl->view.seat())
                course_.emit_lens(gs, sl->lens);
            race::composite_course(gs, course_.target(), fb_, field_phase_odd());
            course_.emit_mirror(gs, fb_);
            course_.emit_flares(gs, fb_);
            const bool show_hud = !battle_on_ || !battle_result_.result_active();
            if (hud_ready_ && show_hud && !replay_) {
                std::vector<GsDraw> hud_draws;
                // Needles, 3D car, speed digits and gear all show the same tick (F - 6), as PCSX2 does. The oracle shows the
                // digits and the gear one tick earlier (F - 5); do not copy that.
                constexpr int hud_lag = modesel::kDisplayLag;
                race::HudState hs = race_hud_state_;
                if (phys_ready_) {
                    const RaceSnap* sh = snap_at(static_cast<int64_t>(frame) - hud_lag);
                    if (sh) hs = sh->hud;
                }
                race_hud_.draw(art_.kit(), hs, fb_, hud_draws, battle_on_ && (!practice_race_ || category_race_));
                for (const GsDraw& d : hud_draws) emit_draw(d, gs);
            }
            if (hud_ready_ && replay_) {
                const RaceSnap* sh = phys_ready_ ? snap_at(static_cast<int64_t>(frame) - modesel::kDisplayLag) : nullptr;
                std::vector<GsDraw> frame_draws;
                if (sh && sh->hud.mirror && !sh->shot.on) race_hud_.draw_mirror_frame(art_.kit(), fb_, frame_draws);
                for (const GsDraw& d : frame_draws) emit_draw(d, gs);
            }
            if (battle_on_ && battle_hud_ready_) {
                const RaceSnap* sh = phys_ready_ ? snap_at(static_cast<int64_t>(frame) - modesel::kDisplayLag) : nullptr;
                const race::BattleHudState& bhs = sh ? sh->bhud : battle_hud_state_;
                if (show_hud && !replay_) {
                    std::vector<GsDraw> bh_draws;
                    battle_hud_.draw(art_.kit(), bhs, fb_, bh_draws);
                    for (const GsDraw& d : bh_draws) emit_draw(d, gs);
                }
            }
            const RaceSnap* sc = phys_ready_ ? snap_at(static_cast<int64_t>(frame) - modesel::kDisplayLag) : nullptr;
            const int64_t n = sc ? sc->n : Lr - race_first_;
            if (hud_ready_ && show_hud) {
                std::vector<GsDraw> cd_draws;
                using Words = race::RaceHud::Words;
                const Words words = tape_on_ ? (tape_.tour ? Words::kTour : tape_.race_type == 0 ? Words::kAttack : tape_.race_type != 2 ? Words::kPractice : Words::kBattle)
                                  : category_race_ && category_race_ev_.kind != 5 ? Words::kCategory
                                  : tour_race_ ? Words::kTour
                                  : record_race_ ? Words::kAttack
                                  : practice_race_ ? Words::kPractice
                                  : sponsor_race_ ? Words::kSponsor
                                  : battle_on_ ? Words::kBattle
                                  : Words::kTestRun;
                race_hud_.draw_countdown(art_.kit(), n, words, fb_, cd_draws, race_hud_state_.caps);
                if (sc) race_hud_.draw_pause(art_.kit(), sc->pause, fb_, cd_draws);
                for (const GsDraw& d : cd_draws) emit_draw(d, gs);
            }
            if (battle_on_ && battle_hud_ready_) {
                const race::BattleHudState& bhs = sc ? sc->bhud : battle_hud_state_;
                std::vector<GsDraw> ov_draws;
                battle_hud_.draw_overlay(art_.kit(), bhs, battle_result_, fb_, ov_draws);
                for (const GsDraw& d : ov_draws) emit_draw(d, gs);
            }
            if (retire_at_ >= 0 && (category_race_ || parking_battle_ || sponsor_race_ || theater_race_ || practice_race_) && !replay_ && Lr >= retire_at_) {
                std::vector<GsDraw> word;
                battle_hud_.draw_banner(art_.kit(), Lr - retire_at_, race::BattleHud::Banner::kRetire, fb_, word);
                for (const GsDraw& d : word) emit_draw(d, gs);
            }
            const int64_t c = n;   // label since the fade start
            int a128 = c < 0 ? 128 : (c >= kRaceFadeLen ? 0 : static_cast<int>(128 * (kRaceFadeLen - c) / kRaceFadeLen));
            if (retire_at_ >= 0) a128 = std::max(a128, static_cast<int>(128 * std::clamp<int64_t>(Lr - retire_at_ - retire_hold(), 0, kRetireFade) / kRetireFade));
            if (a128 > 0) {
                std::vector<GsDraw> ov;
                art_.black_overlay(a128, fb_, ov);
                for (const GsDraw& d : ov) emit_draw(d, gs);
            }
        }
    }
    if (race_shown) {
        if (r_) preview_.close(*r_);
    } else if (started_) {
        // Frame F shows the reference label F - kDisplayLag + kLabelOfTick (progressive, one state per frame).
        const int64_t L = pin_.on ? enter_ + pin_.label_after_enter
                                  : static_cast<int64_t>(frame) - modesel::kDisplayLag + modesel::kLabelOfTick;
        update_car(L);
        const bool demo_page = demo_host_ != DealerPagesHost::kNone && test_.view(L).mode != TestMode::kTune;
        if (info_.active() && L >= info_.first && (info_.end() < 0 || L < info_.end())) {
            std::vector<GsDraw> ui;
            GsDraw film;
            bool has_film = false;
            if (r_ && info_.item == kCourseInfoItem) {
                const CourseInfo& ci = info_.course_at(L);
                TestRunView fv;
                fv.mode = ci.film(L) ? TestMode::kTest : TestMode::kTune;
                fv.screen = kScreenList;
                fv.list = ci.course;
                fv.list_first = ci.film_from();
                preview_.update(*r_, *game_, fv, L);
                has_film = preview_.picture(fb_, film);
            }
            const size_t under = art_.info().draw(art_.kit(), L, info_, fb_, ui, has_film ? &film : nullptr);
            for (size_t i = 0; i < under; ++i) emit_draw(ui[i], gs);
            if (under > 0 && info_.item == kCourseInfoItem) draw_course(L, gs);
            else if (under > 0 && info_.item == kRivalInfoItem) draw_rival(L, gs, ui, under);
            else if (under > 0) draw_prize(L, gs);
            for (size_t i = under; i < ui.size(); ++i) emit_draw(ui[i], gs);
        } else if (pages_.now.active(L)) {
            std::vector<GsDraw> ui;
            art_.car_pages().draw(art_.kit(), L, pages_.at(L), fb_, ui);
            for (const GsDraw& d : ui) emit_draw(d, gs);
        } else if (setting_on_ && L >= setting_.first && (setting_.leave < 0 || L < setting_.leave + setting::kFadeOut)) {
            std::vector<GsDraw> ui;
            GsDraw clear;
            clear.clear = true;
            clear.target = &fb_;
            ui.push_back(clear);
            setting::SettingArt::draw(art_.kit(), L, setting_log_.at(L), fb_, ui);
            for (const GsDraw& d : ui) emit_draw(d, gs);
        } else if (setting_on_ && ((L >= setting_fade_ + setting::kFadeOut && L < setting_.first) ||
                                   (setting_.leave >= 0 && L >= setting_.leave + setting::kFadeOut && L < tune_build_))) {
            gs.clear_target(fb_);
        } else if (rom_on_ && L >= rom_.first && (rom_.leave < 0 || L < rom_.leave + romset::kFadeOut)) {
            std::vector<GsDraw> ui;
            GsDraw clear;
            clear.clear = true;
            clear.target = &fb_;
            ui.push_back(clear);
            romset::RomArt::draw(art_.kit(), L, rom_log_.at(L), rom_data_, fb_, ui);
            for (const GsDraw& d : ui) emit_draw(d, gs);
        } else if (rom_on_ && ((L >= rom_fade_ + romset::kFadeOut && L < rom_.first) ||
                               (rom_.leave >= 0 && L >= rom_.leave + romset::kFadeOut && L < tune_build_))) {
            gs.clear_target(fb_);
        } else if (plate_on_ && L >= plate_.first && (plate_.leave < 0 || L < plate_.leave + plateedit::kFadeOut)) {
            std::vector<GsDraw> ui;
            GsDraw clear;
            clear.clear = true;
            clear.target = &fb_;
            ui.push_back(clear);
            plateedit::PlateArt::draw(art_.kit(), L, plate_log_.at(L), plate_lens_, fb_, ui);
            for (const GsDraw& d : ui) emit_draw(d, gs);
        } else if (plate_on_ && ((L >= plate_fade_ + plateedit::kFadeOut && L < plate_.first) ||
                                 (!plate_.from_dealer && plate_.leave >= 0 && L >= plate_.leave + plateedit::kFadeOut && L < tune_build_))) {
            gs.clear_target(fb_);
        } else if (plate_on_ && plate_.from_dealer && L < plate_fade_ + plateedit::kFadeOut) {
            if (plate_from_used_) draw_used_dealer(L, gs);
            else if (plate_from_tuning_) draw_tuning_dealer(L, gs);
            else draw_day_shop(L, gs);
        } else if (used_dealer_on_ && !demo_page) {
            draw_used_dealer(L, gs);
        } else if (tuning_dealer_on_ && !demo_page) {
            draw_tuning_dealer(L, gs);
        } else if (parts_shop_on_) {
            draw_parts_shop(L, gs);
        } else if (body_color_on_) {
            draw_body_color(L, gs);
        } else if (sticker_tune_on_) {
            draw_sticker_tune(L, gs);
        } else if (dress_up_on_) {
            draw_dress_up(L, gs);
        } else if (tour_on_ || L < tour_end_) {
            draw_tour(L, gs);
        } else if (day_shop_on_ || L < record_cars_end_) {
            draw_day_shop(L, gs);
        } else if (practice_race_ && !practice_on_ && practice_load_at_ >= 0) {
            gs.clear_target(fb_);   // RETRY: black until the race is there again
        } else if (go_pass_on_) {
            draw_go_pass(L, gs);
        } else if (notice_on_ || (category_on_ && notice_.last_shown(L))) {   // the end of the fade is drawn after the page has gone
            draw_notice(L, gs);
        } else if (parking_on_) {
            draw_parking(L, gs);
        } else if (practice_on_) {
            draw_practice(L, gs);
        } else if (category_on_) {
            draw_category_page(L, gs);
        } else if (parts_on_ && L >= parts_.first && (parts_.leave < 0 || L < parts_.leave + partslib::kFadeOut)) {
            const partslib::Parts& pv = parts_log_.at(L);
            const auto kind = partslib::PartsPreview::kind_of(pv);
            if (g3d_ok_ && r_) {
                if (kind != partslib::PartsPreview::Kind::kNone) {
                    parts_preview_.sync(*r_, g3d_, toc_, *game_, *save_, pv, parts_data_);
                }
                parts_preview_.step(L, pv, g3d_, parts_data_);
            }
            std::vector<GsDraw> ui;
            const size_t under = partslib::PartsArt::draw(art_.kit(), L, pv, parts_data_, fb_, ui);
            if (g3d_ok_ && r_ && kind != partslib::PartsPreview::Kind::kNone && parts_preview_.ready()) {
                auto backdrop = [&]() {
                    for (size_t i = 0; i < under; ++i) {
                        GsDraw d = ui[i];
                        d.target = &g3d_.target();
                        emit_draw(d, gs);
                    }
                };
                if (kind == partslib::PartsPreview::Kind::kMuffler) {
                    g3d_.emit_muffler(gs, parts_preview_.view(), parts_preview_.muffler_class(),
                                      parts_preview_.muffler_mesh(), backdrop);
                } else {
                    const garage::Garage3D::View v = parts_preview_.view();
                    reflect_room(false);
                    g3d_.emit(gs, parts_preview_.yaw_deg(), kStageAll, backdrop, true, &v);
                }
                composite_3d(gs);
                for (size_t i = under; i < ui.size(); ++i) emit_draw(ui[i], gs);
            } else {
                gs.clear_target(fb_);
                for (const GsDraw& d : ui) emit_draw(d, gs);
            }
        } else if (parts_on_ && ((L >= parts_fade_ + partslib::kFadeOut && L < parts_.first) ||
                                 (parts_.leave >= 0 && L >= parts_.leave + partslib::kFadeOut && L < tune_build_))) {
            gs.clear_target(fb_);
        } else if (L >= enter_) {
            std::vector<GsDraw> ui;
            TestRunView tv;
            if (test_on_) tv = test_.view(L);
            tv.demo = demo_host_ != DealerPagesHost::kNone;
            if (r_) preview_.update(*r_, *game_, tv, L);
            const bool tdraw = test_on_ && tv.mode != TestMode::kTune;  // TEST RUN screen or black
            const bool tblack = tdraw && tv.mode == TestMode::kBlack;
            const bool draw3d = g3d_ok_ && !tblack && !tdraw && (pin_.on || L >= entry_3d() + kFirst3dAfterEnter) &&
                                car_ok_ && !(swap_from_ >= 0 && L >= swap_from_ && (swap_ready_ < 0 || L < swap_ready_));  // no car: only the backdrop (TEST RUN, car change)
            if (draw3d) {
                // 3D target T3: clear, backdrop, environment maps, mirrored car, floor, shadow, car (garage_render.md 8),
                // then the composite of T3 into the frame target (the 2-tap of the oracle's field copy).
                const unsigned stages = pin_.on ? pin_.stages : kStageAll;
                reflect_room(false);
                g3d_.emit(gs, turntable_yaw(L), stages, [&]() {
                    std::vector<GsDraw> bd;
                    if (tdraw) {
                        art_.test_backdrop(L, tv, g3d_.target(), bd);
                    } else {
                        art_.backdrop(L, g3d_.target(), bd);
                    }
                    for (const GsDraw& d : bd) emit_draw(d, gs);
                });
                composite_3d(gs);
            } else {
                GsDraw clear;
                clear.clear = true;
                clear.target = &fb_;
                ui.push_back(clear);
                if (tdraw) {
                    GsDraw film;
                    const bool has_film = !tblack && preview_.picture(fb_, film);
                    if (!tblack) art_.test_backdrop(L, tv, fb_, ui, has_film ? &film : nullptr);
                } else {
                    art_.backdrop(L, fb_, ui);
                }
            }
            // Veil (garage_render 11.2): a copy of the backdrop over the composite, weight w = 1 - smoothstep(u),
            // u = (L - start) / 20, vertex alpha floor(a w + 0.5); w = 1 until the start, gone after 20 vsyncs.
            // TODO(garage_render 11): the bars + logo of the veil (separate 10-vsync dip) are the UI intro items.
            if (!pin_.on && turntable_from_ < 0) {
                const double u = static_cast<double>(L - entry_3d() - kVeilStartAfterEnter) / kVeilLen;
                if (u < 1.0) {
                    const double uc = u < 0.0 ? 0.0 : u;
                    const double w = 1.0 - uc * uc * (3.0 - 2.0 * uc);
                    std::vector<GsDraw> veil;
                    art_.backdrop(L, fb_, veil);
                    for (GsDraw& d : veil) {
                        if (d.clear) continue;
                        for (GsVtx& v : d.verts) v.a = static_cast<int32_t>(std::floor(v.a * w + 0.5));
                        ui.push_back(std::move(d));
                    }
                }
            }
            if (!tdraw && swap_from_ >= 0) {
                const bool old = L < swap_from_;
                if (!old || old_from_ >= 0) art_.car_select().loading(art_.kit(), L, old ? old_from_ : swap_from_, old ? old_ready_ : swap_ready_, fb_, ui);
            }
            // TUNE UP replaces the GARAGE 2D UI from its build label on; the backdrop and 3D layer are the same.
            if (tdraw) {
                art_.test_ui(L, tv, fb_, ui);
            } else if (tune_on_ && L >= tune_build_) {
                TuneUpState ts = tune_.state(L);
                if (tv.pressed || (setting_on_ && setting_.leave < 0) || (rom_on_ && rom_.leave < 0) || (parts_on_ && parts_.leave < 0) || (plate_on_ && plate_.leave < 0)) ts.hl_off = true;  // OK on TEST RUN / SETTING / ROM / PARTS / PLATE: highlight gone during fade-out
                art_.tune_ui(L, tune_build_, ts, fb_, ui);
                if (test_on_ && tv.a128 > 0) art_.black_overlay(tv.a128, fb_, ui);  // TUNE UP fading to / from TEST RUN
                if (setting_on_ || rom_on_ || parts_on_ || plate_on_) {
                    const int64_t leave_at = parts_on_ ? parts_.leave : plate_on_ ? plate_.leave : rom_on_ ? rom_.leave : setting_.leave;
                    const int64_t fade_at = parts_on_ ? parts_fade_ : plate_on_ ? plate_fade_ : rom_on_ ? rom_fade_ : setting_fade_;
                    int a128 = 0;
                    if (leave_at < 0) {
                        const int64_t k = L - fade_at;
                        if (k > 0) a128 = static_cast<int>(128 * std::min<int64_t>(k, setting::kFadeOut) / setting::kFadeOut);
                    } else {
                        const int64_t c = L - tune_build_ + 1;
                        if (c >= 1 && c < kTestFadeInLen - 1) a128 = static_cast<int>(128 * (kTestFadeInLen - c) / kTestFadeInLen);
                    }
                    if (a128 > 0) art_.black_overlay(a128, fb_, ui);
                }
            } else if (!pin_.on || pin_.ui) {
                if (doll_on_ && L >= doll_.first && (doll_.leave_at < 0 || L < doll_.exit_end(doll_lens_))) {
                    doll::DollArt::draw(art_.kit(), L, doll_log_.at(L), doll_lens_, fb_, ui);
                } else if (cars_build_ >= 0 && L >= cars_build_ && (cars_.end() < 0 || L < cars_.end())) {
                    art_.car_select().ui(art_.kit(), L, cars_.view(L), fb_, ui);
                } else {
                    art_.ui(L, tl_.enter(), fade_in_, stats_, tl_.state(L), fb_, ui);
                }
            }
            for (const GsDraw& d : ui) emit_draw(d, gs);
        } else {
            gs.clear_target(fb_);
        }
    } else {
        gs.clear_target(fb_);
    }

    // present: fb_ (640x448) -> output, opaque copy of the texel (shader flag 32), as the HOME screen
    const float W = static_cast<float>(Renderer::kTargetW), H = static_cast<float>(Renderer::kTargetH);
    const GsVertex t1[3] = {{0, 0, 0, 0, 128, 128, 128, 128, 32}, {W, 0, 1, 0, 128, 128, 128, 128, 32},
                            {0, H, 0, 1, 128, 128, 128, 128, 32}};
    const GsVertex t2[3] = {{W, 0, 1, 0, 128, 128, 128, 128, 32}, {0, H, 0, 1, 128, 128, 128, 128, 32},
                            {W, H, 1, 1, 128, 128, 128, 128, 32}};
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t1);
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t2);
}

}  // namespace garage
