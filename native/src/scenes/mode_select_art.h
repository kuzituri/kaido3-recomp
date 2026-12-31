#pragma once
// Game-mode select screen (screen 15): asset loading, motion-bank sequences and the object-tree walk that builds
// the GS draw list of one reference label. Port of native/tools/modesel_scene.py (ModeSelScene: overrides, items,
// sprite / shape / text placement) and of compose_modesel.label_events() in its 'prog' mode (progressive placement).
// Spec and measurements: native/docs/scenes/mode_select.md (sections 13-18 and the C++ port section).
//
// Game data is read at runtime from the TOC: packages 19298 / 19299 / 19241, motion bank 19297, font atlas 19072,
// glyph widths 19073, messages 19075. Nothing is embedded.
#include <cstdint>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "formats/toc.h"
#include "render/gs_batch.h"
#include "scenes/mode_select_submenu.h"
#include "ui/gs_draw.h"
#include "ui/ui_resource.h"
#include "vfs/file_source.h"

class Renderer;

namespace modesel {

// Cursor move of the select screen, on the reference label clock (label = pad tick + 17).
struct Move {
    int64_t label = 0;
    int old_cursor = 0;
    int new_cursor = 0;
};

// Timeline of one select screen: L0 = label of its c = 0 (constructor tick + 17) and the moves so far.
struct Timeline {
    int64_t L0 = 0;
    int start_cursor = 0;
    int64_t option_L = -1;  // label of OK on GAME OPTION (-1 = none)
    std::vector<Move> moves;
};

// One motion-bank sequence (TOC 19297): tracks of keys {time, value, type}, sorted by time per track, in order of
// first appearance (the order the overrides are applied in).
struct MotionKey {
    int64_t t = 0;
    double v = 0.0;
    uint32_t type = 0;  // segment type (0 linear, 1 smooth / cubic Bezier, 2 hold)
    double tin = 0.0;
    double tout = 0.0;
};

struct MotionTrack {
    uint32_t obj = 0, prop = 0;
    std::vector<MotionKey> keys;
};

struct MotionSeq {
    uint32_t length = 0;
    std::vector<MotionTrack> tracks;
    const MotionTrack* find(uint32_t obj, uint32_t prop) const;
    // Track value at counter c (modesel_scene / kaido_ui.Sequence.value): the current value before the first key and
    // when the track is absent, the last value after the last key.
    double value(uint32_t obj, uint32_t prop, int64_t c, double current) const;
    // Exact sequence-player interpolation (FUN_00201b90): uses the right key's segment type, starts from `current`
    // at t=0 when the first key has t>0, and applies cubic Bezier tangents (tin/tout) for type 1. Opt-in for countdown.
    double value_bezier(uint32_t obj, uint32_t prop, int64_t c, double current) const;
};

// Shared with the HOME screen (home_art.h): motion bank (TOC 19297) parse into sequences by id, and the RGBA8 decode
// of a picture with CLUT bank `bank` (the reference picture_tex rules).
bool parse_motion_bank(const std::vector<uint8_t>& motion, std::map<int, MotionSeq>& out);
bool decode_picture_rgba(const UiPackage& pk, const UiPicture& pic, int bank, std::vector<uint8_t>& rgba);

class ModeSelectArt {
public:
    // Loads every asset from the game (TOC entries listed above) and creates the picture caches.
    bool load(Renderer& r, const IFileSource& game, std::string& err);
    void unload(Renderer& r);

    // GS draw records of reference label L for the progressive candidate (compose_modesel
    // label_events(mode 'prog')): the fade-in overlay is included. The records target `fb` (the 640x448 frame).
    // Labels below tl.L0 draw nothing (the caller draws black for them).
    // `sv` is the sub menu phase of the same label (SubmenuState::view(L)); state1 == false draws the icon row only.
    void label_draws(int64_t L, const Timeline& tl, const SubView& sv, const GpuTexture& fb, std::vector<GsDraw>& out);

    // The VS icon: usable (else grey), and with the picture of the network play.
    void set_versus(bool usable, bool net) { vs_usable_ = usable, vs_net_ = net; }

private:
    struct Ctx;
    const UiPackage& pkg(int pkid) const;
    double node_default(int pkid, uint32_t obj, int prop) const;
    const MotionSeq& seq(int id) const { return seqs_.at(id); }
    void play_seq(Ctx& cx, int pkid, int seq_id, int64_t cc, bool loop) const;
    void overrides(Ctx& cx) const;
    void submenu_overrides(Ctx& cx) const;
    void walk(Ctx& cx, int pkid, int gid, double gx, double gy, double gsx, double gsy, double galpha) const;
    void emit_sprite(Ctx& cx, int pkid, uint32_t p, const UiSprite& sp, const std::map<int, double>& P, double x,
                     double y, double sx, double sy, double alpha, double gx, double gy, double gsx, double gsy) const;
    void emit_shape(Ctx& cx, int pkid, size_t off, double alpha, double gx, double gy, double gsx, double gsy) const;
    void emit_text(Ctx& cx, size_t box_off, double alpha) const;
    void emit_glyph(Ctx& cx, uint32_t code, double pen, double y_top, int rgba_a) const;
    void emit_sub_text(Ctx& cx, size_t box_off, uint32_t row, double alpha, double gx, double gy) const;
    void emit_black(Ctx& cx, int a128) const;
    void emit_quad(Ctx& cx, bool field_stage, const GpuTexture* tex, double x0, double y0, double x1, double y1,
                   const double uv[4], const int rgba[4]) const;
    const GpuTexture* picture_texture(int pkid, uint32_t pic, int bank) const;
    const GpuTexture* glyph_texture(uint32_t code) const;

    UiPackage backdrop_;   // TOC 19298
    UiPackage icons_;      // TOC 19299
    UiPackage help_;       // TOC 19241
    UiPackage menu_;       // TOC 19300: CONQUEST MODE sub menu (grey bars, gold highlight, item texts)
    std::vector<uint8_t> motion_;
    std::map<int, MotionSeq> seqs_;
    std::vector<uint16_t> widths_;
    UiMessages msgs_;
    std::vector<uint8_t> atlas_idx_;  // font atlas (TOC 19072): 512x128 PSMT4 indices, row-major
    int atlas_w_ = 0, atlas_h_ = 0;
    uint32_t atlas_pal_[16] = {};     // CLUT bank 0 of the atlas

    bool vs_usable_ = false, vs_net_ = false;
    GpuTexture net_icon_;
    Renderer* r_ = nullptr;
    mutable std::map<std::tuple<int, uint32_t, int>, GpuTexture> pic_tex_;
    mutable std::map<uint32_t, GpuTexture> glyph_tex_;
};

}  // namespace modesel
