#pragma once
// HOME screen (screen 0x0D) as a Scene: entered from the CONQUEST sub menu after CONTINUE (native/docs/scenes/home.md
// sections 3 and 8.6). The draw list of one label comes from HomeArt; this class holds the timeline (first draw label),
// the input lock and the frame presentation. Spec: home.md; C++ port: home_cpp_port.md.
#include <cstdint>
#include <memory>
#include <string>
#include <utility>

#include "formats/save_data.h"
#include "render/gs_batch.h"
#include "render/renderer.h"
#include "scenes/day_result.h"
#include "scenes/event_popup.h"
#include "scenes/home_news.h"
#include "scenes/home_art.h"
#include "scenes/home_state.h"
#include "scenes/scene.h"
#include "scenes/shop_state.h"
#include "scenes/tieup_sponsor.h"

namespace home {

class HomeScene : public Scene {
public:
    HomeScene(bool log_events, const IFileSource& game, std::shared_ptr<saveio::SaveData> save, bool fixed_step = false)
        : log_(log_events), game_(&game), save_(std::move(save)), fixed_step_(fixed_step) {}
    bool load(Renderer& r, std::string& err) override;
    void unload(Renderer& r) override;
    void tick() override;
    void draw(SpriteBatch& batch) override { (void)batch; }  // the picture is drawn by draw_gs()
    void draw_gs(GsBatch& gs) override { (void)gs; }         // see draw_gs(gs, frame)

    // Clock of the tick being run (the input clock: the pad tick). Called before tick().
    void set_clock(uint64_t t) { clock_ = t; }
    // First HOME draw label (CONTINUE select label + first_delay_from_select()). Set once, when HOME takes the screen.
    // `news` = the day begins (after TODAY'S RESULT): its news come before the menu.
    void start(int64_t first_label, int cursor = 0, bool news = false);
    // Requests the first-car popup (event popup index 1: 0xA05..0xA08) on the next start() of day HOME.
    // GS draws of the frame `frame`: shows the label frame - kDisplayLag + kLabelOfTick (the select screen's clock).
    void draw_gs(GsBatch& gs, uint64_t frame);

    void cars_changed() { art_.cars_changed(); }   // drop cached car data after the owned cars are reordered
    // Start TIE-UP SPONSOR directly on a result page (kind: 0 success, 1 failure, 2 full).
    void open_sponsor_result(int64_t first_label, int kind, int sponsor);
    // Return to TIE-UP SPONSOR battle page after COURSE DATA (cursor on icon 1).
    void return_from_sponsor_course(int64_t first_label);
    void close_sponsor_car() { if (r_) tieup_art_.close_battle_car(*r_); }
    int64_t sponsor_course_label() const { return tieup_open_ ? tieup_.course_label() : -1; }
    int64_t sponsor_race_label() const { return tieup_open_ ? tieup_.race_label() : -1; }
    int sponsor_rival_id() const { return tieup_.battle_rival; }
    int sponsor_car_id() const { return tieup_.battle_car; }
    bool sponsor_shift_assist() const { return tieup_.assist != 0; }

    bool input_open(int64_t L) const { return started_ && !news_.active() && L >= first_ + kInputUnlockC + 1; }
    int64_t first() const { return first_; }
    // First label of the screen that OK opens (OK label + 53), or -1 while no OK-fade is running.
    // MYSTERIOUS SHOP, TIE-UP SPONSOR and GO NIGHT TIME / TODAY'S RESULT are run inside HomeScene.
    int64_t next_label() const {
        if (end_game_.leave_at >= 0) return end_game_.exit_label();
        return (tl_.shop() || tl_.tie_up() || tl_.day_switch()) ? -1 : tl_.next_label();
    }
    int64_t day_switch_label() const {
        if (day_result_open_) return result_.exit_label();
        return tl_.day_switch() ? tl_.next_label() : -1;
    }
    bool theater() const { return end_game_.leave_at < 0 && tl_.theater(); }   // that screen is KAIDO THEATER, otherwise GARAGE
    bool option() const { return end_game_.leave_at < 0 && tl_.option(); }     // that screen is OPTION
    bool day_shop() const { return end_game_.leave_at < 0 && tl_.day_shop(); } // that screen is day SHOP (0x27)
    bool go_pass() const { return end_game_.leave_at < 0 && tl_.go_pass(); }   // that screen is night GO PASS (0x0B)
    bool end_game() const { return end_game_.leave_at >= 0 && !end_game_.save; }       // leaving to mode select (END GAME -> NO)
    bool end_game_save() const { return end_game_.leave_at >= 0 && end_game_.save; }   // leaving to save screen (END GAME -> YES)
    int end_game_item() const { return art_.eight_icons() ? 7 : 6; }                   // END GAME icon index
    HomeArt& kit() { return art_; }

private:
    void ensure_rng(int64_t L);

    bool log_;
    const IFileSource* game_;
    std::shared_ptr<saveio::SaveData> save_;
    bool fixed_step_ = false;
    uint32_t rng_ = 0;
    bool rng_seeded_ = false;
    HomeArt art_;
    bool started_ = false;
    bool unlock_logged_ = false;
    bool shop_open_ = false;
    bool shop_returning_ = false;
    bool tieup_open_ = false;
    bool tieup_returning_ = false;
    bool day_result_open_ = false;
    bool day_result_returning_ = false;
    HomeTimeline tl_;  // cursor / art / blink / OK-fade timeline (home_state.h)
    EndGamePopup end_game_;
    EndGameLog end_game_log_;
    evpopup::EventPopup ev_popup_;
    evpopup::EventPopupLog ev_log_;
    evpopup::SeqLens ev_lens_;
    bool open_news(int64_t first_label);
    homenews::News news_;
    homenews::NewsArt news_art_;
    Renderer* r_ = nullptr;
    dayres::DayResult result_;
    dayres::DayResultLog result_log_;
    dayres::SeqLens result_lens_;
    shop::Shop shop_;
    shop::ShopLog shop_log_;
    shop::SeqLens shop_lens_;
    tieup::TieUp tieup_;
    tieup::TieUpArt tieup_art_;
    tieup::TieUpLog tieup_log_;
    int64_t first_ = 0;
    uint64_t clock_ = 0;
    GpuTexture fb_;   // 640x448 frame target of the label draws
    GpuTexture out_; // the output frame
};

}  // namespace home
