#pragma once
#include <map>

#include "formats/toc.h"
#include "render/sprite_batch.h"
#include "scenes/load_scene.h"
#include "scenes/scene.h"
#include "vfs/file_source.h"

// Boot copyright / logo screens (frames 0-991, native/docs/FORMATS.md section 5). Each screen is two
// 320x448 TIM2 pictures from BUILD.TOC drawn 1:1 at x=0 and x=320 and scaled by the fade level.
// The timeline lives in boot_timeline.{h,cpp}.
class BootScene : public Scene {
public:
    explicit BootScene(const IFileSource& game) : game_(&game) {}

    bool load(Renderer& r, std::string& err) override;
    void unload(Renderer& r) override;
    void tick() override;
    void draw(SpriteBatch& batch) override;
    void draw_gs(GsBatch& gs) override;

    // Frame shown by the last tick (tick N shows frame N-1); -1 before the first tick.
    int current_frame() const { return static_cast<int>(ticks_) - 1; }

    // Goes on at frame f: the next tick is that of frame f.
    void jump(int f) { ticks_ = static_cast<uint32_t>(f); }

private:
    const IFileSource* game_;
    BuildToc toc_;
    std::map<int, GpuTexture> pictures_;  // BUILD.TOC index -> decoded picture (RGBA8)
    LoadScene load_scene_;                // screen A ("LOAD SYSTEM DATA", GS-model passes)
    uint32_t ticks_ = 0;
};
