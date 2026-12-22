#include "scenes/race_scene.h"

#include "platform/log.h"
#include "ui/gs_draw.h"   // field_phase_odd()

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
    r_ = &r;
    saveio::SaveData save;
    bool has_save = false;
    if (!memcard_.empty()) {
        std::string e;
        if (saveio::load_save(memcard_, game_dir_, save, e)) {
            has_save = true;
        } else {
            log_info("race: save not loaded (%s): no car", e.c_str());
        }
    }
    const uint32_t car_id = (has_save && save.usable()) ? static_cast<uint32_t>(static_cast<uint16_t>(save.car_model())) : 247u;
    const uint8_t cam_opt = (has_save && save.usable()) ? save.u8(0x21D69) : 2u;
    game::CourseSelect sel;
    game::dev_course(sel);
    if (!course_.load(r, game_, sel, err, car_id, cam_opt)) return false;
    if (has_save) {
        std::string e;
        car_ok_ = car_.load(r, game_, save, e);
        if (!car_ok_) log_info("race: car not loaded: %s", e.c_str());
    }
    if (!r.create_render_target(Renderer::kTargetW, Renderer::kTargetH, fb_, err)) return false;
    out_ = r.output_target();
    return true;
}

void RaceScene::unload(Renderer& r) {
    if (car_ok_) car_.unload(r);
    course_.unload(r);
    r.release_texture(fb_);
}

void RaceScene::draw_gs(GsBatch& gs) {
    if (car_ok_) course_.attach_car(*r_, car_, gs);
    course_.emit(gs);
    present_course(gs, course_.target(), fb_, out_, raw_, field_phase_odd());
}

}  // namespace race
