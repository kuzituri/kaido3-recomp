#include "scenes/garage_scene.h"

#include <vector>

#include "ui/gs_draw.h"

namespace garage {

bool GarageScene::load(Renderer& r, std::string& err) {
    if (!r.create_render_target(Renderer::kTargetW, Renderer::kTargetH, fb_, err)) return false;
    out_ = r.output_target();
    return true;
}

void GarageScene::unload(Renderer& r) { r.release_texture(fb_); }

void GarageScene::draw_gs(GsBatch& gs, uint64_t frame) {
    (void)frame;
    std::vector<GsDraw> list;
    GsDraw clear;
    clear.clear = true;
    clear.target = &fb_;
    list.push_back(clear);
    for (const GsDraw& d : list) emit_draw(d, gs);

    // present: the black fb_ (640x448) -> output, opaque copy of the texel (shader flag 32), as the HOME screen
    const float W = static_cast<float>(Renderer::kTargetW), H = static_cast<float>(Renderer::kTargetH);
    const GsVertex t1[3] = {{0, 0, 0, 0, 128, 128, 128, 128, 32}, {W, 0, 1, 0, 128, 128, 128, 128, 32},
                            {0, H, 0, 1, 128, 128, 128, 128, 32}};
    const GsVertex t2[3] = {{W, 0, 1, 0, 128, 128, 128, 128, 32}, {0, H, 0, 1, 128, 128, 128, 128, 32},
                            {W, H, 1, 1, 128, 128, 128, 128, 32}};
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t1);
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t2);
}

}  // namespace garage
