// RECORD TOUR, the part of GarageScene: groups, cars and the menu of a stage (native/docs/scenes/record_tour.md).
#include <cstring>
#include <random>

#include "audio/sound_system.h"
#include "formats/car_db.h"
#include "game/record_tour.h"
#include "platform/log.h"
#include "scenes/garage_scene.h"
#include "render/model_xform.h"
#include "scenes/day_shop_art.h"
#include "scenes/setting_art.h"
#include "scenes/tour_art.h"
#include "ui/gs_draw.h"

namespace garage {

void GarageScene::start_tour(int64_t first_label, bool resume, int item) {
    start_day_shop(first_label);   // the car on show and its ring are those of the dealers
    day_shop_on_ = false;
    dealer_silent_load_ = {};
    dealer_ring_from_ = -1;
    tour_on_ = true;
    if (tour_data_.team_weights[0] == 0) {
        std::string err;
        if (!tour_data_.load(*game_, err)) log_info("tour: %s", err.c_str());
        tour_rng_.seed(std::random_device{}());
    }
    tour_ = {};
    const std::vector<uint8_t>& db = dealer_data_.car_db;
    for (size_t car = 0, at = 0; at + cardb::kCarDbRecBytes <= db.size(); ++car, at += cardb::kCarDbRecBytes) {
        if (car <= 0x107 && db[at + 0x2F7] < tour::Tour::kGroups) tour_.cars_of[db[at + 0x2F7]].push_back(static_cast<int>(car));
        tour_.colours_of.push_back(static_cast<int>(db[at + 0x1BC4]));
    }
    tour_.assist = save_ && save_->usable() && save_->u8(0x21D40) != 0;
    tour_ending_on_ = false;
    if (resume && save_) {
        game::get_tour_car(*save_, tour_car_.data());
        tour_.group = game::tour_group(*save_);
        tour_.cars = {tour_car_[8] | tour_car_[9] << 8};
        tour_.colour = tour_car_[0] | tour_car_[1] << 8;
        tour_.open_menu(first_label, item, game::tour_stage(*save_));
        show_tour_car(first_label, 0);
    } else {
        tour_.open_groups(first_label);
    }
    tour_log_ = {};
    tour_log_.keep(first_label - 1, tour_);
}

// All stages are run: their results roll by (tour_end.h).
void GarageScene::open_tour_ending(int64_t first) {
    tour_ending_on_ = true;
    tour_ending_ = {};
    tour::Ending& v = tour_ending_;
    v.open(first);
    v.group = tour_.group;
    v.model = static_cast<uint32_t>(tour_.car());
    v.maker = static_cast<uint32_t>(dayshop::DayShopArt::catalogue_stats(art_.kit(), tour_.car(), dealer_data_).maker_msg);
    int64_t time = 0;
    int points = 0;
    for (int s = 0; s < game::kTourStages; ++s) {
        const game::TourStage st = game::read_tour_stage(*save_, s);
        tour::Ending::Row& r = v.rows[static_cast<size_t>(s)];
        r.kind = tour_weather(s);
        r.place = st.place;
        r.retired = st.retired;
        r.points = game::tour_points(st.place);
        r.ms = game::tour_time(st, true);
        r.total_ms = time += r.ms;
        r.total = points += r.points;
    }
    const std::vector<game::TourTotal> totals = game::tour_totals(*save_, game::kTourStages, nullptr);
    while (v.place + 1 < static_cast<int>(totals.size()) && totals[static_cast<size_t>(v.place)].id != game::kTourPlayer) ++v.place;
    if (log_) log_info("tour: over, place %d, %d points (label %lld)", v.place + 1, points, static_cast<long long>(first));
}

void GarageScene::leave_tour(int64_t L) {
    if (tour_ending_on_ && save_) game::clear_tour(*save_);   // nothing to continue
    restore_dealer_special();
    tour_on_ = false;
    tour_end_ = L;
    update_car(L, true);   // our own car again
}

// The car of the cursor with the parts of its group.
void GarageScene::make_tour_car() {
    tour_car_ = game::new_car_record(tour_.car(), tour_.colour, dealer_data_.car_db);
    game::fit_tour_car(dealer_data_.parts, tour_car_.data(), tour_.group, dealer_data_.car_db);
}

void GarageScene::show_tour_car(int64_t L, int64_t wait) {
    load_used_car(L, false, 0, &tour_car_, wait, false);
    dealer_ring_first_ = L <= tour_.first;
    tour_.car_ready = false;
}

int GarageScene::tour_weather(int stage) const {
    if (!save_ || stage < 0 || stage >= game::kTourStages) return 0;
    return game::tour_kind(game::tour_course(stage), game::read_tour_stage(*save_, stage).weather);
}

// The menu of the stage after another screen. The original reads the car again.
void GarageScene::back_to_tour(int64_t first) {
    if (save_) game::get_tour_car(*save_, tour_car_.data());
    tour_.open_menu(first, tour_.item, tour_.stage);
    show_tour_car(first, load_waits::frames(34));
    tour_log_.keep(first - 1, tour_);
}

void GarageScene::open_tour_course(int64_t L) {
    tour_course_on_ = true;
    info_ = {};
    info_.item = kCourseInfoItem;
    info_.first = L + kCancelFade + load_waits::frames(34, 1);
    info_.course.open_battle(info_.first, tour_.stage, 9, 0, false);   // always the whole course downhill
    info_.keep(L);
    info_pad_.reset();
}

// SETTING works on the car of the save: the car of the tour takes its place for the time of the page.
void GarageScene::open_tour_setting(int64_t L) {
    if (!save_ || save_->sys.size() < 0x3880 + game::kCarRecSize) return;
    tour_setting_on_ = true;
    std::copy_n(save_->sys.begin() + 0x387C, 4, tape_saved_index_.begin());
    std::copy_n(save_->sys.begin() + 0x3880, game::kCarRecSize, tape_saved_car_.begin());
    std::copy(tour_car_.begin(), tour_car_.end(), save_->sys.begin() + 0x3880);
    save_->select_car(-1);
    setting::CarData cd;
    std::string err;
    if (!setting::read_car(*game_, *save_, cd, err)) log_info("setting: %s", err.c_str());
    setting_.open(L + setting::kFadeOut + load_waits::frames(32, 1), save_.get(), cd);
    setting_log_ = {};
    setting_log_.keep(L - 1, setting_);
    setting_log_.keep(L, setting_);
    setting_pad_.reset();
}

void GarageScene::tick_tour_setting(int64_t L, const PadFrame& in) {
    using Event = setting::Setting::Event;
    if (setting_.leave >= 0) {
        setting_log_.keep(L, setting_);
        const int64_t back = setting_.leave + setting::kFadeOut + load_waits::frames(22, 1);
        if (L + 1 < back) return;
        std::copy_n(save_->sys.begin() + 0x3880, game::kCarRecSize, tour_car_.begin());
        std::copy(tape_saved_index_.begin(), tape_saved_index_.end(), save_->sys.begin() + 0x387C);
        std::copy(tape_saved_car_.begin(), tape_saved_car_.end(), save_->sys.begin() + 0x3880);
        game::set_tour_car(*save_, tour_car_.data());
        tour_setting_on_ = false;
        back_to_tour(back);
        return;
    }
    setting_.update(L, save_.get());
    const Event e = setting_.tick(L, setting_pad_.edges(in), save_.get());
    setting_log_.keep(L, setting_);
    if (e != Event::kNone)
        audio::sound().cue(e == Event::kMove ? audio::kCueMove : e == Event::kBlocked ? audio::kCueBlocked : e == Event::kOk ? audio::kCueOk : audio::kCueCancel);
}

// GO RACE: the rivals run first (their times are made now), then the player.
void GarageScene::start_tour_race(int64_t L) {
    const int stage = tour_.stage, course = game::tour_course(stage);
    tour_run_ = game::read_tour_stage(*save_, stage);
    game::generate_rivals(tour_run_, tour_data_, stage, tour_.group, tour_rng_);
    game::fit_tour_tyres(dealer_data_.parts, tour_car_.data(), course, tour_weather(stage));
    restore_dealer_special();
    tour_on_ = false;
    tour_end_ = -1;

    tape_left_ = false;
    enter_ = L;
    dev_battle_id_ = -1;
    parking_battle_ = sponsor_race_ = false;
    practice_race_ = record_race_ = tour_race_ = true;
    record_race_exit_ = -1;
    RecordRace race;
    race.course = stage;   // the stages are in the order of the course lists
    race.weather = tour_run_.weather;
    race.category = 1;
    race.car.model = tour_.car();
    race.car.assist = tour_.assist;
    record_request_ = race;
    practice_.course = race.course;
    practice_.kind = 2;
    practice_.assist = tour_.assist ? 0 : 1;
    borrow_car(tour_car_.data(), false);
    start_race(L, L);
    if (log_) log_info("tour: race of stage %d, group %d, car %d, weather %d (label %lld)", stage + 1, tour_.group, tour_.car(), tour_run_.weather, static_cast<long long>(L));
}

void GarageScene::set_tour_result() {
    const game::BattleSpState& sp = battle_.sp();
    const int stage = tour_.stage;
    game::finish_stage(tour_run_, tour_data_, stage, sp.ended, sp.sections, sp.loss_ms, sp.hits);
    race::BattleResult::TourInfo v;
    v.group = tour_.group;
    v.stage = stage;
    v.place = tour_run_.place;
    v.points = game::tour_points(tour_run_.place);
    v.model = static_cast<uint32_t>(tour_.car());
    v.maker = static_cast<uint32_t>(dayshop::DayShopArt::catalogue_stats(art_.kit(), tour_.car(), dealer_data_).maker_msg);
    v.sections = tour_run_.sections;
    v.reference.assign(tour_run_.reference.begin(), tour_run_.reference.begin() + tour_run_.reference_count);
    v.loss_ms = tour_run_.loss_ms;
    v.hits = tour_run_.hits;
    v.retired = tour_run_.retired;
    v.order = tour_run_.order;
    v.totals = game::tour_totals(*save_, stage, &tour_run_);
    battle_result_.set_tour(v);
    if (log_) log_info("tour: tick %lld, stage %d place %d, %d points, retired %d", static_cast<long long>(clock_), stage + 1, v.place + 1, v.points, v.retired ? 1 : 0);
}

// The run goes into the block of the save (in memory) and the menu of the next stage opens.
void GarageScene::leave_tour_race(int64_t L) {
    tour_race_ = false;
    game::commit_stage(*save_, tour_data_, tour_run_, tour_rng_);
    const int64_t first = L + load_waits::frames(60, 4);
    tour_on_ = true;
    if (game::tour_stage(*save_) >= game::kTourStages) {
        open_tour_ending(L + load_waits::frames(94, 4));
        return;
    }
    tour_.stage = std::min(game::tour_stage(*save_), game::kTourStages - 1);
    tour_.item = tour::Tour::kSetting;
    tour_log_ = {};
    back_to_tour(first);
    audio::sound().music(audio::kSongTitle, 0, 16);
}

void GarageScene::tick_tour(int64_t L, const PadFrame& in) {
    using Event = tour::Tour::Event;
    using Page = tour::Tour::Page;
    if (tour_ending_on_) {
        tour_ending_.update(L);
        const tour::Ending::Event e = tour_ending_.tick(L, in.triggered);
        if (e != tour::Ending::Event::kNone) audio::sound().cue(e == tour::Ending::Event::kOk ? audio::kCueOk : audio::kCueCancel);
        return;
    }
    if (tour_.goal == tour::Tour::Goal::kRace && tour_.leave >= 0) {
        tour_log_.keep(L, tour_);
        if (L >= tour_.leave + 40) start_tour_race(L);
        return;
    }
    if (tour_.exit_label() >= 0 && L >= tour_.exit_label()) return;   // the owner calls leave_tour
    const int64_t first = tour_.first;
    const bool table = tour_.page == Page::kRanking;
    tour_.update(L);
    if (tour_.first != first && (tour_.page == Page::kCar || table)) {   // from the menu of the groups or back from the table
        if (!table) make_tour_car();
        show_tour_car(L, load_waits::frames(34));
    }
    if (dealer_ring_ready_ >= 0) tour_.car_ready = true;
    const size_t at = static_cast<size_t>(tour_.car()) * cardb::kCarDbRecBytes + 0x1A0;
    float automatic = 0.0f;
    if (at + 4 <= dealer_data_.car_db.size()) std::memcpy(&automatic, dealer_data_.car_db.data() + at, 4);
    tour_.manual_ok = automatic <= 0.0f;
    const Event e = tour_.tick(L, in.triggered);
    switch (e) {
    case Event::kNone: break;
    case Event::kMove: audio::sound().cue(audio::kCueMove); break;
    case Event::kBlocked: audio::sound().cue(audio::kCueBlocked); break;
    case Event::kCancel: audio::sound().cue(audio::kCueCancel); break;
    case Event::kOk: audio::sound().cue(audio::kCueOk); break;
    case Event::kLoadCar:
        audio::sound().cue(audio::kCueMove);
        make_tour_car();
        show_tour_car(L, dayshop::car_load_move_wait());
        break;
    case Event::kSwapColour:
        audio::sound().cue(audio::kCueMove);
        make_tour_car();
        load_used_car(L, false, 0, &tour_car_, 0, true);
        break;
    case Event::kNewTour:   // the car is chosen: the old tour is gone
        audio::sound().cue(audio::kCueOk);
        if (save_) game::new_tour(*save_, tour_data_, tour_.group, tour_car_.data(), tour_rng_);
        tour_.stage = 0;
        break;
    }
    tour_log_.keep(L, tour_);
    if (e == Event::kOk && tour_.leave == L && tour_.goal == tour::Tour::Goal::kCourse) open_tour_course(L);
    if (e == Event::kOk && tour_.leave == L && tour_.goal == tour::Tour::Goal::kSetting) open_tour_setting(L);
    if (log_ && e != Event::kNone) log_info("tour: label %lld event %d page %d group %d item %d", static_cast<long long>(L), static_cast<int>(e), static_cast<int>(tour_.page), tour_.group, tour_.item);
}

tour::Ranking GarageScene::tour_ranking(const tour::Tour& v) const {
    tour::Ranking out;
    if (v.page != tour::Tour::Page::kRanking || !save_ || v.stage <= 0) return out;
    out.stages = std::min(v.stage, game::kTourStages);
    const std::vector<game::TourTotal> totals = game::tour_totals(*save_, out.stages, nullptr);
    const int leader = totals.front().id;
    out.leading = leader == game::kTourPlayer;
    out.lead_points = totals.front().points;
    for (const game::TourTotal& t : totals)
        if (t.id == game::kTourPlayer) out.points = t.points;
    for (int s = 0; s < out.stages; ++s) {
        const game::TourStage st = game::read_tour_stage(*save_, s);
        out.time += game::tour_time(st, false);
        out.loss += st.loss_ms;
        for (size_t i = 0; i < st.order.size(); ++i) {
            if (st.order[i].id == leader) out.lead_time += st.order[i].ms;
            if (st.order[i].id == game::kTourPlayer) out.got[static_cast<size_t>(s)] = game::tour_points(static_cast<int>(i));
        }
    }
    return out;
}

void GarageScene::draw_tour(int64_t L, GsBatch& gs) {
    if (tour_setting_on_ && L >= setting_.first) {
        std::vector<GsDraw> page;
        GsDraw clear;
        clear.clear = true;
        clear.target = &fb_;
        page.push_back(clear);
        setting::SettingArt::draw(art_.kit(), L, setting_log_.at(L), fb_, page, tour_.stage, tour_weather(tour_.stage));
        for (const GsDraw& d : page) emit_draw(d, gs);
        return;
    }
    if (tour_ending_on_) {
        gs.clear_target(fb_);
        std::vector<GsDraw> page;
        tour::EndingArt::draw(art_.kit(), L, tour_ending_, fb_, page);
        for (const GsDraw& d : page) emit_draw(d, gs);
        return;
    }
    if (L < tour_log_.at(L).first || ((tour_course_on_ || tour_setting_on_) && L >= tour_.leave + 40)) {
        gs.clear_target(fb_);
        return;
    }
    update_dealer_car(L);
    const tour::Tour& v = tour_log_.at(L);
    std::vector<GsDraw> ui;
    const bool loading = dealer_ring_from_ >= 0 && L >= dealer_ring_from_ && (dealer_ring_ready_ < 0 || L < dealer_ring_ready_);
    if (v.with_car() && g3d_ok_ && car_ok_ && !loading) {
        use_reflection(Garage3D::kRoomNotice);
        g3d_.emit(gs, modelxf::turntable_yaw_deg(dealer_turn_from_ >= 0 ? static_cast<int>(L - dealer_turn_from_) : 0), kStageAll, [&]() {
            std::vector<GsDraw> bd;
            tour::TourArt::backdrop(art_.kit(), L, g3d_.target(), bd);
            for (const GsDraw& d : bd) emit_draw(d, gs);
        });
        composite_3d(gs);
    } else {
        GsDraw clear;
        clear.clear = true;
        clear.target = &fb_;
        ui.push_back(clear);
        if (v.with_car()) tour::TourArt::backdrop(art_.kit(), L, fb_, ui);
    }
    if (v.with_car() && dealer_ring_from_ >= 0) {
        const double cover = dealer_ring_ready_ >= 0 && L >= dealer_ring_ready_ ? art_.car_select().cover_alpha(art_.kit(), L - dealer_ring_ready_) : 0.0;
        if (cover > 0.0) tour::TourArt::backdrop(art_.kit(), L, fb_, ui, cover);
        art_.car_select().loading(art_.kit(), L, dealer_ring_from_, dealer_ring_ready_, fb_, ui, false, dealer_ring_first_);
    }
    const int weather = tour_weather(v.stage);
    tour::TourArt::draw(art_.kit(), L, v, weather, dealer_data_, day_shop_lens_, dayshop::DayShopArt::catalogue_stats(art_.kit(), v.car(), dealer_data_), tour_ranking(v), fb_, ui);
    for (const GsDraw& d : ui) emit_draw(d, gs);
}

}  // namespace garage
