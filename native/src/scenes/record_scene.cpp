#include "scenes/record_scene.h"

#include "audio/sound_system.h"
#include "game/course_table.h"
#include "game/dealer.h"
#include "game/record_times.h"
#include "input/pad_state.h"
#include "platform/log.h"
#include "scenes/mode_select_scene.h"
#include "scenes/record_art.h"
#include "scenes/replay_theater_art.h"
#include "ui/gs_draw.h"

namespace record {

namespace {
constexpr int kWaitLoaded = 30, kWaitCancelled = 42;   // frames in PCSX2_ref (rgy, rgc)
}

bool RecordScene::load(Renderer& r, std::string& err) {
    if (!RecordArt::load(*kit_, *game_, err)) return false;
    if (!r.create_render_target(Renderer::kTargetW, Renderer::kTargetH, fb_, err)) return false;
    out_ = r.output_target();
    r_ = &r;
    return true;
}

void RecordScene::unload(Renderer& r) {
    preview_.close(r);
    r.release_texture(fb_);
}

void RecordScene::start(int64_t first_label, int item) {
    now_.open(first_label, item);
    log_of_ = {};
    log_of_.keep(first_label - 1, now_);
}

void RecordScene::back(int64_t first_label, bool cancelled) {
    now_.back(first_label, cancelled);
    log_of_ = {};
    log_of_.keep(first_label - 1, now_);
}

void RecordScene::after_race(int64_t first_label) {
    now_.after_race(first_label);
    log_of_ = {};
    log_of_.keep(first_label - 1, now_);
}

void RecordScene::after_exchange(int64_t first_label) {
    now_.after_exchange(first_label);
    log_of_ = {};
    log_of_.keep(first_label - 1, now_);
}

void RecordScene::tick_course(int64_t L) {
    using Event = Course::Event;
    if (course_from_ < 0) {
        const int64_t first = now_.leave + kFadeOut + load_waits::frames(now_.item == Record::kExchange ? 132 : course_seen_ ? 62 : 142, 1);   // FIT: the second visit loads less
        if (L < first) return;
        course_from_ = first;
        course_seen_ = true;
        course_end_ = -1;
        course_.course = now_.course;
        course_.dir = now_.dir;
        course_.weather = now_.weather;
        course_.night = now_.night;
        course_.ghost = now_.ghost;
        course_.kind = now_.item == Record::kCa ? 1 : 0;
        if (last_kind_ == now_.item) std::copy(last_run_.begin(), last_run_.end(), course_.last);
        else std::fill(std::begin(course_.last), std::end(course_.last), -1);
        const uint32_t open = kit_->save().usable() ? kit_->save().u32(0xD4E8) : 0x7FFFFu;
        if (now_.item == Record::kExchange) {
            std::array<int, 19> prices{};
            for (int i = 0; i < 19; ++i) prices[static_cast<size_t>(i)] = static_cast<int>(game::record_target(*game_, i, 0).row[0]);
            course_.open_exchange(first, ~open & 0x7FFFFu, prices, save_ ? save_->s16(0xEC68) : 0);
        } else {
            course_.open(first, open);
        }
        course_log_ = {};
        course_log_.keep(first - 1, course_);
    }
    course_.update(L);
    const Event e = course_.tick(L, pad().triggered);
    course_log_.keep(L, course_);
    if (course_.bought >= 0) {
        if (save_ && save_->usable()) game::buy_course(*save_, course_.bought, course_.prices[static_cast<size_t>(course_.bought)]);
        if (log_) log_info("record: course %d bought, RP %d", course_.bought, course_.points);
        course_.bought = -1;
    }
    if (e != Event::kNone) audio::sound().cue(e == Event::kMove ? audio::kCueMove : e == Event::kBlocked ? audio::kCueBlocked : e == Event::kOk ? audio::kCueOk : audio::kCueCancel);
    const int64_t ex = course_.exit_label();
    if (ex < 0 || L < ex) return;
    if (course_.left == Course::Left::kChosen) {
        now_.course = course_.course;
        now_.dir = course_.dir;
        now_.weather = course_.weather;
        now_.night = course_.night;
        now_.ghost = course_.ghost;
    }
    course_end_ = ex;
    if (course_.exchange) {
        after_exchange(ex);
        return;
    }
    if (course_.left == Course::Left::kGhosts) {
        ghosts_.open_ghosts(ex, now_.item == Record::kCa);
        ghosts_log_ = {};
        ghosts_log_.keep(ex - 1, ghosts_);
        on_ghosts_ = true;
        ghosts_from_ = ex;
        ghosts_end_ = -1;
        return;
    }
    back(ex, false);
}

void RecordScene::tick_ghosts(int64_t L) {
    using Theater = theater::ReplayTheater;
    using Event = Theater::Event;
    ghosts_.update(L);
    if (ghosts_.wants_list() || ghosts_.wants_replay()) {
        replayio::Preview race;
        race.course = game::course_of_list(course_.course);
        const replayio::Set set = now_.item == Record::kCa ? replayio::Set::kGhostCa : replayio::Set::kGhostTa;
        race.dir = course_.dir;
        race.weather = game::course_weather(race.course, course_.weather);
        if (ghosts_.wants_list()) {
            ghosts_.set_list(replayio::list(root_, set, race));
            if (log_) log_info("ghosts: %zu of course %d", ghosts_.rows.size(), race.course);
        } else {
            std::string err;
            const bool ok = replayio::load(root_, set, ghosts_.slot(), ghost_run_, err, race) && !ghost_run_.cars.empty();
            log_info("ghosts: number %d %s%s", ghosts_.slot() + 1, ok ? "loaded" : "not loaded: ", err.c_str());
            ghosts_.loaded(ok);
        }
    }
    const Event e = ghosts_.tick(L, pad().triggered);
    ghosts_log_.keep(L, ghosts_);
    if (e != Event::kNone) audio::sound().cue(e == Event::kMove ? audio::kCueMove : e == Event::kBlocked ? audio::kCueBlocked : e == Event::kOk ? audio::kCueOk : audio::kCueCancel);
    const int64_t ex = ghosts_.leave >= 0 ? ghosts_.leave + Theater::kFadeOut + load_waits::frames(ghosts_.to_replay ? kWaitLoaded : kWaitCancelled, 1) : -1;
    if (ex < 0 || L < ex) return;
    on_ghosts_ = false;
    ghosts_end_ = ex;
    if (!ghosts_.to_replay) {
        course_.reopen_ghost(ex);
        course_from_ = ex;
        course_log_ = {};
        course_log_.keep(ex - 1, course_);
        return;
    }
    now_.course = course_.course;
    now_.dir = course_.dir;
    now_.weather = course_.weather;
    now_.night = course_.night;
    now_.ghost = 0;
    back(ex, false);
}

void RecordScene::tick() {
    using Event = Record::Event;
    const int64_t L = static_cast<int64_t>(clock_) + modesel::kLabelOfTick;
    if (now_.leave >= 0 && now_.goal == Record::Goal::kCourse) {
        if (on_ghosts_) tick_ghosts(L);
        else tick_course(L);
        return;
    }
    course_from_ = -1;
    if (rp_prices_.empty()) rp_prices_ = game::rp_prices(*game_);
    now_.left_to_buy[0] = !game::cars_to_exchange(kit_->save(), rp_prices_).empty();
    now_.left_to_buy[1] = !kit_->save().usable() || (~kit_->save().u32(0xD4E8) & 0x7FFFFu) != 0;
    now_.update(L);
    const Event e = now_.tick(L, pad().triggered);
    log_of_.keep(L, now_);
    if (e == Event::kNone) return;
    if (log_) log_info("record: press at label %lld: event %d, page %d, item %d", static_cast<long long>(L), static_cast<int>(e), static_cast<int>(now_.page), now_.item);
    audio::sound().cue(e == Event::kMove ? audio::kCueMove : e == Event::kBlocked ? audio::kCueBlocked : e == Event::kOk ? audio::kCueOk : audio::kCueCancel);
}

void RecordScene::draw_gs(GsBatch& gs, uint64_t frame) {
    std::vector<GsDraw> list;
    GsDraw clear;
    clear.clear = true;
    clear.target = &fb_;
    list.push_back(clear);
    const int64_t L = static_cast<int64_t>(frame) - modesel::kDisplayLag + modesel::kLabelOfTick;
    const bool on_course = course_from_ >= 0 ? L >= course_from_ : L < course_end_;
    if (ghosts_from_ >= 0 && L >= ghosts_from_ && (ghosts_end_ < 0 || L < ghosts_end_)) {
        preview_.close(*r_);
        theater::ReplayTheaterArt::draw(*kit_, L, ghosts_log_.at(L), fb_, list);
    } else if (on_course) {
        const Course& v = course_log_.at(L);
        preview_.update(*r_, *game_, true, false, v.course, v.circuit() ? 0 : v.night, v.first + load_waits::frames(v.film_wait), L);
        GsDraw film;
        RecordArt::course(*kit_, L, v, fb_, preview_.picture(fb_, film) ? &film : nullptr, list);
    } else {
        preview_.close(*r_);
        RecordArt::draw(*kit_, L, log_of_.at(L), fb_, list);
    }
    for (const GsDraw& d : list) emit_draw(d, gs);
    const float W = static_cast<float>(Renderer::kTargetW), H = static_cast<float>(Renderer::kTargetH);   // as HomeScene
    const GsVertex t1[3] = {{0, 0, 0, 0, 128, 128, 128, 128, 32}, {W, 0, 1, 0, 128, 128, 128, 128, 32}, {0, H, 0, 1, 128, 128, 128, 128, 32}};
    const GsVertex t2[3] = {{W, 0, 1, 0, 128, 128, 128, 128, 32}, {0, H, 0, 1, 128, 128, 128, 128, 32}, {W, H, 1, 1, 128, 128, 128, 128, 32}};
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t1);
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t2);
}

std::vector<int64_t> RecordScene::best_parts() const {
    if (now_.item == Record::kCa) {   // the first one is not used
        std::vector<int64_t> points = game::record_best_points(kit_->save(), now_.course, now_.dir, now_.category);
        if (!points.empty()) points.insert(points.begin(), 0);
        return points;
    }
    int m = 0, s = 0, ms = 0;
    std::vector<int64_t> parts;
    RecordArt::best_time(kit_->save(), now_, m, s, ms, &parts);
    return parts;
}

int64_t RecordScene::best_ms() const {
    int m = 0, s = 0, ms = 0;
    return RecordArt::best_time(kit_->save(), now_, m, s, ms) ? (m * 60LL + s) * 1000 + ms : -1;
}

}  // namespace record
