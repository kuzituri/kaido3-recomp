#pragma once
// Main flow of the run: boot screens (frames 0-991 in BootScene; the boot scene draws nothing from
// frame 824 on) and the opening movie from frame 960 (MovieScene). Frame numbers are global.
#include "scenes/boot_scene.h"
#include "scenes/movie_scene.h"
#include "scenes/scene.h"

class MainScene : public Scene {
public:
    MainScene(const IFileSource& game, MovieOptions movie_options) : boot_(game), movie_(game, std::move(movie_options)) {}

    bool load(Renderer& r, std::string& err) override;
    void unload(Renderer& r) override;
    void tick() override;
    void draw(SpriteBatch& batch) override { boot_.draw(batch); }
    void draw_gs(GsBatch& gs) override { boot_.draw_gs(gs); }
    bool movie(MoviePass& out) const override { return movie_.movie(out); }
    void report() const override { movie_.report(); }

private:
    BootScene boot_;
    MovieScene movie_;
};
