#pragma once
// GARAGE screen (screen 0x0A) as a Scene: entered from HOME at the OK-fade end (home.md 10.7, OK label + 53), left by
// CANCEL to HOME (garage.md 11.6). The timeline is garage_state.h, the 2D art is garage_art.h (HOME kit + 19500 / 19501).
// The 3D car is NOT here: draw_3d_target() is the hook for the 3D task (called after the backdrop, under the 2D UI).
#include <deque>
#include <cstdint>
#include <future>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "formats/save_data.h"
#include "formats/toc.h"
#include "game/record_times.h"
#include "game/record_tour.h"
#include "game/battle.h"
#include "game/car_physics.h"
#include "game/category.h"
#include "game/gymkhana.h"
#include "game/dealer.h"
#include "game/dress_up.h"
#include "game/drive_input.h"
#include "game/driver_view.h"
#include "game/course_collision.h"
#include "game/race_pause.h"
#include "game/race_skid.h"
#include "game/race_vibration.h"
#include "render/gs_batch.h"
#include "render/renderer.h"
#include "scenes/car_select_state.h"
#include "scenes/day_shop_state.h"
#include "scenes/body_color_state.h"
#include "scenes/sticker_tune_state.h"
#include "scenes/dress_up_state.h"
#include "scenes/sheet_preview.h"
#include "scenes/parts_shop_state.h"
#include "scenes/tuning_dealer_state.h"
#include "scenes/used_dealer_state.h"
#include "scenes/course_preview.h"
#include "scenes/film_player.h"
#include "scenes/garage3d.h"
#include "scenes/garage_art.h"
#include "scenes/garage_state.h"
#include "scenes/prize_model.h"
#include "scenes/course_map.h"
#include "scenes/race_course.h"
#include "scenes/race_hud.h"
#include "scenes/battle_hud.h"
#include "scenes/parts_preview.h"
#include "scenes/parts_state.h"
#include "scenes/parking_art.h"
#include "scenes/battle_notice.h"
#include "scenes/category_art.h"
#include "scenes/category_state.h"
#include "scenes/parking_state.h"
#include "scenes/practice.h"
#include "scenes/doll_state.h"
#include "scenes/plate_state.h"
#include "scenes/rom_state.h"
#include "scenes/scene.h"
#include "scenes/replay_save.h"
#include "scenes/setting_state.h"
#include "scenes/test_run_state.h"
#include "scenes/tour_art.h"
#include "scenes/tour_end.h"
#include "scenes/tour_state.h"
#include "scenes/tune_up_state.h"

namespace garage {

class GarageScene : public Scene {
public:
    GarageScene(bool log_events, const IFileSource& game, std::shared_ptr<saveio::SaveData> save, int input_vsync_offset = 16,
                std::string log_phys_path = {})
        : log_(log_events),
          game_(&game),
          save_(std::move(save)),
          input_vsync_offset_(input_vsync_offset),
          log_phys_path_(std::move(log_phys_path)) {}
    void set_card(std::string memcard, bool write, std::string game_dir) {   // where REPLAY SAVE writes (saveio::save_root)
        memcard_ = std::move(memcard);
        memcard_write_ = write;
        game_dir_ = std::move(game_dir);
    }
    bool load(Renderer& r, std::string& err) override;
    void unload(Renderer& r) override;
    void tick() override;  // input: LEFT / RIGHT / CANCEL (UP, DOWN, OK are no-ops for now)
    void draw(SpriteBatch& batch) override { (void)batch; }  // the picture is drawn by draw_gs(gs, frame)
    uint8_t vibration() const override { return vibration_; }
    void draw_gs(GsBatch& gs) override { (void)gs; }

    // Clock of the tick being run (the input clock: the pad tick). Called before tick().
    void set_clock(uint64_t t) { clock_ = t; }
    bool rival_waits() const { return save_->usable() && art_.info().rivals().rival_waits(*save_); }   // for the music of HOME

    // First GARAGE draw label E (HOME OK label + 53, or HOME's next_label()). Starts the timeline with the cursor
    // on item 0 (coming from HOME, garage.md 11.2).
    void start(int64_t enter_label);
    // Development shortcut (--dev-battle RIVAL_ID): start a battle directly without menus.
    void start_dev_battle(int rival_id, int64_t first_label);
    bool start_tape(const replayio::Race& tape, int64_t first_label);   // REPLAY THEATER: plays a file; false = it cannot be played
    bool tape_left() const { return tape_left_; }                       // END REPLAY was chosen and the last fade is over
    void close_tape();                                                  // puts the save back; called by the owner after tape_left()
    // TIE-UP SPONSOR: COURSE DATA for rival id, and the test race (borrowing the sponsor's car).
    void start_sponsor_course(int64_t first_label, int rival_id);
    int64_t sponsor_course_exit_label() const { return sponsor_course_exit_; }
    void start_sponsor_race(int64_t first_label, int rival_id, int car_id, bool shift_assist);
    int64_t sponsor_race_exit_label() const { return sponsor_race_exit_; }
    void start_rival_battle(int64_t first_label);   // KAIDO THEATER: the list of the rivals (rival_battle.md)
    void leave_rival_battle() { update_car(theater_exit_, true); theater_on_ = false; theater_exit_ = -1; }
    int64_t rival_battle_exit() const { return theater_exit_; }   // first label of the menu of the theater, or -1
    // RECORD CHALLENGE: the choice of the car (record_challenge.md 5).
    struct RecordCar {
        bool chosen = false, assist = false;
        int model = -1, maker = 0, drive = 0;
        std::array<uint8_t, game::kCarRecSize> rec{};
    };
    // RECORD TOUR (record_tour.md): a new tour, or on with that of the save at `item` of the menu.
    void start_tour(int64_t first_label, bool resume, int item = 0);
    int64_t tour_exit() const { return !tour_on_ ? -1 : tour_ending_on_ ? tour_ending_.exit_label() : tour_.exit_label(); }
    tour::Tour::Goal tour_goal() const { return tour_ending_on_ ? tour::Tour::Goal::kSelect : tour_.goal; }
    bool tour_ended() const { return tour_ending_on_; }   // all stages are run
    void leave_tour(int64_t L);
    void start_record_cars(int64_t first_label, int category, bool exchange = false, int versus = 0, int kind = 0);   // versus: the player (1, 2) of VS BATTLE
    int64_t record_cars_exit() const { return record_cars_on_ ? day_shop_.exit_label() : -1; }
    RecordCar leave_record_cars(int64_t L);
    // RECORD CHALLENGE, TIME ATTACK: the race itself (record_challenge.md 7).
    struct RecordRace {
        int course = 0, dir = 0, weather = 0, night = 0;   // icons of the pages
        int64_t best_ms = -1;
        std::vector<int64_t> best_parts;   // LOSS TIME, then the sections of the record; empty = none
        int category = 0;
        RecordCar car;
        int ghost = 2;   // 0 a saved run, 1 the last run, 2 none
        int kind = 0;    // 0 TIME ATTACK, 1 CA ATTACK
    };
    void start_record_race(int64_t first_label, const RecordRace& race);
    void set_record_result();   // what the result page shows
    game::RecordRun record_run() const;
    void store_record();        // the finished run goes into the save, in memory only
    void set_saved_ghost(const replayio::Race& run) { saved_ghost_ = run; }   // for RecordRace::ghost = 0
    std::array<int, 4> last_race() const { return last_race_; }   // course, direction, weather and night of last_run_, -1 = none
    int64_t record_race_exit() const { return record_race_exit_; }
    int sponsor_result_kind() const { return sponsor_result_kind_; }
    int sponsor_result_sponsor() const { return sponsor_result_sponsor_; }
    // Night HOME -> GO PASS (screen 0x0B) and parking area (screen 0x09).
    void start_go_pass(int64_t first_label);
    bool go_pass_on() const { return go_pass_on_ || parking_on_ || practice_on_ || category_on_; }
    int64_t go_pass_exit_label() const {
        if (film_home_at_ >= 0) return film_home_at_;
        return (go_pass_on_ && !go_pass_.fade_to_category && !go_pass_.fade_to_parking && !go_pass_.fade_to_practice && !go_pass_.fade_to_film) ? go_pass_.fade_exit_label() : -1;
    }
    bool consume_film_home() {
        const bool yes = film_home_at_ >= 0;
        film_home_at_ = -1;
        return yes;
    }
    bool film_active() const { return film_.active(); }
    int film_black(int64_t shown) const { return film_.black(shown); }
    bool film_movie(MoviePass& out, int64_t shown) const { return film_.movie(out, shown); }
    // Day HOME SHOP menu (screen 0x27) and NEW CAR DEALER (screen 0x14), hosted using GarageScene's 3D layer & plate editor.
    void start_day_shop(int64_t first_label);
    bool day_shop_on() const { return day_shop_on_ || used_dealer_on_ || tuning_dealer_on_ || parts_shop_on_ || dress_up_on_ || body_color_on_ || sticker_tune_on_; }
    int64_t day_shop_exit_label() const {
        if (used_dealer_on_) return used_dealer_.exit_to_home_first_car() ? used_dealer_.exit_label() : -1;
        if (tuning_dealer_on_) return tuning_dealer_.exit_to_home_first_car() ? tuning_dealer_.exit_label() : -1;
        return day_shop_.exit_label();
    }
    bool day_shop_first_car() const {
        if (used_dealer_on_) return used_dealer_.exit_to_home_first_car();
        if (tuning_dealer_on_) return tuning_dealer_.exit_to_home_first_car();
        return day_shop_.exit_to_home_first_car();
    }
    // Label at which HOME is rebuilt after CANCEL, or -1 while no CANCEL is pending (garage.md 11.6).
    int64_t exit_label() const { return tl_.exit_label(); }
    bool started() const { return started_; }
    // The car in use (SaveData::current_index()); PLAYER'S CAR changes it in memory only, like the original.
    // The save with the options of the pause menu of a race, for HOME.
    const saveio::SaveData& save() const { return *save_; }
    // GS draws of the frame `frame`: shows the label frame - kDisplayLag + kLabelOfTick (the select screen's clock).
    void draw_gs(GsBatch& gs, uint64_t frame);

    // Development pin (--dev-garage3d): shows one fixed state of the scene. `label_after_enter` = draw label of the frame
    // relative to the first draw label, `turntable_n` = vsyncs since the turntable reset (the oracle's V2160 state is 30),
    // `stages` = Garage3DStage mask, `ui` = draw the 2D UI. Nothing else changes: it is the production draw path.
    struct DevPin {
        bool on = false;
        int64_t label_after_enter = 66;   // oracle tag L2160 with E = L2094 (garage_render 11.2)
        int turntable_n = 30;
        unsigned stages = kStageAll;
        bool ui = true;
    };
    void set_dev_pin(const DevPin& p) { pin_ = p; }
    Garage3D& layer3d() { return g3d_; }

private:
    // garage_render 11.2 (first entry; c = L - ctor_L, E = ctor_L + 1): turntable reset at c = 37, first 3D draws at c = 26
    // (mirror + env layers one later), veil start at c = 39. Re-entry differs (35 / 25 / 38): the 3D start is event driven
    // (the car is read), so a normal run has all three kFirst3dAfterEnter labels earlier.
    // TODO(garage_render 11): re-entry constants.
    static constexpr int kTurntableResetAfterEnter = 36;   // c = 37 -> L = E + 36
    static constexpr int kFirst3dAfterEnter = 25;          // c = 26 -> L = E + 25
    static constexpr int kVeilStartAfterEnter = 38;        // c = 39 -> L = E + 38
    static constexpr int kVeilLen = 20;
    int64_t entry_3d() const { return enter_ - kFirst3dAfterEnter + load_waits::frames(kFirst3dAfterEnter); }   // the three times count from here
    double turntable_yaw(int64_t L) const;
    // PLAYER'S CAR (screen 0x19, car_select.md): input while it is open.
    void tick_car_select(int64_t L, const PadFrame& in);
    int64_t turntable_start() const { return turntable_from_ >= 0 ? turntable_from_ : entry_3d() + kTurntableResetAfterEnter; }
    void open_car_pages(int64_t L, bool state_car);
    void tick_car_pages(int64_t L, const PadFrame& in);
    enum class DealerPagesHost { kNone, kDayShop, kUsed, kTuning };
    void open_dealer_pages(int64_t L, DealerPagesHost host, bool state_car, int owned_index, const uint8_t* record = nullptr);
    void tick_dealer_pages(int64_t L, const PadFrame& in);
    void open_demo(int64_t L, DealerPagesHost host);
    void tick_demo(int64_t L, const PadFrame& in);
    void keep_dealer(int64_t L, DealerPagesHost host);
    int64_t dealer_pages_from_ = 0;                       // black from this label on
    void open_test_run(int64_t L);
    DealerPagesHost demo_host_ = DealerPagesHost::kNone;   // the dealer DEMONSTRATION MODEL was opened from
    int demo_index_ = 0;                                  // the current car, chosen again afterwards
    // The turntable after a screen without it, seen from label `first` on. As after a car change the ring turns while the car is read;
    // with `reload` = false it is still in memory.
    void bring_back_car(int64_t first, int index, bool reload);
    // The information screens (info_screens.h): input while one is open.
    void tick_info(int64_t L, const PadFrame& in);
    // Puts owned car `index` on the turntable: the car on show is gone from label `from` on, the ring turns until the new one is read.
    void show_car(int index, int64_t from);   // kRivalCar + n = the car of rival n (RIVAL INFO)
    static constexpr int kRivalCar = 1000;
    saveio::SaveData save_with_car(int index) const;
    // The part of show_car() that needs the GPU, called for every drawn label. finish = wait for the car now.
    void update_car(int64_t L, bool finish = false);
    // TUNE UP (screen 0x2C, tune_up.md): input while it is open. CANCEL returns to GARAGE (cursor on TUNE UP).
    void tick_tune_up(int64_t L, const PadFrame& in);
    // TEST RUN (screen 0x2A, tune_up.md 9): input while it is on screen (fades refuse input).
    void tick_test_run(int64_t L, const PadFrame& in);
    // GO PASS (0x0B), parking area (0x09) and PRACTICE (0x1A).
    void tick_go_pass(int64_t L, const PadFrame& in);
    void tick_parking(int64_t L, const PadFrame& in);
    void tick_practice(int64_t L, const PadFrame& in);
    void tick_category(int64_t L, const PadFrame& in);
    void open_course_data(int64_t L);
    void open_course_data_rival(int64_t first, int rival_id, int course);
    void open_course_data_practice(int64_t L);
    void open_course_data_category(int64_t L);
    void tick_course_data(int64_t L, const PadFrame& in);
    void borrow_car(const uint8_t* record, bool clear_headlight_glow);
    void restore_car();
    void start_practice(int course, int start, int goal, int kind, int assist);
    void start_category_race(const game::CategoryEvent& ev, int assist);
    void draw_go_pass(int64_t L, GsBatch& gs);
    void draw_parking(int64_t L, GsBatch& gs);
    void open_parking_after_battle(int64_t first);
    void begin_notice_page();
    void tick_notice(int64_t L, const PadFrame& in);
    void draw_notice(int64_t L, GsBatch& gs);
    void draw_practice(int64_t L, GsBatch& gs);
    void draw_category_page(int64_t L, GsBatch& gs);
    // SETTING (screen 0x26, setting.md): input while it is open.
    void tick_setting(int64_t L, const PadFrame& in);
    // ROM SETTING (screen 0x25, rom_setting.md): input while it is open.
    void tick_rom(int64_t L, const PadFrame& in);
    // PARTS LIBRARY (screen 0x17, parts_library.md): input while it is open.
    void tick_parts(int64_t L, const PadFrame& in);
    // DOLL (screen 0x05, garage_doll.md): input while it is open.
    void tick_doll(int64_t L, const PadFrame& in);
    // NUMBER PLATE (screen 0x15, number_plate.md): input while it is open.
    void tick_plate(int64_t L, const PadFrame& in);
    // Day HOME SHOP (0x27), NEW CAR DEALER (0x14), USED CAR DEALER (0x2E), and TUNING CAR DEALER (0x2D).
    void tick_day_shop(int64_t L, const PadFrame& in);
    void draw_day_shop(int64_t L, GsBatch& gs);
    void tick_used_dealer(int64_t L, const PadFrame& in);
    void draw_used_dealer(int64_t L, GsBatch& gs);
    void tick_tuning_dealer(int64_t L, const PadFrame& in);
    void draw_tuning_dealer(int64_t L, GsBatch& gs);
    void tick_parts_shop(int64_t L, const PadFrame& in);
    void draw_parts_shop(int64_t L, GsBatch& gs);
    void tick_dress_up(int64_t L, const PadFrame& in);
    void draw_dress_up(int64_t L, GsBatch& gs);
    void tick_body_color(int64_t L, const PadFrame& in);
    void draw_body_color(int64_t L, GsBatch& gs);
    void repaint_body_color(const bodycolor::BodyColor& v);
    void tick_sticker_tune(int64_t L, const PadFrame& in);
    void draw_sticker_tune(int64_t L, GsBatch& gs);
    void load_menu_car(int64_t L);
    void load_dealer_car(int64_t L, bool owned, bool silent, int64_t min_wait);
    void load_used_car(int64_t L, bool owned, int owned_index, const std::array<uint8_t, game::kCarRecSize>* record,
                       int64_t min_wait, bool silent = false);
    void update_dealer_car(int64_t L);
    void reflect_room(bool shop);
    void use_reflection(int room);   // the picture the car reflects: of the shops, or of GARAGE by day / night
    void restore_dealer_special();
    uint32_t garage_mask() const;
    // Loads the race that was asked for; its first draw label is `first`.
    void start_race(int64_t L, int64_t first);
    // One tick of a race: the menu of the START button, the car, and the way out by RETIRE (race_pause.md).
    void tick_race(int64_t L, const PadFrame& in);
    void step_race(int64_t n, const PadFrame& in);
    void tick_pause(const PadFrame& in);
    void leave_race(int64_t L);
    void start_replay(int64_t L);   // the race once more, driven by the recorded controls (replay.md)
    void end_replay();              // back to the popup of the result
    void drop_replay();
    void retry_practice(int64_t L);
    void close_race();
    void leave_practice(int64_t L);
    void leave_category_race(int64_t L, bool retired);
    void set_category_result(int rnk);
    void finish_battle(bool win, int64_t L);   // hook for post-race writes (CP, records); leaves the race without writing save data
    void film_done(int64_t L);
    void use_options(const game::RacePause::Values& v);   // heard and felt at once
    int course_song() const;                               // music of the course lists

    bool log_;
    const IFileSource* game_;
    std::shared_ptr<saveio::SaveData> save_;
    GarageArt art_;
    GarageTimeline tl_;
    CarSelectTimeline cars_;   // PLAYER'S CAR timeline
    int64_t cars_build_ = -1;  // its first draw label, -1 = not opened since HOME
    bool cars_on_ = false;     // it takes the input
    bool fade_in_ = true;      // GARAGE begins with the fade from black (not after PLAYER'S CAR)
    bool stats_ = false;       // the numbers of the car are there from its first label (not from HOME)
    InfoView info_;            // the information screen opened last
    bool info_on_ = false;     // it takes the input
    bool ring_grown_ = false;  // the ring of RIVAL INFO is there without its entry animation
    bool rival_car_ = false;   // the turntable has the car of a rival
    CarPagesView pages_;       // the page behind PLAYER'S CAR opened last
    bool pages_on_ = false;    // it takes the input
    DealerPagesHost dealer_pages_host_ = DealerPagesHost::kNone;
    bool dealer_pages_on_ = false;
    bool dealer_pages_list_ = false;
    bool dealer_pages_chosen_ = false;
    bool dealer_pages_sorted_ = false;
    bool cars_sorted_ = false; // the car on the turntable may have another number now
    PadRepeat info_pad_;
    // Car change on the turntable: labels from swap_from_ to swap_ready_ have no car (swap_ready_ = -1: still loading).
    static int64_t swap_min_len() { return load_waits::frames(37); }
    static constexpr int64_t kRivalCarRead = 35;    // the same for the car of a rival
    static constexpr int64_t kSettingCarRead = 67;  // the same when SETTING goes back to TUNE UP
    static constexpr int64_t kPartsCarRead = 12;    // the same when PARTS LIBRARY goes back to its sub menu
    static constexpr int64_t kInfoCarRead = 42;     // the same after an information screen, from the first label of GARAGE
    static constexpr int64_t kInfoRingLead = 18;    // the ring turns already under the black screen
    static constexpr int64_t kSwapTurntable = -2;   // turntable reset after swap_ready_
    BuildToc toc_;
    std::future<std::shared_ptr<CarFiles>> car_load_;
    int64_t swap_from_ = -1, swap_ready_ = -1, swap_earliest_ = 0;
    int64_t old_from_ = -1, old_ready_ = -1;   // the change before, drawn until swap_from_
    uint32_t save_generation_ = 0;            // the save that the car on the turntable was read from
    int swap_index_ = -1, load_index_ = -1;   // the car wanted, the car being read
    int64_t turntable_from_ = -1;   // first label of the turntable after a car change, -1 = since the entry
    bool car_ok_ = true;
    TuneUpTimeline tune_;      // TUNE UP timeline (active while tune_on_)
    bool tune_on_ = false;     // OK on TUNE UP was accepted and TUNE UP has not been left by CANCEL
    TestRunTimeline test_;     // TEST RUN timeline (entered by OK on TUNE UP row 4)
    CoursePreview preview_;    // film of the course lists
    bool test_on_ = false;     // TEST RUN is shown or fading (the view of test_ decides what is drawn)
    ParkingArt parking_art_;   // GO PASS (0x0B) and parking area (0x09) 2D art
    Parking3D parking_3d_;     // parking area 3D backdrop and up to 6 rival cars
    GoPassState go_pass_;
    StateLog<GoPassState> go_pass_log_;
    ParkingState parking_;
    StateLog<ParkingState> parking_log_;
    bool notice_on_ = false;   // the pages after a won rival race, before the parking area
    bool notice_to_category_ = false;  // after category race items, return to event page instead of parking
    bool notice_to_gym_ = false;   // to the page of its levels
    BattleNotice notice_;
    StateLog<BattleNotice> notice_log_;
    int notice_course_ = 0, notice_area_ = 0;
    int64_t parking_from_ = 0; // black before this label after a battle
    PracticeArt practice_art_;
    PracticeSeqLens practice_lens_;
    CourseTable practice_table_;
    PracticeState practice_;
    StateLog<PracticeState> practice_log_;
    game::CategoryTable category_table_;
    game::GymkhanaTable gymkhana_table_;
    CategorySeqLens category_lens_;
    CategoryState category_;
    StateLog<CategoryState> category_log_;
    bool go_pass_on_ = false;
    bool parking_on_ = false;
    bool practice_on_ = false;
    bool category_on_ = false;
    bool parking_battle_ = false;
    bool sponsor_course_on_ = false;
    int64_t sponsor_course_exit_ = -1;
    bool sponsor_race_ = false;
    int64_t sponsor_race_exit_ = -1;
    int sponsor_result_kind_ = 1;
    int sponsor_result_sponsor_ = 0;
    int battle_rival_id_ = -1;
    bool battle_shift_assist_ = false;
    uint32_t parking_rng_ = 0;
    int64_t parking_race_load_at_ = -1;
    int64_t practice_load_at_ = -1;
    int64_t category_load_at_ = -1;
    bool record_race_ = false;     // practice_race_ is that of RECORD CHALLENGE
    int64_t record_race_exit_ = -1;
    RecordRace record_request_;
    std::array<int, 4> last_race_{-1, -1, -1, -1};
    replayio::Race saved_ghost_;   // LOAD GHOST DATA
    replayio::Race last_run_;      // the last finished TIME ATTACK: "JUST BEFORE DATA"
    bool practice_race_ = false;   // the race is that of PRACTICE (practice_ holds its request)
    bool category_race_ = false;
    bool category_result_set_ = false;
    bool retired_result_ = false;   // the result page after RETIRE
    game::CategoryEvent category_race_ev_{};
    int category_race_table_ = 0;
    int category_race_index_ = 0;
    int category_race_screen_type_ = 0;
    int category_race_assist_ = 1;
    bool category_race_gym_ = false;
    int category_race_gym_level_ = 0;
    int32_t category_race_sponsor_bonus_ = 0;
    enum class FilmNext { kNone, kGoPassMenu, kStartBattle, kDayHome };
    FilmPlayer film_;
    FilmNext film_next_ = FilmNext::kNone;
    int film_course_ = 0;
    int64_t film_home_at_ = -1;
    int64_t film_black_to_ = -1;   // black until the race after the film is on the screen
    setting::Setting setting_; // SETTING screen (entered by OK on TUNE UP row 0)
    setting::SettingLog setting_log_;
    PadRepeat setting_pad_;
    bool setting_on_ = false;
    int64_t setting_fade_ = -1;
    romset::RomData rom_data_; // ROM SETTING screen (entered by OK on TUNE UP row 1)
    romset::Rom rom_;
    romset::RomLog rom_log_;
    PadRepeat rom_pad_;
    bool rom_on_ = false;
    int64_t rom_fade_ = -1;
    partslib::PartsData parts_data_; // PARTS LIBRARY screen (entered from TUNE UP sub menu)
    partslib::Parts parts_;
    partslib::PartsLog parts_log_;
    partslib::PartsPreview parts_preview_;
    PadRepeat parts_pad_;
    bool parts_on_ = false;
    int64_t parts_fade_ = -1;
    doll::SeqLens doll_lens_;  // DOLL screen (entered by OK on GARAGE item 8)
    doll::Doll doll_;
    doll::DollLog doll_log_;
    PadRepeat doll_pad_;
    bool doll_on_ = false;
    plateedit::SeqLens plate_lens_; // NUMBER PLATE screen (entered by OK on TUNE UP row 3)
    plateedit::PlateEdit plate_;
    plateedit::PlateLog plate_log_;
    PadRepeat plate_pad_;
    bool plate_on_ = false;
    int64_t plate_fade_ = -1;
    dayshop::SeqLens day_shop_lens_;
    dayshop::DayShop day_shop_;
    dayshop::DayShopLog day_shop_log_;
    dayshop::UsedDealer used_dealer_;
    dayshop::UsedDealerLog used_dealer_log_;
    dayshop::TuningDealer tuning_dealer_;
    dayshop::TuningDealerLog tuning_dealer_log_;
    partsshop::SeqLens parts_shop_lens_;
    partsshop::PartsShop parts_shop_;
    partsshop::PartsShopLog parts_shop_log_;
    dressup::SeqLens dress_up_lens_;
    dressup::DressUp dress_up_;
    dressup::DressUpLog dress_up_log_;
    bodycolor::SeqLens body_color_lens_;
    bodycolor::BodyColor body_color_;
    bodycolor::BodyColorLog body_color_log_;
    bool body_color_on_ = false;
    bool body_color_paint_dirty_ = false;
    stickertune::BonusTable sticker_bonus_;
    stickertune::SeqLens sticker_tune_lens_;
    stickertune::StickerTune sticker_tune_;
    stickertune::StickerTuneLog sticker_tune_log_;
    bool sticker_tune_on_ = false;
    float sticker_cam_yaw_ = 0.0f;
    bool sticker_cam_snapped_ = false;
    int64_t sticker_cam_label_ = -1;
    int sticker_tex_written_ = 0;
    sheets::Preview sheet_preview_;
    game::DressUpPresets dress_up_presets_;
    game::DealerData dealer_data_;
    PadRepeat day_shop_pad_;
    bool day_shop_on_ = false;
    bool used_dealer_on_ = false;
    bool tuning_dealer_on_ = false;
    bool parts_shop_on_ = false;
    bool dress_up_on_ = false;
    bool plate_from_used_ = false;
    bool plate_from_tuning_ = false;
    std::array<uint8_t, 0xD8> dealer_saved_special_{};
    bool dealer_saved_special_ok_ = false;
    std::future<std::shared_ptr<CarFiles>> dealer_silent_load_;
    int64_t dealer_car_wait_until_ = -1;
    bool dealer_car_is_owned_ = false;
    int dealer_car_index_ = -1;
    int64_t dealer_turn_from_ = -1;
    int64_t dealer_ring_from_ = -1;
    bool dealer_ring_first_ = false;
    std::vector<uint8_t> versus_car_;     // VS BATTLE: record of the last car loaded; player 2 sees the same car at once
    int64_t dealer_ring_ready_ = -1;
    int64_t tune_build_ = -1;  // first TUNE UP draw label (GARAGE OK label + kTuneBuildAfterOk)
    // TEST RUN -> race: the course layer (scenes/race_course.h) and HUD (scenes/race_hud.h) are loaded at the race request
    // (OK on the popup, T0 = oracle F4067, press label L = 4081) and shown from L + kRaceShowAfterPress (black until
    // oracle F4267 = T0+200, Lr = 4278 = L+197; fade-in linearly over 20 frames F4267..F4287 = T0+200..T0+220; race_start.md 24.1).
    // A normal run loads when the faded screen is black (race_load_at_) and shows the race at the next label.
    static constexpr int64_t kRaceShowAfterPress = 197;   // oracle F4267 (T0+200); the fade-in overlay starts at the same label
    int64_t race_load_at_ = -1;
    static constexpr int64_t kRaceFadeLen = 20;           // oracle F4287 (T0+220)
    Renderer* r_ = nullptr;
    race::RaceCourse course_;
    race::RaceHud race_hud_;
    race::HudState race_hud_state_;
    race::BattleHud battle_hud_;
    race::BattleHudState battle_hud_state_;
    race::BattleResult battle_result_;
    bool battle_hud_ready_ = false;
    Garage3D rival_g3d_;
    bool rival_g3d_ok_ = false;
    garage::Garage3D::CarLamps rival_lamps_;
    int race_weather_ = 0;
    game::CornerArrows arrows_;
    garage::Garage3D::CarLamps lamps_;   // brake = 1 before GO (standstill hold brake)
    // Per-tick snapshots (physics state, HUD state, lamp): frame F shows the snapshot of tick F - kDisplayLag (= oracle trace row
    // F + 11), like every other scene (label = frame - kDisplayLag + kLabelOfTick).
    struct RaceSnap {
        int64_t tick = 0;
        int64_t n = 0;   // race time: ticks since the first label without those of the menu
        game::PauseView pause;
        game::CarPhysicsState st;
        race::HudState hud;
        race::BattleHudState bhud;
        game::CarPhysicsState rival_st;
        garage::Garage3D::CarLamps rival_lamps;
        garage::Garage3D::CarLamps lamps;
        game::RaceFlame::Particles flame;
        game::ViewState view;
        game::RaceLens::Drops lens;
        game::ReplayShot shot;
        std::vector<game::SmokeParticle> smoke;   // tyre smoke / dirt dust particles of this tick (fx3)
    };
    game::DriverView driver_view_;
    game::RaceLens lens_;
    game::RaceSmoke smoke_, rival_smoke_;
    game::RaceFlame flame_;
    game::RaceSkidMarks skids_;
    std::deque<RaceSnap> hist_;
    void push_history(int64_t n);
    void step_smoke();
    const RaceSnap* snap_at(int64_t tick) const;
    game::DriveSetup drive_setup_;
    bool shift_up_edge_prev_ = false, shift_down_edge_prev_ = false;  // shift button edges of the previous tick (one tick late)
    bool shift_hold_prev_ = false;  // either shift button held on the previous tick (AT lock / clutch)
    bool race_ready_ = false;
    bool hud_ready_ = false;
    int64_t race_first_ = -1;
    game::RacePause pause_;
    game::WrongWay wrong_way_;
    bool has_wrong_way_ = false;
    int64_t held_ticks_ = 0;     // ticks of this race that stood still
    int64_t retire_at_ = -1;     // label of RETIRE, -1 = driving
    // After RETIRE the race stands still for this long, then fades out (PCSX2_ref: picture 5823 to 5890, black at 5910).
    static constexpr int64_t kRetireHold = 67, kRetireFade = 20;
    int64_t retire_hold() const { return kRetireHold + (tape_on_ ? 3 : 0); }   // SEEN: REPLAY THEATER 3 frames later
    game::CarPhysics car_phys_;
    game::Battle battle_;
    bool battle_on_ = false;
    // Replay: the controls of every step since the start of the race, and what the result page shows meanwhile kept aside.
    struct KeptRace {
        game::Battle battle;
        race::BattleResult result;
        race::BattleHudState bhud;
        race::HudState hud;
    };
    bool replay_ = false;
    bool again_ = false;              // the way out of the menu is RETRY or AGAIN
    // RIVAL BATTLE of KAIDO THEATER: its pages are those of RIVAL INFO, the race is started from there.
    bool record_cars_on_ = false;
    // RECORD TOUR (record_tour.cpp)
    void make_tour_car();
    void show_tour_car(int64_t L, int64_t wait);
    void open_tour_course(int64_t L);
    void open_tour_setting(int64_t L);
    void tick_tour_setting(int64_t L, const PadFrame& in);
    void back_to_tour(int64_t first);
    void start_tour_race(int64_t L);
    void set_tour_result();
    void leave_tour_race(int64_t L);
    void open_tour_ending(int64_t first);
    int tour_weather(int stage) const;
    tour::Ranking tour_ranking(const tour::Tour& v) const;
    void tick_tour(int64_t L, const PadFrame& in);
    void draw_tour(int64_t L, GsBatch& gs);
    bool tour_on_ = false;
    bool tour_race_ = false;   // with record_race_: the race of a stage
    game::TourStage tour_run_;
    bool tour_course_on_ = false, tour_setting_on_ = false;   // COURSE INFORMATION and SETTING over the page
    int64_t tour_end_ = -1;   // as record_cars_end_
    tour::Tour tour_;
    tour::TourLog tour_log_;
    bool tour_ending_on_ = false;   // the end of the tour in place of the menu
    tour::Ending tour_ending_;
    game::TourTables tour_data_;
    game::Rng tour_rng_;
    std::array<uint8_t, game::kCarRecSize> tour_car_{};
    int64_t record_cars_end_ = -1;   // its last pictures are shown after it has been left
    bool theater_on_ = false, theater_race_ = false;
    int64_t theater_exit_ = -1, theater_race_at_ = -1;
    bool tape_on_ = false;
    bool tape_left_ = false;
    replayio::Race tape_;
    std::array<uint8_t, 4> tape_saved_index_{};
    std::array<uint8_t, 0xD8> tape_saved_car_{};
    bool tape_saved_ok_ = false;
    int replay_view_ = 2;             // 0 driver's seat, 1 behind the car, 2 roadside
    size_t replay_at_ = 0;
    int64_t replay_goal_ = -1;        // steps since the goal line, -1 = not there
    std::vector<game::CarInput> record_;
    std::unique_ptr<KeptRace> kept_;
    // REPLAY SAVE: the race as its file keeps it, filled while driving.
    static constexpr uint32_t kStepsAfterEnd = 90;
    replayio::Race file_;
    double speed_sum_ = 0.0;
    race::ReplaySave replay_save_;
    std::vector<uint8_t> replay_bytes_;
    std::string memcard_, game_dir_;
    bool memcard_write_ = false;
    void start_file(const game::CourseSelect& sel, const game::BattleSetup& bs, bool practice);
    void record_step(int64_t n, const PadFrame& in, bool ended);
    void open_replay_save(int64_t L, bool ghost = false);
    void tick_replay_save(int64_t L, const PadFrame& in);
    void load_replay_cameras();
    game::ReplayCamera replay_cam_;
    game::ReplayPick replay_pick_;
    game::CourseInfo replay_course_;
    int dev_battle_id_ = -1;
    const game::CarPhysics& player_car() const { return battle_on_ ? battle_.car(0) : car_phys_; }
    game::CarPhysics& player_car_mut() { return battle_on_ ? battle_.car_mut(0) : car_phys_; }
    game::RaceVibration race_vibration_;
    bool vibration_on_ = true;   // OPTION setting in the system save
    uint8_t vibration_ = 0;
    game::CourseCollision course_col_;
    bool phys_ready_ = false;
    bool race_stepped_ = false;      // a step of this race was run
    bool phys_go_logged_ = false;
    int input_vsync_offset_ = 16;
    std::string log_phys_path_;
    FILE* log_phys_fp_ = nullptr;
    bool log_phys_env_ = false;
    bool started_ = false;
    bool unlock_logged_ = false;
    int64_t enter_ = 0;
    uint64_t clock_ = 0;
    void draw_prize(int64_t L, GsBatch& gs);
    void draw_prize_model(int64_t L, GsBatch& gs, int prize, bool shown, int64_t path_from, int64_t cover_from);
    void draw_course(int64_t L, GsBatch& gs);
    void draw_rival(int64_t L, GsBatch& gs, const std::vector<GsDraw>& ui, size_t under);
    void composite_3d(GsBatch& gs);   // the 3D target into the frame target
    PrizeModel prize_model_;
    CourseMap course_map_;
    Garage3D g3d_;    // the 3D layer (car, mirror, floor, composite source)
    bool g3d_ok_ = false;
    DevPin pin_;
    GpuTexture fb_;   // 640x448 frame target
    GpuTexture out_; // the output frame
};

}  // namespace garage
