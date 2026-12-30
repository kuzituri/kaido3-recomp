#pragma once
// KAIDO THEATER as a Scene: input, sound and the film that plays (native/docs/scenes/kaido_theater.md).
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "render/gs_batch.h"
#include "render/renderer.h"
#include "scenes/film_clip.h"
#include "scenes/home_art.h"
#include "scenes/scene.h"
#include "scenes/theater_state.h"

namespace theater {

class TheaterScene : public Scene {
public:
    // The kit is that of HOME, which is loaded first and unloaded last.
    TheaterScene(bool log_events, const IFileSource& game, home::HomeArt& kit) : log_(log_events), game_(&game), kit_(&kit) {}
    bool load(Renderer& r, std::string& err) override;
    void unload(Renderer& r) override;
    void tick() override;
    void draw(SpriteBatch& batch) override { (void)batch; }
    void draw_gs(GsBatch& gs, uint64_t frame);
    bool movie(MoviePass& out) const override;
    int film_black() const;   // black over the film, 0 .. 128

    void set_clock(uint64_t t) { clock_ = t; }
    void start(int64_t first_label);
    int64_t battle_label() const { return now_.leave >= 0 && now_.to_battle ? now_.leave + home_delay() : -1; }   // first label of the RIVAL BATTLE
    void back_from_battle(int64_t first_label);
    int64_t exit_label() const { return now_.leave >= 0 && !now_.to_film && !now_.to_battle ? now_.leave + home_delay() : -1; }   // first label of HOME

private:
    static constexpr int kFilmFade = 30;
    int64_t shown() const;                 // the label on the screen at this tick
    void open_film();
    void film_tick(int64_t L);
    void close_film(int64_t L);

    bool log_;
    const IFileSource* game_;
    home::HomeArt* kit_;
    Renderer* renderer_ = nullptr;
    Theater now_;
    TheaterLog log_of_;
    uint64_t clock_ = 0;
    std::unique_ptr<FilmClip> film_;
    int64_t film_from_ = 0;       // label of its first picture
    int64_t film_skip_ = -1;      // label at which its fade-out would have begun from the full picture
    uint64_t film_pushed_ = 0;    // stereo frames of its sound
    std::vector<int16_t> pcm_;
    GpuTexture fb_, out_;
};

}  // namespace theater
