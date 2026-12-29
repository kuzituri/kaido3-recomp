#pragma once
// REPLAY THEATER as a Scene: input, sound and the files of the memory card (native/docs/scenes/replay.md). The replay itself is played by
// GarageScene::start_tape.
#include <cstdint>
#include <string>

#include "formats/replay_file.h"
#include "render/gs_batch.h"
#include "render/renderer.h"
#include "scenes/home_art.h"
#include "scenes/load_waits.h"
#include "scenes/replay_theater_state.h"
#include "scenes/scene.h"

namespace theater {

class ReplayTheaterScene : public Scene {
public:
    // The kit is that of HOME, which is loaded first and unloaded last. root: folder of the saves (saveio::save_root).
    ReplayTheaterScene(bool log_events, const IFileSource& game, home::HomeArt& kit, std::string root)
        : log_(log_events), game_(&game), kit_(&kit), root_(std::move(root)) {}
    bool load(Renderer& r, std::string& err) override;
    void unload(Renderer& r) override;
    void tick() override;
    void draw(SpriteBatch& batch) override { (void)batch; }
    void draw_gs(GsBatch& gs, uint64_t frame);

    void set_clock(uint64_t t) { clock_ = t; }
    void start(int64_t first_label, int item);
    int item() const { return now_.item; }
    int64_t exit_label() const { return now_.leave >= 0 && !now_.to_replay ? now_.leave + ReplayTheater::kFadeOut + load_waits::frames(8, 1) : -1; }   // first label of mode select
    int64_t play_label() const { return now_.leave >= 0 && now_.to_replay ? now_.leave + ReplayTheater::kFadeOut + load_waits::frames(331, 1) : -1; }
    static int64_t back_delay() { return load_waits::frames(119, 1); }   // end of a replay .. the menu
    const replayio::Race& replay() const { return replay_; }

private:
    bool log_;
    const IFileSource* game_;
    home::HomeArt* kit_;
    std::string root_;
    ReplayTheater now_;
    ReplayTheaterLog log_of_;
    replayio::Race replay_;
    uint64_t clock_ = 0;
    GpuTexture fb_, out_;
};

}  // namespace theater
