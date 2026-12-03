#pragma once
// "LOAD SYSTEM DATA" memory-card screen (boot screen A, frames 52-168). Port of native/tools/kaido_ui_scene.py
// (object tree, tweens, ring CLUT steps, bubbles, text layout) and of the per-vsync draw lists of
// native/tools/compose_load2.py (ui_events). Presented frame f shows the field state after vsync f + 11
// (native/docs/scenes/load_system_data.md section 2).
#include <cstdint>
#include <map>
#include <string>
#include <tuple>
#include <vector>

#include "render/gs_batch.h"
#include "formats/toc.h"
#include "ui/gs_draw.h"
#include "ui/ui_resource.h"
#include "vfs/file_source.h"

class Renderer;

class LoadScene {
public:
    static constexpr int kFirstVsync = 62;   // scene timeline start (first vsync that draws)
    static constexpr int kLastVsync = 179;   // last vsync whose state a shown frame (<= 168) reads
    static constexpr int kFieldOffset = 11;  // presented frame f = state after vsync f + 11

    bool load(Renderer& r, const BuildToc& toc, const IFileSource& game, std::string& err);
    void unload(Renderer& r);

    // Appends the GS ops that advance the state to vsync frame + kFieldOffset and the output frame for `frame`.
    // Frames must be drawn in increasing order (one call per shown frame).
    void draw(int frame, GsBatch& gs);

private:
    // Object-tree helpers (kaido_ui_scene.Scene)
    const GpuTexture* picture_texture(int key, const UiPackage& pk, size_t pic, int bank);
    const GpuTexture* glyph_texture(uint32_t code);
    const GpuTexture* field_target(int v) { return (v & 1) == 0 ? &fld140_ : &fld210_; }
    void sprite_quad(std::vector<GsDraw>& out, const UiPackage& pk, int key, const UiSprite& sp, double gx,
                     double gy, double gsx, double gsy, double galpha, int v, bool field, int bank = 0,
                     const double* alpha_override = nullptr);
    void shape_quad(std::vector<GsDraw>& out, const UiPackage& pk, size_t shape_off, double node_alpha, double gx,
                    double gy, int v, bool field, double gsx = 1.0, double gsy = 1.0);
    void strip_events(std::vector<GsDraw>& out, const UiPackage& pk, size_t off, double alpha, double gx, double gy,
                      int v, const int* col);
    void glyph_sprite(std::vector<GsDraw>& out, uint32_t code, double x, double y, int v);

    // Stage items of the scene script
    void fb0_items(std::vector<GsDraw>& out, int v);
    static double bokeh_x(int i, int v);  // left edge of bokeh sprite i (px), part 9
    void field_items(std::vector<GsDraw>& out, int v);
    void text_items(std::vector<GsDraw>& out, int v);
    void dots_items(std::vector<GsDraw>& out, int v);

    // compose_load2 derived classes and the vsync list
    void vsync_list(int v, std::vector<GsDraw>& out);

    Renderer* r_ = nullptr;
    UiPackage bg_;     // TOC 19654: backdrop
    UiPackage ui_;     // TOC 19669: panel
    UiFont font_;      // TOC 19068
    UiMessages msgs_;  // TOC 19075

    std::map<std::tuple<int, size_t, int>, GpuTexture> pic_tex_;
    std::map<uint32_t, GpuTexture> glyph_tex_;
    GpuTexture fb0_;     // fb0 stage target (640x448, GS FBP 0)
    GpuTexture fld140_;  // field target (GS FBP 140, 640x224): even vsyncs draw here, odd output rows read it
    GpuTexture fld210_;  // field target (GS FBP 210, 640x224): odd vsyncs draw here, even output rows read it
    GpuTexture out_;     // the output frame (Renderer::output_target)
    int next_vsync_ = kFirstVsync;
    bool fields_cleared_ = false;
    bool failed_ = false;
    bool reported_ = false;
    std::string last_error_;
};
