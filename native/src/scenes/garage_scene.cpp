#include "scenes/garage_scene.h"

#include <cmath>
#include <utility>
#include <vector>

#include "input/pad_state.h"
#include "platform/log.h"
#include "render/model_xform.h"
#include "scenes/mode_select_scene.h"
#include "ui/gs_draw.h"

namespace garage {

bool GarageScene::load(Renderer& r, std::string& err) {
    if (!art_.load(r, *game_, save_, err)) return false;
    // The 3D layer: when it cannot load (no car data) the GARAGE still shows the 2D screen.
    std::string e3;
    g3d_ok_ = g3d_.load(r, *game_, save_, e3);
    if (!g3d_ok_) log_info("garage: 3D layer not loaded: %s", e3.c_str());
    if (!r.create_render_target(Renderer::kTargetW, Renderer::kTargetH, fb_, err)) return false;
    out_ = r.output_target();
    return true;
}

void GarageScene::unload(Renderer& r) {
    if (g3d_ok_) g3d_.unload(r);
    art_.unload(r);
    r.release_texture(fb_);
}

void GarageScene::start(int64_t enter_label) {
    started_ = true;
    enter_ = enter_label;
    tl_.reset(enter_label, 0, kMaskAll);
    if (log_) log_info("garage: start, first draw label %lld", static_cast<long long>(enter_label));
}

void GarageScene::tick() {
    if (!started_) return;
    const int64_t L = static_cast<int64_t>(clock_) + modesel::kLabelOfTick;  // press label Lp = V + 1
    const PadFrame in = pad();
    struct Button {
        uint16_t bit;
        GarageTimeline::Cmd cmd;
        const char* name;
    };
    static const Button kButtons[] = {{pad::kLeft, GarageTimeline::Cmd::kLeft, "left"},
                                      {pad::kRight, GarageTimeline::Cmd::kRight, "right"},
                                      {pad::kTriangle, GarageTimeline::Cmd::kCancel, "cancel"}};
    for (const Button& b : kButtons) {
        if ((in.triggered & b.bit) == 0) continue;
        const int before = tl_.cursor();
        const bool changed = tl_.press(L, b.cmd);
        if (log_ && L >= enter_ + kInputC) {
            if (b.cmd == GarageTimeline::Cmd::kCancel && changed) {
                log_info("garage: CANCEL tick=%llu (label %lld): fade-out k = 0, HOME rebuilt at %lld",
                         static_cast<unsigned long long>(clock_), static_cast<long long>(L),
                         static_cast<long long>(tl_.exit_label()));
            } else {
                log_info("garage: %s tick=%llu (label %lld): %s cursor %d -> %d", b.name,
                         static_cast<unsigned long long>(clock_), static_cast<long long>(L),
                         changed ? "moved" : "no change", before, tl_.cursor());
            }
        }
    }
    if (log_ && !unlock_logged_ && L >= enter_ + kInputC) {
        unlock_logged_ = true;
        log_info("garage: input open tick=%llu (label %lld)", static_cast<unsigned long long>(clock_),
                 static_cast<long long>(L));
    }
}

double GarageScene::turntable_yaw(int64_t L) const {
    if (pin_.on) return modelxf::turntable_yaw_deg(pin_.turntable_n);
    return modelxf::turntable_yaw_deg(static_cast<int>(L - enter_ - kTurntableResetAfterEnter));
}

void GarageScene::draw_gs(GsBatch& gs, uint64_t frame) {
    if (started_) {
        // Frame F shows the reference label F - kDisplayLag + kLabelOfTick (progressive, one state per frame).
        const int64_t L = pin_.on ? enter_ + pin_.label_after_enter
                                  : static_cast<int64_t>(frame) - modesel::kDisplayLag + modesel::kLabelOfTick;
        if (L >= enter_) {
            std::vector<GsDraw> ui;
            const bool draw3d = g3d_ok_ && (pin_.on || L >= enter_ + kFirst3dAfterEnter);
            if (draw3d) {
                // 3D target T3: clear, backdrop, environment maps, mirrored car, floor, shadow, car (garage_render.md 8),
                // then the composite of T3 into the frame target (the 2-tap of the oracle's field copy).
                const unsigned stages = pin_.on ? pin_.stages : kStageAll;
                g3d_.emit(gs, turntable_yaw(L), stages, [&]() {
                    std::vector<GsDraw> bd;
                    art_.backdrop(L, g3d_.target(), bd);
                    for (const GsDraw& d : bd) emit_draw(d, gs);
                });
                const float W = static_cast<float>(Renderer::kTargetW), H = static_cast<float>(Renderer::kTargetH);
                const float cf = field_phase_odd() ? 192.0f : 64.0f;  // 64 composite, +128 odd-field phase
                const GsVertex c1[3] = {{0, 0, 0, 0, 128, 128, 128, 128, cf}, {W, 0, 1, 0, 128, 128, 128, 128, cf},
                                        {0, H, 0, 1, 128, 128, 128, 128, cf}};
                const GsVertex c2[3] = {{W, 0, 1, 0, 128, 128, 128, 128, cf}, {0, H, 0, 1, 128, 128, 128, 128, cf},
                                        {W, H, 1, 1, 128, 128, 128, 128, cf}};
                gs.add_triangle(fb_, &g3d_.target(), GsBlend::kNormal, c1);
                gs.add_triangle(fb_, &g3d_.target(), GsBlend::kNormal, c2);
            } else {
                GsDraw clear;
                clear.clear = true;
                clear.target = &fb_;
                ui.push_back(clear);
                art_.backdrop(L, fb_, ui);
            }
            // Veil (garage_render 11.2): a copy of the backdrop over the composite, weight w = 1 - smoothstep(u),
            // u = (L - start) / 20, vertex alpha floor(a w + 0.5); w = 1 until the start, gone after 20 vsyncs.
            // TODO(garage_render 11): the bars + logo of the veil (separate 10-vsync dip) are the UI intro items.
            if (!pin_.on) {
                const double u = static_cast<double>(L - enter_ - kVeilStartAfterEnter) / kVeilLen;
                if (u < 1.0) {
                    const double uc = u < 0.0 ? 0.0 : u;
                    const double w = 1.0 - uc * uc * (3.0 - 2.0 * uc);
                    std::vector<GsDraw> veil;
                    art_.backdrop(L, fb_, veil);
                    for (GsDraw& d : veil) {
                        if (d.clear) continue;
                        for (GsVtx& v : d.verts) v.a = static_cast<int32_t>(std::floor(v.a * w + 0.5));
                        ui.push_back(std::move(d));
                    }
                }
            }
            if (!pin_.on || pin_.ui) art_.ui(L, enter_, tl_.state(L), fb_, ui);
            for (const GsDraw& d : ui) emit_draw(d, gs);
        } else {
            gs.clear_target(fb_);
        }
    } else {
        gs.clear_target(fb_);
    }

    // present: fb_ (640x448) -> output, opaque copy of the texel (shader flag 32), as the HOME screen
    const float W = static_cast<float>(Renderer::kTargetW), H = static_cast<float>(Renderer::kTargetH);
    const GsVertex t1[3] = {{0, 0, 0, 0, 128, 128, 128, 128, 32}, {W, 0, 1, 0, 128, 128, 128, 128, 32},
                            {0, H, 0, 1, 128, 128, 128, 128, 32}};
    const GsVertex t2[3] = {{W, 0, 1, 0, 128, 128, 128, 128, 32}, {0, H, 0, 1, 128, 128, 128, 128, 32},
                            {W, H, 1, 1, 128, 128, 128, 128, 32}};
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t1);
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t2);
}

}  // namespace garage
