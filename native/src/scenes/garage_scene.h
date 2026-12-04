#pragma once
// GARAGE screen (screen 0x0A): PLACEHOLDER. Entered from HOME after the OK-fade (home.md section 10.7): the screen is
// black, draws nothing and ignores input.
// TODO (3D milestone): the GARAGE 2D build (fade-in from the first 0x0A draw, garage_runs.md section 4: F 11923..11942),
// the 3D car view (first depth-carrying draws at V 11960, F 11950), and the GARAGE input. Until then every frame is black,
// which matches the oracle for F 11911..11922 (the window that is scored).
#include <cstdint>
#include <string>

#include "render/gs_batch.h"
#include "render/renderer.h"
#include "scenes/scene.h"

namespace garage {

class GarageScene : public Scene {
public:
    bool load(Renderer& r, std::string& err) override;
    void unload(Renderer& r) override;
    void tick() override {}  // TODO (3D milestone): GARAGE input. Pad ignored for now.
    void draw(SpriteBatch& batch) override { (void)batch; }
    void draw_gs(GsBatch& gs) override { (void)gs; }
    // Black frame: the render target is cleared and presented (the frame index is only kept for the call shape).
    void draw_gs(GsBatch& gs, uint64_t frame);

    // Label of the first GARAGE draw (set when the scene takes the screen; log only for now).
    void start(int64_t first_label) { first_ = first_label; started_ = true; }

private:
    GpuTexture fb_;
    GpuTexture out_;
    int64_t first_ = 0;
    bool started_ = false;
};

}  // namespace garage
