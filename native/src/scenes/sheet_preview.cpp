#include "scenes/sheet_preview.h"

#include <cstring>

#include "formats/cutting_sheet.h"
#include "platform/log.h"
#include "render/renderer.h"

namespace sheets {
namespace {

constexpr int32_t kOfx = 27648;
constexpr int32_t kOfyFb0 = 29184;

struct Box {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
};

// Boxes from cutting_sheets.md section 4.2 (640x448 screen pixels).
bool preview_box(int side, bool inspect, bool second, Box& out) {
    if (inspect) {
        if (second) return false;
        out = (side == 0) ? Box{320, 120, 192, 192} : Box{232, 168, 384, 96};
        return true;
    }
    if (side == 0) {
        out = second ? Box{424, 120, 192, 192} : Box{224, 120, 192, 192};
    } else {
        out = second ? Box{232, 232, 384, 96} : Box{232, 120, 384, 96};
    }
    return true;
}

void emit_quad(std::vector<GsDraw>& out, const GpuTexture& fb, const GpuTexture& tex,
               double x0, double y0, double x1, double y1, const double uv[4]) {
    const double dy = prog_dy(true);
    const int32_t vx0 = kOfx + gs_q16(x0 - 0.5), vx1 = kOfx + gs_q16(x1 - 0.5);
    const int32_t vy0 = kOfyFb0 + gs_q16(y0 + dy), vy1 = kOfyFb0 + gs_q16(y1 + dy);
    const int32_t U0 = gs_q16(uv[0]), V0 = gs_q16(uv[1]), U1 = gs_q16(uv[2]), V1 = gs_q16(uv[3]);
    const int r = 128, g = 128, b = 128, a = 128;
    const GsVtx V[4] = {{vx0, vy0, U0, V0, r, g, b, a}, {vx0, vy1, U0, V1, r, g, b, a},
                        {vx1, vy0, U1, V0, r, g, b, a}, {vx1, vy1, U1, V1, r, g, b, a}};
    for (int t = 0; t < 2; ++t) {
        GsDraw d;
        d.prim = 4;
        d.tme = true;
        d.abe = true;
        d.alpha = kGsAlphaBlend;
        d.ofx = kOfx;
        d.ofy = kOfyFb0;
        d.target = &fb;
        d.tex = &tex;
        d.verts = {V[t], V[t + 1], V[t + 2]};
        out.push_back(d);
    }
}

}  // namespace

const GpuTexture* Preview::find_tex(const TexKey& key) const {
    for (const CacheItem& item : cache_) {
        if (item.key == key && item.tex.tex) return &item.tex;
    }
    return nullptr;
}

const GpuTexture* Preview::ensure_tex(Renderer& r, const IFileSource& game, const BuildToc& toc,
                                      int side, const game::Sheet& s) {
    if (s.id < 0) return nullptr;
    const bool recoloured = s.hue < game::kNoColour;
    const TexKey key{side, s.id, recoloured ? s.hue : game::kNoColour,
                     recoloured ? s.sat : static_cast<uint8_t>(0),
                     recoloured ? s.val : static_cast<uint8_t>(0)};

    for (auto it = cache_.begin(); it != cache_.end(); ++it) {
        if (it->key == key) {
            cache_.splice(cache_.begin(), cache_, it);
            return cache_.front().tex.tex ? &cache_.front().tex : nullptr;
        }
    }

    Picture pic;
    std::string err;
    if (!load_picture(game, toc, side, s.id, 0, pic, err)) {
        log_info("sheet_preview: side %d id %d: %s", side, s.id, err.c_str());
        return nullptr;
    }
    if (recoloured) {
        recolour(pic, s.hue, s.sat, s.val);
    }

    // Editor preview has no blending: alpha < 0x40 is dropped, others are opaque (section 4.3).
    const size_t npix = static_cast<size_t>(pic.w) * static_cast<size_t>(pic.h);
    std::vector<uint8_t> rgba(npix * 4, 0);
    for (size_t i = 0; i < npix; ++i) {
        const uint8_t idx = pic.index[i];
        const uint8_t a = pic.clut[4 * idx + 3];
        rgba[4 * i + 0] = pic.clut[4 * idx + 0];
        rgba[4 * i + 1] = pic.clut[4 * idx + 1];
        rgba[4 * i + 2] = pic.clut[4 * idx + 2];
        rgba[4 * i + 3] = (a >= 0x40) ? 255 : 0;
    }

    GpuTexture tex;
    if (!r.create_texture(pic.w, pic.h, rgba.data(), tex, err)) {
        log_info("sheet_preview: create_texture failed: %s", err.c_str());
        return nullptr;
    }

    cache_.push_front(CacheItem{key, tex});
    while (cache_.size() > kMaxCached) {
        r.release_texture(cache_.back().tex);
        cache_.pop_back();
    }
    return &cache_.front().tex;
}

void Preview::sync(Renderer& r, const IFileSource& game, const BuildToc& toc, int side,
                   const game::SheetSide& placing, const game::SheetSide& work, bool inspect) {
    side_ = (side == 1) ? 1 : 0;
    inspect_ = inspect;
    placing_ = placing;
    work_ = work;

    for (int l = 0; l < game::kSheetLayers; ++l) {
        if (placing_.layer[l].id >= 0) ensure_tex(r, game, toc, side_, placing_.layer[l]);
    }
    if (!inspect_) {
        for (int l = 0; l < game::kSheetLayers; ++l) {
            if (work_.layer[l].id >= 0) ensure_tex(r, game, toc, side_, work_.layer[l]);
        }
    }
}

void Preview::draw(std::vector<GsDraw>& out, const GpuTexture& fb, bool second) const {
    Box box;
    if (!preview_box(side_, inspect_, second, box)) return;

    // Drawn size centred in the box (section 4.3): side 0 = 144x144, side 1 = 288x72 (bottom half UV only).
    const double draw_w = (side_ == 0) ? 144.0 : 288.0;
    const double draw_h = (side_ == 0) ? 144.0 : 72.0;
    const double x0 = box.x + (box.w - draw_w) * 0.5;
    const double y0 = box.y + (box.h - draw_h) * 0.5;
    const double x1 = x0 + draw_w;
    const double y1 = y0 + draw_h;
    const double uv[4] = {0.0, side_ == 0 ? 0.0 : 128.0, side_ == 0 ? 256.0 : 512.0, 256.0};

    const game::SheetSide& ss = second ? work_ : placing_;
    for (int l = 0; l < game::kSheetLayers; ++l) {
        const game::Sheet& s = ss.layer[l];
        if (s.id < 0) continue;
        const bool recoloured = s.hue < game::kNoColour;
        const TexKey key{side_, s.id, recoloured ? s.hue : game::kNoColour,
                         recoloured ? s.sat : static_cast<uint8_t>(0),
                         recoloured ? s.val : static_cast<uint8_t>(0)};
        const GpuTexture* tex = find_tex(key);
        if (!tex) continue;
        emit_quad(out, fb, *tex, x0, y0, x1, y1, uv);
    }
}

void Preview::clear(Renderer& r) {
    for (CacheItem& item : cache_) {
        r.release_texture(item.tex);
    }
    cache_.clear();
}

game::Sheet default_colour(const IFileSource& game, const BuildToc& toc, int side, int id) {
    if (id < 0) return game::cleared_sheet();
    Picture pic;
    std::string err;
    if (!load_picture(game, toc, side, id, 0, pic, err)) {
        return game::Sheet{game::kNoColour, 0, 0, static_cast<int16_t>(id)};
    }
    const Hsv c = default_colour(pic);
    return game::Sheet{c.h, c.s, c.v, static_cast<int16_t>(id)};
}

}  // namespace sheets
