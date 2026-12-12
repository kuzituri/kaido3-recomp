#include "scenes/race_scene.h"

#include "scenes/garage_scene.h"   // garage::field_phase_odd()

namespace race {

namespace {
void quad(GsBatch& gs, const GpuTexture& dst, const GpuTexture& tex, float flag) {
    const float W = static_cast<float>(Renderer::kTargetW), H = static_cast<float>(Renderer::kTargetH);
    const GsVertex t1[3] = {{0, 0, 0, 0, 128, 128, 128, 128, flag}, {W, 0, 1, 0, 128, 128, 128, 128, flag},
                            {0, H, 0, 1, 128, 128, 128, 128, flag}};
    const GsVertex t2[3] = {{W, 0, 1, 0, 128, 128, 128, 128, flag}, {0, H, 0, 1, 128, 128, 128, 128, flag},
                            {W, H, 1, 1, 128, 128, 128, 128, flag}};
    gs.add_triangle(dst, &tex, GsBlend::kNormal, t1);
    gs.add_triangle(dst, &tex, GsBlend::kNormal, t2);
}
}  // namespace

void composite_course(GsBatch& gs, const GpuTexture& src, const GpuTexture& fb, bool odd_field) {
    quad(gs, fb, src, odd_field ? 192.0f : 64.0f);   // as the GARAGE 3D layer: 64 even-field recipe, +128 odd
}

void present_course(GsBatch& gs, const GpuTexture& src, const GpuTexture& fb, const GpuTexture& out, bool raw, bool odd_field) {
    if (raw) {
        quad(gs, out, src, 32.0f);
        return;
    }
    composite_course(gs, src, fb, odd_field);
    quad(gs, out, fb, 32.0f);
}

bool RaceScene::load(Renderer& r, std::string& err) {
    if (!course_.load(r, game_, err)) return false;
    if (!r.create_render_target(Renderer::kTargetW, Renderer::kTargetH, fb_, err)) return false;
    out_ = r.output_target();
    return true;
}

void RaceScene::unload(Renderer& r) {
    course_.unload(r);
    r.release_texture(fb_);
}

void RaceScene::draw_gs(GsBatch& gs) {
    course_.emit(gs);
    present_course(gs, course_.target(), fb_, out_, raw_, garage::field_phase_odd());
}

}  // namespace race
