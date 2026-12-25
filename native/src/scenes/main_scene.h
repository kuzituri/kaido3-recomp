#pragma once
// Main flow of the run: boot screens (frames 0-991 in BootScene; the boot scene draws nothing from
// frame 824 on) and the opening movie from frame 960 (MovieScene). Frame numbers are global.
//
// With --enable-mode-select (FlowOptions::enabled) the attract movies can be skipped: Start, Cross or Circle
// starts the skip (native/docs/scenes/mode_select.md section 2), a black fade-out over the movie, and then the
// ModeSelectScene. The flow is one state machine, all offsets are the constants in mode_select_scene.h.
#include <cstdint>
#include <memory>

#include "render/sprite_batch.h"
#include "scenes/boot_scene.h"
#include "scenes/garage_scene.h"
#include "scenes/home_scene.h"
#include "scenes/mode_select_scene.h"
#include "scenes/movie_scene.h"
#include "scenes/option_scene.h"
#include "scenes/scene.h"
#include "scenes/theater_scene.h"

using modesel::ModeSelectScene;

struct FlowOptions {
    bool enabled = false;     // --enable-mode-select: the skip path and the ModeSelectScene are live
    bool log_events = false;  // --log-scene: print the flow and select-screen events with their ticks
    std::string memcard;      // --memcard DIR: root of the memory card for the HOME save (read-only)
    std::string game_dir;     // folder of the game data (empty for an ISO): default save locations
    int input_vsync_offset = 16;  // tick + offset = oracle vsync equivalent
    std::string log_phys;         // --log-phys FILE
    int dev_car = -2;             // --dev-car N: index of the current car (-2 = the car of the save)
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
    void report() const override { movie_.report(); }

private:
    // kMovie: the attract movies play. kSkipFade: black fades in over the still running movie.
    // kBlack: screen black, waiting for the constructor. kSelect: the ModeSelectScene runs.
    // kHome: the HOME screen (entered from the CONQUEST sub menu after CONTINUE, native/docs/scenes/home.md).
    // kTheater: KAIDO THEATER, entered from HOME.
    // kOption: OPTION, entered from HOME.
    // kGarage: GARAGE placeholder (black, home.md 10.7): entered from HOME at OK label + 53, after the OK-fade.
    enum class Phase { kMovie, kSkipFade, kBlack, kSelect, kHome, kGarage, kTheater, kOption };

    int home_song() const;    // music of HOME and GARAGE
    void jump(int frame);        // the timeline of the boot screens and films goes on at this frame
    void leave(Phase to, uint64_t t);   // another screen takes the input at tick t
    void flow_tick(uint64_t t);  // t = global tick index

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
    bool option_from_select_ = false;   // where OPTION was opened from (true = mode select, false = HOME)
    std::shared_ptr<saveio::SaveData> save_;
    std::unique_ptr<ModeSelectScene> select_;
    std::unique_ptr<home::HomeScene> home_;
    std::unique_ptr<garage::GarageScene> garage_;
    std::unique_ptr<theater::TheaterScene> theater_;
    std::unique_ptr<option::OptionScene> option_;
    GpuTexture white_;        // 1x1 white texture for the black fade quad (flow enabled only)
};
