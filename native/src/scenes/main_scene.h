#pragma once
// Main flow of the run: boot screens (frames 0-991 in BootScene; the boot scene draws nothing from
// frame 824 on) and the opening movie from frame 960 (MovieScene). Frame numbers are global.
//
// With --enable-mode-select (FlowOptions::enabled) the attract movies can be skipped: Start, Cross or Circle
// starts the skip (native/docs/scenes/mode_select.md section 2), a black fade-out over the movie, and then the
// ModeSelectScene. The flow is one state machine, all offsets are the constants in mode_select_scene.h.
#include <cstdint>
#include <memory>

#include "net/versus_link.h"
#include "render/sprite_batch.h"
#include "scenes/boot_scene.h"
#include "scenes/film_player.h"
#include "scenes/garage_scene.h"
#include "scenes/home_scene.h"
#include "scenes/mode_select_scene.h"
#include "scenes/net_panel.h"
#include "scenes/vs_scene.h"
#include "scenes/vs_race.h"
#include "scenes/movie_scene.h"
#include "scenes/name_entry.h"
#include "scenes/option_scene.h"
#include "scenes/scene.h"
#include "scenes/record_scene.h"
#include "scenes/replay_theater_scene.h"
#include "scenes/theater_scene.h"

using modesel::ModeSelectScene;

struct FlowOptions {
    bool enabled = false;     // --enable-mode-select: the skip path and the ModeSelectScene are live
    bool log_events = false;  // --log-scene: print the flow and select-screen events with their ticks
    std::string memcard;      // --memcard DIR: root of the memory card (read-only unless memcard_write)
    bool memcard_write = false; // --memcard-write: allow saving to the folder given with --memcard
    std::string game_dir;     // folder of the game data (empty for an ISO): default save locations
    int input_vsync_offset = 16;  // tick + offset = oracle vsync equivalent
    std::string log_phys;         // --log-phys FILE
    int dev_car = -2;             // --dev-car N: index of the current car (-2 = the car of the save)
    int dev_battle = -1;          // --dev-battle RIVAL_ID: skip menus and start battle directly
    bool fixed_step = false;      // --fixed-step: seed day-advance RNG from label counter instead of wall clock
};

class MainScene : public Scene {
public:
    MainScene(const IFileSource& game, FlowOptions flow) : boot_(game), movie_(game), flow_(flow), game_(&game) {}

    bool load(Renderer& r, std::string& err) override;
    void unload(Renderer& r) override;
    void tick() override;
    void draw(SpriteBatch& batch) override;
    void draw_gs(GsBatch& gs) override;
    bool movie(MoviePass& out) const override;
    uint8_t vibration() const override;
    uint8_t vibration2() const override;
    void report() const override { movie_.report(); }
    void set_link(net::VersusLink* link) { link_ = link; }   // VS BATTLE over the network (native/docs/netplay.md)
    void net_key() { net_key_ = true; }      // F8: the window of the network play, as START in the mode select

private:
    // kMovie: the attract movies play. kSkipFade: black fades in over the still running movie.
    // kBlack: screen black, waiting for the constructor. kSelect: the ModeSelectScene runs.
    // kHome: the HOME screen (entered from the CONQUEST sub menu after CONTINUE, native/docs/scenes/home.md).
    // kTheater: KAIDO THEATER, entered from HOME.
    // kOption: OPTION, entered from HOME.
    // kGarage: GARAGE placeholder (black, home.md 10.7): entered from HOME at OK label + 53, after the OK-fade.
    // kNameEntry: NEW GAME / ADVANCE NEW GAME name entry screen (screen 0x00).
    // kNewGameFilm: 02_CNQOP.PSS after YES on name entry; kNewGameBlack: black wait before day HOME.
    // kDayShop: day HOME SHOP menu (0x27) and NEW CAR DEALER (0x14), hosted by GarageScene.
    // kNetWait: VS BATTLE over the network, the own car is chosen and the other player is not ready yet.
    // kGoPass: night HOME GO PASS (0x0B) and parking area (0x09), hosted by GarageScene.
    // kSponsorCourse / kSponsorRace: TIE-UP SPONSOR COURSE DATA and test race, hosted by GarageScene.
    enum class Phase { kMovie, kSkipFade, kBlack, kSelect, kHome, kGarage, kDayShop, kGoPass, kSponsorCourse, kSponsorRace, kTheater, kRivalBattle, kReplays, kReplay, kOption, kRecord, kRecordCars, kRecordRace, kTour, kVersus, kVersusCars, kVersusRace, kNetWait, kNameEntry, kNewGameFilm, kNewGameBlack };

    int home_song() const;    // music of HOME and GARAGE
    void jump(int frame);        // the timeline of the boot screens and films goes on at this frame
    void leave(Phase to, uint64_t t);   // another screen takes the input at tick t
    void reopen_replays(uint64_t t);
    void flow_tick(uint64_t t);  // t = global tick index
    void open_new_game_film(int64_t L);
    void new_game_film_tick(int64_t L);
    int new_game_film_black() const;

    BootScene boot_;
    MovieScene movie_;
    FlowOptions flow_;
    const IFileSource* game_;
    uint64_t ticks_ = 0;     // logic ticks run so far (tick index of the current one = ticks_ - 1)
    Phase phase_ = Phase::kMovie;
    // The screen that was left is drawn kDisplayLag ticks longer: its last fade steps.
    Phase left_ = Phase::kMovie;
    uint64_t left_tick_ = 0;
    bool skip_seen_ = false;  // the game's skip flag: once set, further presses do nothing
    uint64_t skip_tick_ = 0;  // P, the skip tick
    bool skip_title_ = false; // the skip was pressed on the title (01_TITLE), not on 00_OP
    bool option_from_tour_ = false;
    bool option_from_record_ = false;   // OPTION or the save screen was opened from RECORD CHALLENGE
    bool option_from_select_ = false;   // where OPTION was opened from (true = mode select, false = HOME)
    bool select_reached_ = false;       // play-time counter sys+0x21E24 runs once mode select has been reached
    std::shared_ptr<saveio::SaveData> save_;
    std::unique_ptr<ModeSelectScene> select_;
    std::unique_ptr<home::HomeScene> home_;
    std::unique_ptr<garage::GarageScene> garage_;
    std::unique_ptr<theater::TheaterScene> theater_;
    std::unique_ptr<theater::ReplayTheaterScene> replays_;
    std::unique_ptr<option::OptionScene> option_;
    std::unique_ptr<record::RecordScene> record_;
    std::unique_ptr<versus::VersusScene> versus_;
    std::unique_ptr<versus::VersusRace> versus_race_;
    std::array<garage::GarageScene::RecordCar, 2> versus_cars_;
    std::array<int, 2> versus_sources_{};
    void start_versus_race(int64_t first_label);
    void start_net_race(int64_t first_label);
    void net_tick(uint64_t t);
    net::CarChoice own_net_car(int who) const;
    net::VersusLink* link_ = nullptr;
    versus::NetPanel net_panel_;
    bool net_key_ = false;
    GpuTexture net_out_;
    bool net_on_ = false;     // VS BATTLE was entered with a connection
    net::RaceChoice net_race_;
    std::array<net::CarChoice, 2> net_cars_;
    std::unique_ptr<nameentry::NameEntryScene> name_entry_;
    garage::FilmPlayer ng_film_;
    Renderer* renderer_ = nullptr;
    int64_t ng_home_label_ = -1;
    GpuTexture white_;        // 1x1 white texture for the black fade quad (flow enabled only)
};
