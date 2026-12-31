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

void GarageScene::leave_tour(int64_t L) {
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

void GarageScene::tick_tour(int64_t L, const PadFrame& in) {
    using Event = tour::Tour::Event;
    using Page = tour::Tour::Page;
    if (tour_.exit_label() >= 0 && L >= tour_.exit_label()) return;   // the owner calls leave_tour
    const int64_t first = tour_.first;
    tour_.update(L);
    if (tour_.first != first && tour_.page == Page::kCar) {   // back from the menu of the groups or from the table
        make_tour_car();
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
    if (log_ && e != Event::kNone) log_info("tour: label %lld event %d page %d group %d item %d", static_cast<long long>(L), static_cast<int>(e), static_cast<int>(tour_.page), tour_.group, tour_.item);
}

void GarageScene::draw_tour(int64_t L, GsBatch& gs) {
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
    int weather = 0;
    if (save_ && v.stage < game::kTourStages) weather = game::tour_kind(game::tour_course(v.stage), game::read_tour_stage(*save_, v.stage).weather);
    tour::TourArt::draw(art_.kit(), L, v, weather, dealer_data_, day_shop_lens_, dayshop::DayShopArt::catalogue_stats(art_.kit(), v.car(), dealer_data_), fb_, ui);
    for (const GsDraw& d : ui) emit_draw(d, gs);
}

}  // namespace garage
