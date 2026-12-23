#pragma once
// HOME screen (screen 0x0D) as a Scene: entered from the CONQUEST sub menu after CONTINUE (native/docs/scenes/home.md
// sections 3 and 8.6). The draw list of one label comes from HomeArt; this class holds the timeline (first draw label),
// the input lock and the frame presentation. Spec: home.md; C++ port: home_cpp_port.md.
#include <cstdint>
#include <string>
#include <utility>

#include "formats/save_data.h"
#include "render/gs_batch.h"
#include "render/renderer.h"
#include "scenes/home_art.h"
#include "scenes/home_state.h"
#include "scenes/scene.h"

namespace home {

class HomeScene : public Scene {
public:
    HomeScene(bool log_events, const IFileSource& game, saveio::SaveData save)
        : log_(log_events), game_(&game), save_(std::move(save)) {}
    bool load(Renderer& r, std::string& err) override;
    void unload(Renderer& r) override;
    void tick() override;
    void draw(SpriteBatch& batch) override { (void)batch; }  // the picture is drawn by draw_gs()
    void draw_gs(GsBatch& gs) override { (void)gs; }         // see draw_gs(gs, frame)

    // Clock of the tick being run (the input clock: the pad tick). Called before tick().
    void set_clock(uint64_t t) { clock_ = t; }
    // First HOME draw label (CONTINUE select label + first_delay_from_select()). Set once, when HOME takes the screen.
    void start(int64_t first_label, int cursor = 0);
    // GS draws of the frame `frame`: shows the label frame - kDisplayLag + kLabelOfTick (the select screen's clock).
    void draw_gs(GsBatch& gs, uint64_t frame);

    void take_cars(const saveio::SaveData& from) { save_.take_cars(from); art_.take_cars(from); }   // as they are in GARAGE
    // The options changed in the pause menu of a race.
    void set_options(int music15, int effects15, bool vibration) {
        save_.set_options(music15, effects15, vibration);
        art_.set_options(music15, effects15, vibration);
    }

    bool input_open(int64_t L) const { return started_ && L >= first_ + kInputUnlockC + 1; }
    int64_t first() const { return first_; }
    // First label of the screen that OK opens (OK label + 53), or -1 while no OK-fade is running.
    int64_t next_label() const { return tl_.next_label(); }
    bool theater() const { return tl_.theater(); }   // that screen is KAIDO THEATER, otherwise GARAGE
    HomeArt& kit() { return art_; }

private:
    bool log_;
    const IFileSource* game_;
    saveio::SaveData save_;
    HomeArt art_;
    bool started_ = false;
    bool unlock_logged_ = false;
    HomeTimeline tl_;  // cursor / art / blink / OK-fade timeline (home_state.h)
    int64_t first_ = 0;
    uint64_t clock_ = 0;
    GpuTexture fb_;   // 640x448 frame target of the label draws
    GpuTexture out_; // the output frame
};

}  // namespace home
