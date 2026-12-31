#include "scenes/vs_race.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "audio/sound_system.h"
#include "formats/key_map.h"
#include "formats/tim2.h"
#include "formats/toc.h"
#include "platform/log.h"
#include "scenes/load_waits.h"
#include "scenes/mode_select_scene.h"
#include "scenes/race_scene.h"
#include "scenes/vs_scene.h"
#include "ui/gs_draw.h"

namespace versus {

namespace {

constexpr uint32_t kTocHud = 19206, kTocReverse = 19207, kTocArrow = 19208, kTocCaPanel = 19209, kTocSpPanel = 19210, kTocTimePanel = 19211,
                   kTocWord = 19213, kTocCountdown = 19248, kTocWholeCountdown = 19293, kTocMotion = 19077;
constexpr uint32_t kTocDial = 19141, kTocDialLow = 19153;   // type 4..15; type 1..3; + 15 at night (FUN_001FE510)
constexpr int kSeqCountdown = 0, kSeqWrongWay = 0x1C, kSeqWord = 0x1E;
constexpr int kPropX = 2, kPropY = 3, kPropSx = 12, kPropSy = 13, kPropRot = 14, kPropAlpha = 15;
constexpr double kHalf = 224.0;           // the lower half lies this much below the upper one
constexpr int64_t kGo = 210, kFadeIn = 20;
constexpr int64_t kWordWait = 6, kWordLen = 60, kFadeOut = 21;
constexpr int64_t kRetireHold = 67;

// Pictures of the course names in the order of the menus.
constexpr uint32_t kTocNames[19] = {19173, 19176, 19175, 19171, 19186, 19182, 19185, 19181, 19189, 19172, 19177, 19180, 19187, 19179, 19174, 19188, 19183, 19178, 19184};

bool load_picture(Renderer& r, const BuildToc& toc, const IFileSource& game, uint32_t id, GpuTexture& out, std::string& err) {
    std::vector<uint8_t> data, rgba, alpha;
    std::vector<Tim2Picture> pics;
    if (!toc.read_entry(game, id, data, err) || !tim2_parse(data, pics, err) || pics.empty() || !tim2_decode_rgba(data, pics[0], rgba, err, &alpha)) return false;
    if (alpha.size() * 4 == rgba.size()) for (size_t i = 0; i < alpha.size(); ++i) rgba[4 * i + 3] = alpha[i];   // GsBatch wants the raw alpha
    return r.create_texture(pics[0].width, pics[0].height, rgba.data(), out, err);
}

// The middle 224 lines of `src` into the half `i` of `fb`.
void composite_half(GsBatch& gs, const GpuTexture& src, const GpuTexture& fb, int i) {
    const float W = static_cast<float>(Renderer::kTargetW), y0 = static_cast<float>(kHalf) * static_cast<float>(i), y1 = y0 + static_cast<float>(kHalf);
    const float flag = 32.0f;
    const GsVertex a{0, y0, 0, 0.25f, 128, 128, 128, 128, flag}, b{W, y0, 1, 0.25f, 128, 128, 128, 128, flag},
                   c{0, y1, 0, 0.75f, 128, 128, 128, 128, flag}, d{W, y1, 1, 0.75f, 128, 128, 128, 128, flag};
    const GsVertex t1[3] = {a, b, c}, t2[3] = {b, c, d};
    gs.add_triangle(fb, &src, GsBlend::kNormal, t1);
    gs.add_triangle(fb, &src, GsBlend::kNormal, t2);
}

uint32_t mode_msg(int mode) { return mode == Rules::kCa ? 0x369u : mode == Rules::kSp ? 0x39Eu : 0x39Fu; }

}  // namespace

bool VersusRace::load(Renderer& r, std::string& err) {
    r_ = &r;
    if (!r.create_render_target(Renderer::kTargetW, Renderer::kTargetH, fb_, err) || !r.create_render_target(Renderer::kTargetW, Renderer::kTargetH, view_, err)) return false;
    out_ = r.output_target();
    return true;
}

void VersusRace::unload(Renderer& r) {
    close();
    r.release_texture(fb_);
    r.release_texture(view_);
    r_ = nullptr;
}

void VersusRace::close() {
    if (!r_) return;
    for (int i = 0; i < 2; ++i) {
        if (course_[i].loaded()) course_[i].unload(*r_);
        own_[i].unload(*r_);
        other_[i].unload(*r_);
        r_->release_texture(dial_[i]);
    }
    r_->release_texture(name_);
    hud_.unload(*r_);
    battle_hud_.unload(*r_);
    if (ready_) audio::sound().race_end();
    ready_ = cars_ok_ = false;
    hist_.clear();
}

void VersusRace::start(int64_t first_label, const RaceRequest& rq, const saveio::SaveData& save) {
    rq_ = rq;
    save_ = save;
    replay_ = over_ = picked_ = false;
    for (auto& r : record_) r.clear();
    begin(first_label);
}

PadFrame VersusRace::both_pads() const {
    PadFrame both = pad();
    both.pressed |= pad2().pressed;
    both.triggered |= pad2().triggered;
    return both;
}

void VersusRace::start_replay(int64_t first_label) {
    if (!replay_) {
        kept_result_ = result_;
        kept_page_ = page_;
    }
    replay_ = true;
    replay_at_ = 0;
    goal_ = -1;
    subject_ = 0;
    begin(first_label);
    if (failed_) return;
    result_.set_replay();
    std::string err;
    if (!camera_.load(*game_, course_info_, battle_.road(), err)) log_info("versus: replay cameras: %s", err.c_str());
    else if (!picked_) pick_ = camera_.pick(static_cast<uint32_t>(clock_));   // the same cameras until the race is left
    picked_ = true;
    camera_.reset(pick_);
    if (log_) log_info("versus: replay from tick=%llu, %zu steps", static_cast<unsigned long long>(clock_), record_[0].size());
}

void VersusRace::end_replay() {
    if (log_) log_info("versus: replay end tick=%llu", static_cast<unsigned long long>(clock_));
    replay_ = false;
    over_ = true;
    retired_ = false;
    result_ = kept_result_;
    page_ = kept_page_;
    pause_.reset();
    hist_.clear();
    audio::sound().race_end();
    result_.reopen();
}

void VersusRace::begin(int64_t first_label) {
    const saveio::SaveData& save = save_;
    close();
    first_ = first_label;
    if (rq_.local >= 0 && !replay_) label_ = first_label;
    held_ = known_n_ = 0;
    guessed_n_ = -1;
    touches_ = off_count_[0] = off_count_[1] = off_count_[2] = 0;
    off_max_ = 0.0f;
    kept_.on = to_present_ = camera_reset_ = heard_ = false;
    last_ = Step{};
    stepped_ = false;
    exit_ = end_ = -1;
    retired_ = failed_ = false;
    local_hud_ = race::HudState{};
    local_bhud_ = race::BattleHudState{};
    pause_.reset();
    result_.reset();
    page_ = race::BattleHudState{};
    page_.course = rq_.sel.course;
    page_.dir = rq_.sel.dir;
    page_.weather = rq_.sel.weather;
    page_.night = rq_.sel.night;
    vibration_[0] = vibration_[1] = 0;
    std::string err;
    const auto fail = [&](const char* what) {
        log_error("versus: %s: %s", what, err.c_str());
        exit_ = first_label + 1;
        failed_ = true;
    };
    BuildToc toc;
    if (!r_ || !toc.load(*game_, err)) return fail("contents");
    for (uint32_t id : {kTocHud, kTocReverse, kTocArrow, kTocCaPanel, kTocSpPanel, kTocTimePanel, kTocWord, kTocCountdown, kTocWholeCountdown}) {
        if (kit_->pk_.count(id) != 0) continue;
        std::vector<uint8_t> data;
        if (!toc.read_entry(*game_, id, data, err) || !kit_->pk_[id].parse(std::move(data), err)) return fail("package");
    }
    if (seqs_.empty()) {
        std::vector<uint8_t> data;
        if (!toc.read_entry(*game_, kTocMotion, data, err) || !modesel::parse_motion_bank(data, seqs_)) return fail("motion");
    }

    game::CourseInfo& ci = course_info_;
    ci = game::CourseInfo{};
    if (!game::load_drive_curves(*game_, err)) log_info("versus: %s", err.c_str());
    if (!game::load_course_info(*game_, rq_.sel, ci, err)) return fail("course");
    if (!col_.load(*game_, ci.road, rq_.sel.ca_open, err)) return fail("collision");
    game::BattleSetup bs;
    bs.versus = true;
    bs.versus_goal_both = rq_.mode == Rules::kCa;
    bs.versus_sp = rq_.mode == Rules::kSp;
    bs.no_contact = !rq_.collide && rq_.mode != Rules::kSp;
    bs.caps = rq_.mode == Rules::kCa;
    bs.sel = rq_.sel;
    const auto s8 = [&](int i, size_t at) { return static_cast<int8_t>(rq_.cars[static_cast<size_t>(i)].record[at]); };
    bs.player_car_id = rq_.cars[0].car_id;
    bs.player_tune = game::CarTune{s8(0, 0x58), s8(0, 0x59), s8(0, 0x5A), s8(0, 0x5B), s8(0, 0x68), s8(0, 0x69), s8(0, 0x1B), rq_.cars[0].record.data()};
    bs.rival_car_id = rq_.cars[1].car_id;
    std::copy_n(rq_.cars[1].record.begin(), bs.rival_record.size(), bs.rival_record.begin());
    if (!battle_.init(*game_, bs, ci, &col_, err)) return fail("cars");

    const uint8_t cam = save.usable() ? save.u8(0x21D69) : 2u;
    cars_ok_ = true;
    for (int i = 0; i < 2; ++i) {
        const RaceCar& car = rq_.cars[static_cast<size_t>(i)];
        if (drawn(i)) {
            course_[i].set_split(split());
            if (!course_[i].load(*r_, *game_, rq_.sel, err, car.car_id, cam, false)) return fail("course picture");
            course_[i].set_mirror(!split() && (!save.usable() || (save.u8(0x21D44) | save.u8(0x21D45) | save.u8(0x21D46) | save.u8(0x21D47)) != 0));
            course_[i].set_spectators(false);
            course_[i].set_hub_drop(battle_.car(i).spec().hub_drop());
        }
        saveio::SaveData sv = save;
        if (sv.sys.size() >= 0x3880 + car.record.size()) std::copy(car.record.begin(), car.record.end(), sv.sys.begin() + 0x3880);
        sv.select_car(-1);
        for (garage::Garage3D* g : {&own_[i], &other_[1 - i]}) {
            if (!drawn(g == &own_[i] ? i : 1 - i)) continue;
            if (!g->load(*r_, *game_, sv, err)) {
                log_error("versus: car model: %s", err.c_str());
                cars_ok_ = false;
            } else {
                g->set_night_plate(*r_, toc, *game_, sv, rq_.sel.night);
            }
        }
        const int type = battle_.car(i).spec().tach_type;
        const uint32_t dial = (type >= 4 && type <= 15 ? kTocDial + static_cast<uint32_t>(type - 4) : kTocDialLow + static_cast<uint32_t>(type == 2 || type == 3 ? type - 1 : 0));
        if (!load_picture(*r_, toc, *game_, dial + (rq_.sel.night ? 15u : 0u), dial_[i], err)) return fail("dial");

        Player& p = player_[i];
        p = Player{};
        p.view.reset(!replay_ && (rq_.local < 0 || (save.usable() && save.u8(0x21D68) == 0)));
        p.smoke.set_course(rq_.sel.course, rq_.sel.weather);
        if (!p.arrows.load(*game_, ci, err)) log_info("versus: %s", err.c_str());
        p.lamps.night = rq_.sel.night;
        p.lamps.head = rq_.sel.night ? 1.0f : 0.0f;
        p.lamps.tail = rq_.sel.night || rq_.sel.weather != 0 ? 1.0f : 0.0f;
        p.lamps.reach = 0.7f + 0.1f * static_cast<float>(std::min<int>(car.record[0x3D], 3));
        if (rq_.local >= 0) {
            p.setup = rq_.setups[static_cast<size_t>(i)];
        } else if (save.usable()) {
            p.setup.map = keymap::load(save, 0, i);
            p.setup.right_stick = save.u32(0x21DC8) != 0;
            p.setup.ramp = save.u32(0x21DC4) != 0;
        } else {
            p.setup.map = keymap::defaults(0);
        }
    }
    if (rq_.list >= 0 && rq_.list < 19 && !load_picture(*r_, toc, *game_, kTocNames[rq_.list], name_, err)) return fail("name of the course");
    const game::CarSpec& mine = battle_.car(ear()).spec();
    if (!hud_.load(*r_, *game_, *kit_, mine.tach_type, mine.speed_dial, false, err)) log_info("versus: menu: %s", err.c_str());
    if (rq_.local >= 0) {
        local_hud_.has_boost = mine.turbo;
        local_hud_.drive_icon = mine.drive_icon;
        local_hud_.night = rq_.sel.night != 0;
        local_hud_.mt = !rq_.cars[static_cast<size_t>(rq_.local)].automatic;
        if (save.usable()) {
            local_hud_.meter = save.u32(0x21D60) != 0;
            local_hud_.caution = save.u32(0x21D4C) != 0;
            local_hud_.corner_arrows = save.u32(0x21D58) != 0;
        }
        local_bhud_ = page_;
        local_bhud_.alone = local_bhud_.ghost = true;   // the other car on the map and the bar, without the panel of the rivals
    }
    if (!battle_hud_.load(*r_, *game_, *kit_, rq_.sel.course, err)) return fail("result page");
    vibrate_ = !save.usable() || save.u32(0x21D64) != 0;

    audio::RaceSetup rs;   // one pair of speakers: heard from the car of player 1, over the network from the own one
    rs.car.car_id = rq_.cars[static_cast<size_t>(ear())].car_id;
    for (int i = 0; i < 3; ++i) rs.car.part_levels[i] = s8(ear(), static_cast<size_t>(0xB + 2 * i));
    rs.car.weather = rq_.sel.weather;
    rs.car.outside_only = true;
    rs.course = rq_.sel.course;
    rs.night = rq_.sel.night != 0;
    rs.pick = static_cast<unsigned>(clock_ % 3);
    audio::sound().race_begin(rs);
    ready_ = true;
    if (log_) log_info("versus: race: course=%d dir=%d weather=%d night=%d mode=%d collision=%d cars=%u/%u (first draw label %lld)", rq_.sel.course, rq_.sel.dir,
                       rq_.sel.weather, rq_.sel.night, rq_.mode, rq_.collide ? 1 : 0, rq_.cars[0].car_id, rq_.cars[1].car_id, static_cast<long long>(first_label));
}

game::CarInput VersusRace::input_of(int i, const PadFrame& in) {
    Player& p = player_[i];
    game::CarInput c = game::drive_input(in, p.setup);
    c.automatic = rq_.cars[static_cast<size_t>(i)].automatic;
    if (c.automatic) c.shift_hold = p.hold_prev;
    else c.cross_up = p.up_prev, c.square_down = p.down_prev;
    p.up_prev = game::edge(in, p.setup, 11);
    p.down_prev = game::edge(in, p.setup, 10);
    p.hold_prev = game::held(in, p.setup, 11) || game::held(in, p.setup, 10);
    return c;
}

void VersusRace::tick() {
    label_ = static_cast<int64_t>(clock_) + modesel::kLabelOfTick;
    run();
}

void VersusRace::net_recall() {
    if (!kept_.on) return;
    kept_.on = false;
    battle_ = kept_.battle;
    for (int i = 0; i < 2; ++i) player_[i].up_prev = kept_.prev[i][0], player_[i].down_prev = kept_.prev[i][1], player_[i].hold_prev = kept_.prev[i][2];
    if (camera_reset_) battle_.car_mut(rq_.local).reset_camera_filter();
    camera_reset_ = false;
}

void VersusRace::net_tick(const PadFrame pads[2]) {
    set_pad(pads[0]);
    set_second_pad(pads[1], true);
    ++label_;
    run();
}

void VersusRace::net_show(const std::vector<std::array<PadFrame, 2>>& ahead) {
    if (!ready_) return;
    int64_t n = known_n_;
    if (!ahead.empty() && !pause_.holds() && !retired_ && !over_ && !replay_) {
        kept_.on = true;
        kept_.battle = battle_;
        for (int i = 0; i < 2; ++i) kept_.prev[i][0] = player_[i].up_prev, kept_.prev[i][1] = player_[i].down_prev, kept_.prev[i][2] = player_[i].hold_prev;
        if (!stepped_) simulate(0, ahead[0].data(), true);
        for (const auto& f : ahead) simulate(++n, f.data(), true);
        to_present_ = true;
        guessed_n_ = n;
        const auto at = battle_.car(1 - rq_.local).body_origin();
        guessed_at_ = {at.x.v, at.y.v, at.z.v};
    }
    vibration_[0] = vibration_[1] = 0;
    if (to_present_) {
        if (!heard_) present(0);   // starts the sound
        present(n);
    }
    to_present_ = false;
    push(n);
}

void VersusRace::run() {
    if (!ready_ || exit_ >= 0) return;
    const int64_t L = label_;
    if (L < first_) return;
    using Event = game::RacePause::Event;
    vibration_[0] = vibration_[1] = 0;
    if (over_) {   // back from the replay
        result_.update(both_pads(), true, false);
        if (result_.done()) {
            if (result_.item() == 2) return start_replay(L + load_waits::frames(1, 1));
            exit_ = L + 1;
        }
        done(L - first_ - held_);
        return;
    }
    if (retired_) {
        ++held_;
        done(L - first_ - held_);
        if (L < end_ + kRetireHold + kFadeOut) return;
        if (!replay_) exit_ = L + 1;   // SEEN: no result page
        else if (pause_.again()) start_replay(L + load_waits::frames(1, 1));
        else end_replay();
        return;
    }
    const bool was_shown = pause_.shown();
    if (was_shown) {
        const bool held = pause_.holds();
        const Event e = pause_.step(both_pads());   // SEEN: the pad of player 2 opens the menu and moves in it as well
        if (e == Event::kChanged || e == Event::kCancel) {
            const game::RacePause::Values v = e == Event::kCancel ? pause_.before() : pause_.values();
            vibrate_ = v.vibration;
            if (replay_) audio::sound().set_levels(v.music, v.effects);
        }
        if (e == Event::kMoved || e == Event::kChanged) audio::sound().cue(audio::kCueMove);
        else if (e == Event::kBlocked) audio::sound().cue(audio::kCueBlocked);
        else if (e == Event::kOk) audio::sound().cue(audio::kCueOk);
        else if (e == Event::kStart) audio::sound().cue(audio::kCuePause);
        else if (e == Event::kCancel) audio::sound().cue(audio::kCueCancel);
        if (e == Event::kRetired || e == Event::kAgainChosen) {
            retired_ = true;
            end_ = L;
            if (log_) log_info("versus: EXIT tick=%llu", static_cast<unsigned long long>(clock_));
        }
        if (held && !pause_.holds() && !retired_) audio::sound().race_pause(false);
    }
    if (pause_.holds() || retired_) {
        ++held_;
        done(L - first_ - held_);
        return;
    }
    const int64_t n = L - first_ - held_;
    if (n == 1 && !stepped_) step(0);   // loaded in the tick of the first label: 210 steps before GO, as GarageScene
    stepped_ = true;
    step(n);
    if (end_ >= 0 && replay_) {
        result_.update(PadFrame{}, true, battle_.sp().player_won);
        if (result_.result_active()) return end_replay();
    } else if (end_ >= 0) {
        result_.update(rq_.local >= 0 ? both_pads() : pad(), true, battle_.sp().player_won);   // over the network either player may go on
        if (result_.done()) {
            if (result_.item() == 2) return start_replay(L + load_waits::frames(1, 1));
            exit_ = L + 1;
        }
    }
    if (battle_.sp().ended && end_ < 0) {
        end_ = L;
        page_.ended = true;
        result_.set_versus({battle_.sp().player_won ? 1 : battle_.sp().rival_won ? 2 : 3, mode_msg(rq_.mode)});
        if (log_ && rq_.local >= 0) log_info("versus: other car off its guess: worst %.2f m, over 5 cm %d, 20 cm %d, 1 m %d times; %d ticks with contact (SP)", off_max_, off_count_[0], off_count_[1], off_count_[2], touches_);
        if (log_) log_info("versus: end tick=%llu winner=%d time=%lld points=%d/%d sp=%d/%d", static_cast<unsigned long long>(clock_),
                           battle_.sp().player_won ? 1 : battle_.sp().rival_won ? 2 : 3, static_cast<long long>(battle_.sp().clock_ticks), battle_.ca().total(),
                           battle_.ca2().total(), battle_.sp().sp[0], battle_.sp().sp[1]);
    }
    done(n);
    if (!was_shown && end_ < 0 && n >= kGo && ((pad().triggered | pad2().triggered) & pad::kStart) != 0) {
        const auto level = [&](size_t at) { return save_.usable() ? static_cast<int>(save_.u8(at)) : 15; };
        if (replay_) pause_.open({level(0x21D6C), level(0x21D6D), vibrate_}, game::RacePause::kVersusReplay);
        else pause_.open({15, 15, vibrate_}, game::RacePause::kVersus);
        audio::sound().race_pause(true);
        audio::sound().cue(audio::kCuePause);
    }
}

void VersusRace::done(int64_t n) {
    known_n_ = n;
    if (rq_.local < 0) push(n);   // else net_show() does
}

void VersusRace::step(int64_t n) {
    const PadFrame pads[2] = {pad(), pad2()};
    simulate(n, pads, false);
    if (rq_.local < 0 || replay_) present(n);
    else to_present_ = true;
}

void VersusRace::simulate(int64_t n, const PadFrame pads[2], bool guess) {
    Step& s = last_;
    s.go = n >= kGo, s.ended = battle_.sp().ended;
    for (int i = 0; i < 2; ++i) {
        s.pad[i] = pads[i];
        s.in[i] = input_of(i, pads[i]);
        s.hold[i] = battle_.car(i).state().idle_frames >= 60;
    }
    game::CarInput (&in)[2] = s.in;
    for (size_t i = 0; i < 2 && !guess; ++i) {
        if (replay_) in[i] = replay_at_ < record_[i].size() ? record_[i][replay_at_] : game::CarInput{};
        else if (!result_.result_active()) record_[i].push_back(in[i]);
    }
    if (replay_) ++replay_at_;
    battle_.step(in[0], s.go, &in[1]);
    if (!guess && (battle_.sp_contact_hit(0) || battle_.sp_contact_hit(1))) ++touches_;
    if (n == guessed_n_ && rq_.local >= 0 && !replay_) {
        guessed_n_ = -1;
        const auto at = battle_.car(1 - rq_.local).body_origin();
        const float off = std::hypot(at.x.v - guessed_at_[0], at.y.v - guessed_at_[1], at.z.v - guessed_at_[2]);
        off_max_ = std::max(off_max_, off);
        off_count_[0] += off > 0.05f, off_count_[1] += off > 0.2f, off_count_[2] += off > 1.0f;
    }
}

void VersusRace::present(int64_t n) {
    heard_ = true;
    const bool go = last_.go, ended = last_.ended;
    const bool (&hold)[2] = last_.hold;
    const game::CarInput (&in)[2] = last_.in;
    for (int i = 0; i < 2; ++i) {
        Player& p = player_[i];
        const game::CarPhysics& car = battle_.car(i);
        const game::CarPhysicsState& st = car.state();
        const auto org = car.body_origin();
        if (drawn(i)) step_effects(i, n);
        const PadFrame& frame = last_.pad[i];
        const bool seat = p.view.view().seat();
        if (replay_) p.view.step(false, false, battle_.car_mut(i));
        else if (rq_.local == i) p.view.step(game::held(frame, p.setup, 15), game::edge(frame, p.setup, 6), battle_.car_mut(i));   // only for the picture
        else p.view.step(false, false, battle_.car_mut(i));
        if (rq_.local == i && seat && !p.view.view().seat()) camera_reset_ = true;
        if (go && vibrate_ && !replay_) vibration_[i] = p.vibration.step(st, org);
        const float kmh = st.speed_ms * 3.6f;
        p.wrong_way.step(kmh, st.vel, p.arrows.direction());
        if (p.wrong_way.beep() && drawn(i) && !replay_) audio::sound().cue(audio::kCueWrongWay);
        p.arrows.step(org.x.v, org.z.v, kmh, p.wrong_way.on(), p.wrong_way.age() >= 0);
        const bool half = split();   // the dials of the halves go from -90 to 90 degrees (SEEN: trace of the meter record +0x34)
        p.tach_deg = race::step_meter(p.tach_deg, st.rpm, 0.0, race::tach_max_rpm(car.spec().tach_type), half ? -90.0 : -114.0, half ? 90.0 : 127.0, 10.0);
        const bool brake_on = !go || in[i].brake > 0.0f || hold[i] || ended;
        p.lamps.brake = std::clamp(p.lamps.brake + (brake_on ? 0.2f : -0.2f), 0.0f, 1.0f);
        p.lamps.reverse = std::clamp(p.lamps.reverse + (st.gear < 0 ? 0.2f : -0.2f), 0.0f, 1.0f);
        if (rq_.mode == Rules::kCa) p.ca.tick(i == 0 ? battle_.ca() : battle_.ca2(), battle_.sp().ended);
    }
    const int me = ear();
    if (replay_) step_replay_camera(n);
    else if (rq_.local >= 0) step_local_hud();
    const auto org = battle_.car(me).body_origin();
    const float at[3] = {org.x.v, org.y.v, org.z.v};
    const game::CarPhysicsState& st = battle_.car(me).state();
    const race::RaceCamera& rc = course_[me].start_camera();
    audio::Listener ear = audio::chase_listener(at, st.rot, st.cam_q, rc.follow_back, rc.follow_up, rc.hub_drop);
    double pos[3], rot[9], eye[3], target[3];
    for (int i = 0; i < 3; ++i) pos[i] = at[i];
    for (int i = 0; i < 9; ++i) rot[i] = st.rot[i];
    const game::ViewState& look = player_[me].view.view();
    game::seat_camera(rc.seat, look, pos, rot, eye, target);
    for (int i = 0; look.seat() && i < 3; ++i) {
        ear.eye[i] = static_cast<float>(eye[i]);
        ear.target[i] = static_cast<float>(target[i]);
        ear.up[i] = st.rot[3 + i];
    }
    ear.seat = look.seat();
    audio::sound().race_tick(n, st, battle_.car(me).spec(), ear);
    if (player_[me].arrows.has_tunnel()) audio::sound().tunnel(player_[me].arrows.in_tunnel());
}

// FUN_00134250: the camera goes over to the other car when that one is ahead and comes into another part of the road, or when its own
// car has reached the goal.
void VersusRace::step_replay_camera(int64_t n) {
    Place now[2];
    for (int i = 0; i < 2; ++i) {
        const auto at = battle_.car(i).body_origin();
        now[i].pos[0] = at.x.v, now[i].pos[1] = at.y.v, now[i].pos[2] = at.z.v;
        std::copy_n(battle_.car(i).state().rot, 9, now[i].rot);
    }
    if (replay_at_ <= 1) before_[0] = now[0], before_[1] = now[1];
    if (camera_.loaded()) {
        if (n + 1 - game::ReplayCamera::kLineUp >= game::ReplayCamera::kStart) {
            const game::AiCarView &me = battle_.view(subject_), &ot = battle_.view(1 - subject_);
            const float len = battle_.race_length();
            if (((me.dist < ot.dist && ot.dist < len) || len <= me.dist) && camera_.part_of(ot.course_idx) != camera_.part()) {
                subject_ = 1 - subject_;
                camera_.ride(before_[subject_].pos, before_[subject_].rot);
            }
        }
        const game::AiCarView& v = battle_.view(subject_);
        if (battle_.sp().ended) ++goal_;
        camera_.step(n, goal_, now[subject_].pos, now[subject_].rot, v.course_idx, v.course_frac);
    }
    before_[0] = now[0], before_[1] = now[1];
}

// As GarageScene::step_race.
void VersusRace::step_local_hud() {
    const int me = rq_.local;
    const Player& p = player_[me];
    const game::CarSpec& spec = battle_.car(me).spec();
    const game::CarPhysicsState& st = battle_.car(me).state();
    race::HudState& h = local_hud_;
    h.seat = p.view.view().seat();
    h.mirror = course_[me].mirror_on() && p.view.view().driver && !p.view.view().back;
    h.handbrake = st.handbrake > 0.0f && !battle_.sp().ended;
    h.speed_kmh = static_cast<int>(st.speed_ms * 3.6f);
    h.gear = st.gear > 0 && spec.gear_count == 1 ? 9 : st.gear;
    h.throttle = st.throttle;
    h.wrong_way = p.wrong_way.age();
    h.arrows = p.arrows.shown();
    h.tach_deg = p.tach_deg;
    h.speed_deg = race::step_meter(h.speed_deg, st.speed_ms * 3.6, 0.0, race::speed_dial_max(spec.speed_dial), -181.0, 40.0, 5.0);
    h.boost_deg = race::step_meter(h.boost_deg, st.boost_bar - 1.0f, -1.0, 2.0, -180.0, 90.0, 10.0);
    h.tire_frac = st.tyre_wear;
    h.brake_frac = st.brake_heat / 100.0f;
    race::BattleHudState& b = local_bhud_;
    b.race_length = battle_.race_length();
    b.dist[0] = battle_.view(me).dist;
    b.dist[1] = battle_.view(1 - me).dist;
    b.gap_m = b.dist[0] - b.dist[1];
    b.clock_ticks = battle_.sp().clock_ticks;
    const auto place = [&](int i, float* pos, float* rot) {
        const auto o = battle_.car(i).body_origin();
        pos[0] = o.x.v, pos[1] = o.y.v, pos[2] = o.z.v;
        std::copy_n(battle_.car(i).state().rot, 9, rot);
    };
    place(me, b.player_pos, b.player_rot);
    place(1 - me, b.rival_pos, b.rival_rot);
}

uint32_t VersusRace::state_hash() const {
    uint32_t h = 2166136261u;
    const auto add = [&](const auto& v) {
        uint8_t b[sizeof v];
        std::memcpy(b, &v, sizeof v);
        for (uint8_t x : b) h = (h ^ x) * 16777619u;
    };
    if (!ready_) return h;
    for (int i = 0; i < 2; ++i) {
        const game::CarPhysicsState& s = battle_.car(i).state();
        for (double v : s.pos) add(v);
        for (float v : s.quat) add(v);
        for (float v : s.lin_mom) add(v);
        for (float v : s.ang_mom) add(v);
        for (float v : s.wheel_omega) add(v);
        for (float v : s.disc_temp) add(v);
        add(s.omega_e), add(s.gear), add(s.steer_s), add(s.throttle), add(s.brake), add(s.tyre_wear), add(battle_.sp().sp[i]);
    }
    const int32_t rest[4] = {battle_.ca().total(), battle_.ca2().total(), static_cast<int32_t>(battle_.sp().clock_ticks), static_cast<int32_t>(held_)};
    for (int32_t v : rest) add(v);
    return h;
}

// Contact points of the wheels, as GarageScene::step_smoke.
void VersusRace::step_effects(int i, int64_t n) {
    Player& p = player_[i];
    const game::CarPhysics& car = battle_.car(i);
    const game::CarPhysicsState& st = car.state();
    if (!st.started) {
        p.smoke.reset();
        p.flame.reset();
        p.skids.reset();
        return;
    }
    const std::array<double, 3> bp = car.spec().body_position(st.pos, st.rot);
    float contact[4][3] = {};
    bool grounded[4] = {};
    for (int w = 0; w < 4; ++w) {
        float loc[3];
        const float radius = w < 2 ? car.spec().wheel_radius_f : car.spec().wheel_radius_r;
        if (!own_[i].wheel_contact_local(w, radius, loc)) continue;
        loc[1] += st.susp_z[w];
        for (int k = 0; k < 3; ++k) contact[w][k] = static_cast<float>(bp[static_cast<size_t>(k)]) + loc[0] * st.rot[k] + loc[1] * st.rot[3 + k] + loc[2] * st.rot[6 + k];
        game::GroundHit gh;
        if (col_.query_ground(contact[w][0], contact[w][1] + radius, contact[w][2], gh) && gh.hit) contact[w][1] = gh.surface_y;
        grounded[w] = st.wheel_load[w] > 0.0f;
    }
    p.smoke.step(contact, st.wheel_slip_speed, st.wheel_omega, grounded, st.wheel_kind);
    p.flame.step(st.flame_scale);
    p.skids.step(n + first_ - modesel::kLabelOfTick, contact, st.wheel_slip_speed, grounded, st.wheel_kind, st.rot + 6, st.road_normal);
}

void VersusRace::push(int64_t n) {
    Snap s;
    s.tick = static_cast<int64_t>(clock_);
    s.n = n;
    s.pause = pause_.view();
    s.result = result_;
    s.dark = retired_;
    s.clock_ticks = battle_.sp().clock_ticks;
    s.end = end_ >= 0 ? label_ - end_ : -1;
    for (int i = 0; i < 2; ++i) {
        const Player& p = player_[i];
        Half& h = s.half[static_cast<size_t>(i)];
        h.st = battle_.car(i).state();
        h.lamps = p.lamps;
        h.view = p.view.view();
        h.smoke = p.smoke.particles();
        h.flame = p.flame.particles();
        if (!pause_.shown()) h.arrows = p.arrows.shown();
        h.tach_deg = p.tach_deg;
        h.wrong_way = pause_.shown() ? -1 : p.wrong_way.age();
        h.points = p.ca.total;
        h.section = p.ca.shown;
        h.sp = std::max(0.0, battle_.sp().sp[i] / 12000.0);
        h.dist = battle_.view(i).dist;
    }
    if (replay_) {   // always from the roadside (SEEN: Triangle does nothing)
        s.shot = camera_.shot();
        s.subject = subject_;
    }
    if (rq_.local >= 0) {
        s.hud = local_hud_;
        s.bhud = local_bhud_;
        if (pause_.shown()) s.hud.arrows = {}, s.hud.wrong_way = -1;
    }
    hist_.push_back(std::move(s));
    while (hist_.size() > 16) hist_.pop_front();
}

const VersusRace::Snap* VersusRace::snap_at(int64_t tick) const {
    if (hist_.empty()) return nullptr;
    if (tick <= hist_.front().tick) return &hist_.front();
    if (tick >= hist_.back().tick) return &hist_.back();
    return &hist_[static_cast<size_t>(tick - hist_.front().tick)];
}

void VersusRace::draw_half(int i, const Snap& s, GsBatch& gs, int64_t display_tick) {
    add_cars(i, s, gs, display_tick);
    course_[i].emit(gs);
    composite_half(gs, course_[i].target(), fb_, i);   // the game draws the halves without the vertical filter of a one-player race
}

// Over the network: the picture of a one-player race.
void VersusRace::draw_local(const Snap& s, GsBatch& gs, int64_t display_tick) {
    const int i = replay_ ? s.subject : rq_.local;
    race::RaceCourse& c = course_[i];
    c.set_shot(s.shot.on ? &s.shot : nullptr);
    add_cars(i, s, gs, display_tick);
    c.emit(gs);
    race::composite_course(gs, c.target(), fb_, false);
    c.emit_mirror(gs, fb_);
    c.emit_flares(gs, fb_);
}

void VersusRace::add_cars(int i, const Snap& s, GsBatch& gs, int64_t display_tick) {
    race::RaceCourse& c = course_[i];
    if (cars_ok_) {
        const Half &a = s.half[static_cast<size_t>(i)], &b = s.half[static_cast<size_t>(1 - i)];
        const game::CarSpec &sa = battle_.car(i).spec(), &sb = battle_.car(1 - i).spec();
        const std::array<double, 3> pa = sa.body_position(a.st.pos, a.st.rot), pb = sb.body_position(b.st.pos, b.st.rot);
        c.attach_car(*r_, own_[i], gs);
        c.set_other_car(pb.data(), b.st.rot, b.lamps.head);
        std::vector<game::SmokeParticle> smoke = a.smoke;   // that of both cars; update_car_pose copies it
        smoke.insert(smoke.end(), b.smoke.begin(), b.smoke.end());
        c.update_car_pose(own_[i], pa.data(), a.st.rot, a.st.cam_q, a.st.wheel_spin, a.lamps, &a.st.ground_point[0][0], a.st.ground_shade, &smoke, a.st.steer_vis,
                          a.st.susp_z, &player_[i].skids, display_tick, a.st.wheel_omega, &a.flame, a.view);
        garage::Garage3D::CarLamps lamps = b.lamps;
        lamps.pool = true;
        c.append_rival_car(other_[i], pb.data(), b.st.rot, b.st.wheel_spin, lamps, &b.st.ground_point[0][0], b.st.ground_shade, b.st.steer_vis, b.st.susp_z,
                           b.st.wheel_omega, nullptr);
    }
}

void VersusRace::play(home::HomeArt::Ctx& cx, uint32_t pkid, int seq, int64_t c) const {
    const auto it = seqs_.find(seq);
    if (it == seqs_.end()) return;
    for (const modesel::MotionTrack& tr : it->second.tracks) {
        const int prop = static_cast<int>(tr.prop);
        double v = it->second.value_bezier(tr.obj, tr.prop, c, kit_->node_default(pkid, tr.obj, prop));
        if (prop == 23) v = std::floor(v);
        else if (prop == kPropAlpha) v = std::clamp(v, 0.0, 1.0);
        cx.ov[{pkid, tr.obj}][prop] = v;
    }
}

void VersusRace::draw_hud(const Snap& s, std::vector<GsDraw>& out) const {
    home::HomeArt::Ctx cx;
    cx.fb = &fb_;
    cx.out = &out;
    constexpr uint32_t kParts = 32, kShadow = 23;
    const auto alpha = [&](uint32_t p, double a) { cx.ov[{kTocHud, p}][kPropAlpha] = a; };
    // The dials lie over their shadows and under everything else.
    for (uint32_t p = 6; p < kParts; ++p) alpha(p, p == kShadow || p == kShadow + 1 ? 1.0 : 0.0);
    kit_->walk(cx, kTocHud, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    const int white[4] = {128, 128, 128, 128};
    for (int i = 0; i < 2; ++i) {
        const GpuTexture& t = dial_[i];
        const double uv[4] = {0.0, 0.0, static_cast<double>(t.w), static_cast<double>(t.h)}, y = 88.0 + kHalf * i;
        kit_->emit_quad(cx, true, &t, 504.0, y, 504.0 + t.w, y + t.h, uv, white);
    }
    if (name_.w > 0) {
        const double uv[4] = {0.0, 0.0, static_cast<double>(name_.w), static_cast<double>(name_.h)};
        kit_->emit_quad(cx, true, &name_, 24.0, 408.0, 24.0 + name_.w, 408.0 + name_.h, uv, white);
    }
    cx.ov.clear();
    alpha(kShadow, 0.0);
    alpha(kShadow + 1, 0.0);
    const float len = std::max(battle_.race_length(), 1.0f);
    double at[2];
    for (uint32_t i = 0; i < 2; ++i) {
        const Half& h = s.half[i];
        const game::CarSpec& spec = battle_.car(static_cast<int>(i)).spec();
        const int v = std::clamp(static_cast<int>(h.st.speed_ms * 3.6f), 0, 999), g = spec.gear_count == 1 && h.st.gear > 0 ? 9 : h.st.gear;
        cx.frame_ov[{kTocHud, 3 * i}] = 20u + static_cast<uint32_t>(v / 100);
        cx.frame_ov[{kTocHud, 3 * i + 1}] = 20u + static_cast<uint32_t>(v / 10 % 10);
        cx.frame_ov[{kTocHud, 3 * i + 2}] = 20u + static_cast<uint32_t>(v % 10);
        alpha(8 + i, h.st.handbrake > 0.0f && s.end < 0 ? 1.0 : 0.0);
        cx.frame_ov[{kTocHud, 10 + i}] = g < 0 ? 19u : g == 0 ? 18u : 8u + static_cast<uint32_t>(std::min(g, 9));
        cx.frame_ov[{kTocHud, 12 + i}] = rq_.cars[i].automatic ? 7u : 8u;
        cx.ov[{kTocHud, 12 + i}][23] = h.st.throttle == 1.0f ? 1.0 : 0.0;
        cx.ov[{kTocHud, 21 + i}][kPropRot] = h.tach_deg;
        const double wear[2] = {std::clamp<double>(h.st.brake_heat / 100.0, 0.0, 1.0), std::clamp<double>(h.st.tyre_wear, 0.0, 1.0)};
        for (uint32_t k = 0; k < 2; ++k) {
            const uint32_t p = 25 + 2 * k + i;
            cx.ov[{kTocHud, p}][kPropSx] = 13.0 * wear[k];
            if (wear[k] <= 0.0) alpha(p, 0.0);
        }
        at[i] = std::clamp<double>(h.dist / len, 0.0, 1.0);
        cx.ov[{kTocHud, 16 + i}][kPropY] = 312.0 - 184.0 * at[i];
    }
    const double low = std::min(at[0], at[1]);
    cx.ov[{kTocHud, 18}][kPropSy] = 12.0 * low;
    cx.ov[{kTocHud, 19}][kPropSy] = 12.0 * std::fabs(at[0] - at[1]);
    cx.ov[{kTocHud, 19}][kPropY] = kit_->node_default(kTocHud, 19, kPropY) - 192.0 * low;
    kit_->walk(cx, kTocHud, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
}

void VersusRace::draw_top(const Snap& s, std::vector<GsDraw>& out) const {
    home::HomeArt::Ctx cx;
    cx.fb = &fb_;
    cx.out = &out;
    if (rq_.mode == Rules::kSpeed) {
        const int64_t t = std::min<int64_t>(s.clock_ticks * 1000 / 60, 99LL * 60000 + 59999), m = t / 60000, sec = t / 1000 % 60, ms = t % 1000;
        const int64_t d[7] = {m / 10, m % 10, sec / 10, sec % 10, ms / 100, ms / 10 % 10, ms % 10};
        for (uint32_t i = 0; i < 7; ++i) cx.frame_ov[{kTocTimePanel, i}] = static_cast<uint32_t>(d[i]);
        const bool whole = rq_.local >= 0;   // from the line between the halves to the upper right corner
        kit_->walk(cx, kTocTimePanel, -1, whole ? 220.0 : 0.0, whole ? -196.0 : 0.0, 1.0, 1.0, 1.0, true);
    } else if (rq_.mode == Rules::kCa) {
        const auto digits = [&](uint32_t first, uint32_t count, int v, uint32_t frame) {
            for (uint32_t i = 0; i < count; ++i, v /= 10) {
                const uint32_t p = first + count - 1 - i;
                cx.frame_ov[{kTocCaPanel, p}] = frame + static_cast<uint32_t>(v % 10);
                if (i > 0 && v == 0) cx.ov[{kTocCaPanel, p}][kPropAlpha] = 0.0;
            }
        };
        for (uint32_t i = 0; i < 2; ++i) {   // the points of the cap in the large digits (SEEN: a 0 outside the caps), the total beside its name
            const Half& h = s.half[i];
            digits(4 + 5 * i, 5, h.section, 0);
            digits(16 + 6 * i, 6, h.points, 11);
        }
        if (rq_.local >= 0) {   // own panel at the top, the total of the other player beside it
            const auto all = cx.ov;
            for (int i : {rq_.local, 1 - rq_.local}) {
                const bool mine = i == rq_.local;
                cx.ov = all;
                for (uint32_t p = 0; p < 28; ++p) {
                    const bool large = p >= 4 && p < 14, total = p >= 16;   // digits: 5 and 6 for each player
                    const bool second = large ? p >= 9 : total ? p >= 22 : kit_->node_default(kTocCaPanel, p, kPropY) >= kHalf;
                    if (second != (i == 1) || (!mine && (large || kit_->node_default(kTocCaPanel, p, kPropX) > 320.0))) cx.ov[{kTocCaPanel, p}][kPropAlpha] = 0.0;
                }
                kit_->walk(cx, kTocCaPanel, -1, mine ? 0.0 : 130.0, i == 1 ? -kHalf : 0.0, 1.0, 1.0, mine ? 1.0 : 0.6, true);
            }
            return;
        }
        kit_->walk(cx, kTocCaPanel, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    } else {
        for (uint32_t i = 0; i < 2; ++i) {
            cx.ov[{kTocSpPanel, 2 * i}][kPropSx] = 31.0 * s.half[i].sp;
            cx.ov[{kTocSpPanel, 2 * i + 1}][kPropSx] = 31.0 * s.half[i].sp;
        }
        kit_->walk(cx, kTocSpPanel, -1, 0.0, rq_.local >= 0 ? -200.0 : 0.0, 1.0, 1.0, 1.0, true);
    }
}

// RaceHud::draw_countdown with every part twice (FUN_001F8800).
void VersusRace::draw_countdown(int64_t n, std::vector<GsDraw>& out) const {
    const int64_t c = n;
    const auto it = seqs_.find(kSeqCountdown);
    if (c < 0 || it == seqs_.end() || c > static_cast<int64_t>(it->second.length)) return;
    home::HomeArt::Ctx cx;
    cx.fb = &fb_;
    cx.out = &out;
    const uint32_t word = rq_.mode == Rules::kCa ? 14u : rq_.mode == Rules::kSp ? 15u : 17u;
    cx.frame_ov[{kTocCountdown, 18}] = cx.frame_ov[{kTocCountdown, 19}] = word;
    if (n >= 32) {
        const int m = n <= kGo ? static_cast<int>((kGo + 59 - n) % 60) : 1;
        float v = static_cast<float>(m) * 0.16667f;
        for (uint32_t k = 1; k < 4; ++k) {
            const int d = static_cast<int>(v);
            cx.frame_ov[{kTocCountdown, k}] = cx.frame_ov[{kTocCountdown, 4 + k}] = 3u + static_cast<uint32_t>(d);
            v = (v - static_cast<float>(d)) * 10.0f;
        }
    }
    play(cx, kTocCountdown, kSeqCountdown, c);
    kit_->walk(cx, kTocCountdown, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
}

// FUN_001F6580 for two players: the arrow k of player i is part i + 2k.
void VersusRace::draw_arrows(int i, const Half& h, std::vector<GsDraw>& out) const {
    static constexpr uint32_t kFrame[11] = {2, 4, 6, 8, 1, 3, 5, 7, 0, 10, 9};   // jump table 0x3D64A0
    constexpr double kGap = 35.0;
    const uint32_t me = static_cast<uint32_t>(i);
    const double base_x = kit_->node_default(kTocArrow, 2 + me, kPropX), base_y = kit_->node_default(kTocArrow, 2 + me, kPropY);
    const double slide = base_y - kit_->node_default(kTocArrow, me, kPropY), small = kit_->node_default(kTocArrow, me, kPropSx);
    if (slide <= 0.0) return;
    home::HomeArt::Ctx cx;
    cx.fb = &fb_;
    cx.out = &out;
    for (uint32_t p = 0; p < 4; ++p) cx.ov[{kTocArrow, p}][kPropAlpha] = 0.0;
    bool any = false;
    double prev = 448.0;
    for (uint32_t k = 0; k < 2; ++k) {
        const game::CornerArrow& a = h.arrows[k];
        if (a.id < 0 || a.kind < 0 || a.kind > 10) continue;
        double y = base_y;
        if (a.t < 0.05f) y = base_y - slide + slide * a.t / 0.05;
        else if (a.t > 0.95f) y = base_y + slide * (a.t - 0.95) / 0.05;
        y = std::min(y, prev - kGap);
        prev = y;
        const double s = 1.0 - std::abs(static_cast<int>(base_y - y)) / slide;
        const double alpha = y > base_y ? s / 3.0 : k > 0 ? s + 1.0 / (k + 2) : s;
        cx.frame_ov[{kTocArrow, me + 2 * k}] = kFrame[a.kind];
        auto& p = cx.ov[{kTocArrow, me + 2 * k}];
        p[kPropX] = base_x;
        p[kPropY] = y;
        p[kPropSx] = p[kPropSy] = small + s * (1.0 - small);
        p[kPropAlpha] = std::clamp(alpha, 0.0, 1.0);
        any = true;
    }
    if (any) kit_->walk(cx, kTocArrow, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
}

void VersusRace::emit(const std::vector<GsDraw>& list, GsBatch& gs) const {
    for (const GsDraw& d : list) emit_draw(d, gs);
}

void VersusRace::draw_gs(GsBatch& gs, uint64_t frame) {
    const Snap* s = snap_at(static_cast<int64_t>(frame) - modesel::kDisplayLag);
    std::vector<GsDraw> list;
    GsDraw clear;
    clear.clear = true;
    clear.target = &fb_;
    list.push_back(clear);
    emit(list, gs);
    list.clear();
    const int64_t L = static_cast<int64_t>(frame) - modesel::kDisplayLag + modesel::kLabelOfTick;
    if (ready_ && s && s->result.result_active()) {
        battle_hud_.draw_overlay(*kit_, page_, s->result, fb_, list);
    } else if (ready_ && s && L >= first_) {
        const bool whole = !split();
        if (whole) draw_local(*s, gs, s->n + first_ - modesel::kLabelOfTick);
        else for (int i = 0; i < 2; ++i) draw_half(i, *s, gs, s->n + first_ - modesel::kLabelOfTick);
        home::HomeArt::Ctx cx;
        cx.L = L;
        cx.fb = &fb_;
        cx.out = &list;
        if (replay_) {   // no dials and no names
        } else if (whole) {
            hud_.draw(*kit_, s->hud, fb_, list, true);
            battle_hud_.draw(*kit_, s->bhud, fb_, list);
        } else {
            draw_hud(*s, list);
        }
        if (!replay_) draw_top(*s, list);
        for (int i = 0; !whole && i < 2; ++i) draw_arrows(i, s->half[static_cast<size_t>(i)], list);
        const int age[2] = {s->half[0].wrong_way, s->half[1].wrong_way};
        for (uint32_t i = 0; i < 2; ++i) {
            const auto it = seqs_.find(kSeqWrongWay);
            cx.ov[{kTocReverse, i}][kPropAlpha] =
                age[i] < 0 || replay_ || it == seqs_.end() ? 0.0 : std::clamp(it->second.value_bezier(0, kPropAlpha, age[i] % (static_cast<int64_t>(it->second.length) + 1), 1.0), 0.0, 1.0);
        }
        if (!whole && (age[0] >= 0 || age[1] >= 0)) kit_->walk(cx, kTocReverse, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
        if (whole) hud_.draw_countdown(*kit_, s->n, rq_.mode == Rules::kCa ? race::RaceHud::Words::kCaKing : rq_.mode == Rules::kSp ? race::RaceHud::Words::kSpKing : race::RaceHud::Words::kSpeedKing, fb_, list);
        else draw_countdown(s->n, list);
        if (replay_) {   // no word at the end
        } else if (whole && s->end >= kWordWait && !s->dark) {
            battle_hud_.draw_banner(*kit_, std::min<int64_t>(s->end - kWordWait, kWordLen), race::BattleHud::Banner::kConclude, fb_, list);
        } else if (s->end >= kWordWait && !s->dark) {   // CONCLUDE
            const auto it = seqs_.find(kSeqWord);
            const int64_t c = std::min<int64_t>(s->end - kWordWait, kWordLen);
            for (uint32_t i = 0; it != seqs_.end() && i < 2; ++i)
                for (int prop : {kPropSx, kPropSy, kPropAlpha})
                    cx.ov[{kTocWord, i}][prop] = it->second.value_bezier(0, static_cast<uint32_t>(prop), c, kit_->node_default(kTocWord, i, prop));
            kit_->walk(cx, kTocWord, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
        }
        hud_.draw_pause(*kit_, s->pause, fb_, list);
        const int64_t out_from = s->dark ? kRetireHold : kWordWait + kWordLen;
        int black = s->n < kFadeIn ? static_cast<int>(128 * (kFadeIn - std::max<int64_t>(s->n, 0)) / kFadeIn) : 0;
        if (s->end >= out_from) black = std::max(black, static_cast<int>(128 * std::min<int64_t>(s->end - out_from, kFadeOut - 1) / (kFadeOut - 1)));
        if (black > 0) kit_->emit_black(cx, black);
    }
    const float W = static_cast<float>(Renderer::kTargetW), H = static_cast<float>(Renderer::kTargetH);
    emit(list, gs);
    const GsVertex t1[3] = {{0, 0, 0, 0, 128, 128, 128, 128, 32}, {W, 0, 1, 0, 128, 128, 128, 128, 32}, {0, H, 0, 1, 128, 128, 128, 128, 32}};
    const GsVertex t2[3] = {{W, 0, 1, 0, 128, 128, 128, 128, 32}, {0, H, 0, 1, 128, 128, 128, 128, 32}, {W, H, 1, 1, 128, 128, 128, 128, 32}};
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t1);
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t2);
}

}  // namespace versus
