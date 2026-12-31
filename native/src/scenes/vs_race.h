#pragma once
// The race of VS BATTLE (native/docs/scenes/vs_battle.md 6): two players on one course, player 1 in the upper half of the picture, player 2 in the
// lower one. Every half is the picture of a one-player race cut to its middle, so each player has a course renderer and a pair of cars of their own.
#include <array>
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>

#include "game/battle.h"
#include "game/ca_points.h"
#include "game/corner_arrows.h"
#include "game/drive_input.h"
#include "game/driver_view.h"
#include "game/race_pause.h"
#include "game/race_skid.h"
#include "game/race_smoke.h"
#include "game/race_vibration.h"
#include "game/replay_camera.h"
#include "scenes/battle_hud.h"
#include "scenes/garage3d.h"
#include "scenes/home_art.h"
#include "scenes/mode_select_art.h"
#include "scenes/race_course.h"
#include "scenes/race_hud.h"
#include "scenes/scene.h"

namespace versus {

// One of the two cars as chosen on the pages before.
struct RaceCar {
    std::vector<uint8_t> record;   // 0xD8 bytes
    uint32_t car_id = 0;
    bool automatic = true;
};

struct RaceRequest {
    game::CourseSelect sel;
    int list = 0;          // the course in the order of the menus
    int mode = 0;          // Rules::kSpeed, kCa, kSp
    bool collide = true;
    std::array<RaceCar, 2> cars;
    // Over the network (native/docs/netplay.md): this PC shows only the car of player `local`, on the whole picture. Everything that
    // the race depends on comes from here and not from the save, so that both PCs run the same race.
    int local = -1;        // -1 = two players at this PC
    std::array<game::DriveSetup, 2> setups;
};

class VersusRace : public Scene {
public:
    VersusRace(bool log, const IFileSource& game, home::HomeArt& kit) : log_(log), game_(&game), kit_(&kit) {}
    bool load(Renderer& r, std::string& err) override;
    void unload(Renderer& r) override;
    void start(int64_t first_label, const RaceRequest& rq, const saveio::SaveData& save);   // a new race
    void close();                       // everything of the race goes
    void tick() override;
    void draw(SpriteBatch& batch) override { (void)batch; }
    using Scene::draw_gs;
    void draw_gs(GsBatch& gs, uint64_t frame);
    void set_clock(uint64_t t) { clock_ = t; }
    bool again() const { return result_.item() == 1; }   // RETRY
    int64_t exit_label() const { return exit_; }   // -1 = the race goes on
    uint8_t vibration() const override { return vibration_[0]; }
    uint8_t vibration2() const override { return vibration_[1]; }
    uint8_t local_vibration() const { return rq_.local < 0 ? uint8_t{0} : vibration_[rq_.local]; }
    bool failed() const { return failed_; }   // the race could not be loaded
    // Over the network (native/docs/netplay.md): in every tick net_recall(), then net_tick() for the ticks whose pads are known from both players,
    // then net_show() with the ticks after those up to now, for which the pad of the other player is a guess. The race goes on from the former.
    void net_recall();
    void net_tick(const PadFrame pads[2]);
    void net_show(const std::vector<std::array<PadFrame, 2>>& ahead);
    uint32_t state_hash() const;              // of all that decides how the race goes on

private:
    struct Player {
        game::RaceSmoke smoke;
        game::RaceFlame flame;
        game::RaceSkidMarks skids;
        game::CornerArrows arrows;
        game::WrongWay wrong_way;
        game::RaceVibration vibration;
        game::DriveSetup setup;
        game::DriverView view;
        garage::Garage3D::CarLamps lamps;
        game::CaView ca;
        double tach_deg = -114.0;
        bool up_prev = false, down_prev = false, hold_prev = false;
        float brake = 0.0f;
    };
    // What a half shows of one tick.
    struct Half {
        game::CarPhysicsState st;
        game::ViewState view;
        garage::Garage3D::CarLamps lamps;
        std::vector<game::SmokeParticle> smoke;
        game::RaceFlame::Particles flame;
        std::array<game::CornerArrow, 2> arrows;
        double tach_deg = 0.0;
        int wrong_way = -1;
        int points = 0, section = 0;
        double sp = 1.0;
        float dist = 0.0f;
    };
    struct Snap {
        int64_t tick = 0, n = 0;
        std::array<Half, 2> half;
        game::PauseView pause;
        race::BattleResult result;
        bool dark = false;     // after RETIRE
        int64_t clock_ticks = 0;
        int64_t end = -1;      // ticks since the end of the race
        race::HudState hud;    // over the network: the dials of a one-player race
        race::BattleHudState bhud;
        game::ReplayShot shot;     // replay: the camera at the road
        int subject = 0;           // and the car that it follows
    };
    bool drawn(int i) const { return replay_ || rq_.local < 0 || rq_.local == i; }
    bool split() const { return rq_.local < 0 && !replay_; }
    void begin(int64_t first_label);
    void start_replay(int64_t first_label);
    void end_replay();
    void step_replay_camera(int64_t n);
    PadFrame both_pads() const;
    int ear() const { return rq_.local < 0 ? 0 : rq_.local; }   // whose car is heard
    void step_local_hud();
    void draw_local(const Snap& s, GsBatch& gs, int64_t display_tick);
    void add_cars(int i, const Snap& s, GsBatch& gs, int64_t display_tick);
    game::CarInput input_of(int i, const PadFrame& in);
    void run();                         // one tick of the race and its menus, at label_
    void step(int64_t n);
    void simulate(int64_t n, const PadFrame pads[2], bool guess);   // all that decides how the race goes on
    void present(int64_t n);            // picture, dials, sound and vibration of the state after simulate()
    void step_effects(int i, int64_t n);
    void push(int64_t n);
    void done(int64_t n);
    const Snap* snap_at(int64_t tick) const;
    void draw_half(int i, const Snap& s, GsBatch& gs, int64_t display_tick);
    void draw_hud(const Snap& s, std::vector<GsDraw>& out) const;
    void draw_top(const Snap& s, std::vector<GsDraw>& out) const;
    void draw_countdown(int64_t n, std::vector<GsDraw>& out) const;
    void draw_arrows(int i, const Half& h, std::vector<GsDraw>& out) const;
    void play(home::HomeArt::Ctx& cx, uint32_t pkid, int seq, int64_t c) const;
    void emit(const std::vector<GsDraw>& list, GsBatch& gs) const;

    bool log_;
    uint64_t clock_ = 0;
    const IFileSource* game_;
    home::HomeArt* kit_;
    Renderer* r_ = nullptr;
    GpuTexture fb_, view_, out_;       // view_: the whole picture of one player
    std::map<int, modesel::MotionSeq> seqs_;
    GpuTexture dial_[2];               // rev counters of the two cars
    GpuTexture name_;                  // of the course
    RaceRequest rq_;
    race::RaceCourse course_[2];
    garage::Garage3D own_[2], other_[2];
    bool cars_ok_ = false, ready_ = false;
    game::CourseCollision col_;
    game::Battle battle_;
    Player player_[2];
    race::RaceHud hud_;                // only for the menu of the START button
    game::RacePause pause_;
    race::BattleHud battle_hud_;       // only for the result page
    race::BattleHudState page_;
    race::HudState local_hud_;
    race::BattleHudState local_bhud_;
    race::BattleResult result_;
    bool vibrate_ = true;
    uint8_t vibration_[2] = {0, 0};
    std::deque<Snap> hist_;
    int64_t first_ = 0, held_ = 0, exit_ = -1, end_ = -1;
    int64_t label_ = 0;      // of the tick; over the network the race counts its own
    struct Step {            // the last simulate()
        PadFrame pad[2];
        game::CarInput in[2];
        bool go = false, ended = false, hold[2] = {};
    } last_;
    struct Kept {            // the race as it is known, while a guess is shown
        bool on = false;
        game::Battle battle;
        bool prev[2][3] = {};
    } kept_;
    int64_t known_n_ = 0;
    int64_t guessed_n_ = -1;            // the newest tick shown, and where the other car was in it
    std::array<float, 3> guessed_at_{};
    float off_max_ = 0.0f;              // how far the guess was off (for the log)
    int touches_ = 0, off_count_[3] = {};             // over 5 cm, 20 cm, 1 m
    bool to_present_ = false, camera_reset_ = false, heard_ = false;
    bool stepped_ = false;   // a step of this race was run
    bool retired_ = false;
    bool failed_ = false;

    // REPLAY of the popup (native/docs/scenes/vs_battle.md): the race once more from the recorded controls, as one whole picture.
    saveio::SaveData save_;
    std::array<std::vector<game::CarInput>, 2> record_;
    bool replay_ = false;
    bool over_ = false;                // back from a replay: only the popup is left
    size_t replay_at_ = 0;
    int64_t goal_ = -1;          // of the replay: frames since the end of the race
    int subject_ = 0;
    game::CourseInfo course_info_;
    game::ReplayCamera camera_;
    game::ReplayPick pick_;
    bool picked_ = false;
    struct Place { float pos[3] = {}, rot[9] = {}; } before_[2];
    race::BattleResult kept_result_;
    race::BattleHudState kept_page_;
};

}  // namespace versus
