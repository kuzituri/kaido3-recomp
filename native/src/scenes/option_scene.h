#pragma once
// OPTION / GAME OPTION as a Scene: input, sound cues, live volume updates and save edits (native/docs/scenes/option.md).
#include <cstdint>
#include <memory>
#include <string>
#include <utility>

#include "formats/save_data.h"
#include "input/pad_repeat.h"
#include "render/gs_batch.h"
#include "render/renderer.h"
#include "scenes/home_art.h"
#include "scenes/option_state.h"
#include "scenes/scene.h"

namespace option {

class OptionScene : public Scene {
public:
    // The kit is that of HOME, which is loaded first and unloaded last.
    OptionScene(bool log_events, const IFileSource& game, home::HomeArt& kit, std::shared_ptr<saveio::SaveData> save,
                std::string memcard = {}, bool memcard_write = false, std::string game_dir = {})
        : log_(log_events), game_(&game), kit_(&kit), save_(std::move(save)),
          memcard_(std::move(memcard)), memcard_write_(memcard_write), game_dir_(std::move(game_dir)) {}
    bool load(Renderer& r, std::string& err) override;
    void unload(Renderer& r) override;
    void tick() override;
    void draw(SpriteBatch& batch) override { (void)batch; }
    void draw_gs(GsBatch& gs, uint64_t frame);

    void set_clock(uint64_t t) { clock_ = t; }
    void start(int64_t first_label, int64_t back_wait);
    void start_save(int64_t first_label);
    bool direct_save() const { return now_.card_from_home; }
    bool save_to_select() const { return now_.card_from_home && now_.save_saved; }
    int64_t exit_label() const {
        if (now_.leave < 0) return -1;
        return now_.leave + leave_delay(save_to_select() ? 6 : back_wait_);   // first label of the next screen
    }

private:
    bool log_;
    const IFileSource* game_;
    home::HomeArt* kit_;
    std::shared_ptr<saveio::SaveData> save_;
    std::string memcard_;
    bool memcard_write_ = false;
    std::string game_dir_;
    Option now_;
    int64_t back_wait_ = kWaitHome;
    OptionLog log_of_;
    PadRepeat repeat_;
    uint64_t clock_ = 0;
    GpuTexture fb_, out_;
};

}  // namespace option
