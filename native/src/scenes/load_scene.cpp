#include "scenes/load_scene.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "platform/log.h"
#include "render/renderer.h"

namespace {

// ------------------------------------------------------------ fixed GS geometry (compose_load2.py)
constexpr int32_t kOfx = 27648;        // XYOFFSET x: 1728 px
constexpr int32_t kOfyFb0 = 29184;     // fb0 stage: 1824 px (the emitter adds a half pixel on even vsyncs)
constexpr int32_t kOfyField = 30976;   // field stage: 1936 px
constexpr int32_t kStrip = 512;        // 32 px in 1/16 units
constexpr int kFbH = 448, kFieldH = 224, kFbW = 640;

// Tables of the scene script (kaido_ui_scene.py / compose_load2.py): measured constants, see the docs.
const std::pair<int, int> kRingSteps[] = {
    {93, 7},   {94, 8},   {99, 9},   {103, 10}, {107, 11}, {111, 12}, {115, 13}, {120, 14},
    {124, 15}, {128, 16}, {132, 17}, {139, 0},  {142, 1},  {146, 2},  {150, 3},  {154, 4},
    {158, 5},  {162, 6},  {167, 7},  {171, 8},  {175, 9},  {179, 10}, {183, 11}};
const double kBubbleMix[] = {0.0, 0.027, 0.068, 0.122, 0.176, 0.257, 0.338, 0.419, 0.5, 0.595, 0.676, 0.77, 0.851,
                             0.932, 1.0};
const int kFadeIn[] = {128, 121, 115, 108, 102, 96, 89, 83, 76, 70, 64, 57, 51, 44, 38, 32, 25, 19, 12};

// Message ids of the text layer (kaido_ui_scene.Scene)
constexpr size_t kMsgPrefix = 365;   // data-name prefix, inserted at the 0xFFFB control code
constexpr size_t kMsgCheck = 334;    // "checking"
constexpr size_t kMsgLoad = 347;     // "LOAD in progress"
constexpr int kTextLineH = 22;

constexpr uint32_t kTestGlyph = 0x3000D;  // ATE, ATST GREATER, AREF 0
constexpr int kKeyBg = 0, kKeyUi = 1;

double smooth(double t) {
    t = std::min(1.0, std::max(0.0, t));
    return t * t * (3.0 - 2.0 * t);
}

int a128(double alpha) { return static_cast<int>(alpha * 128.0 + 0.5); }

int64_t floordiv(int64_t a, int64_t b) {
    int64_t q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0))) --q;
    return q;
}

int fade_alpha(int v) {
    if (v <= 80) return kFadeIn[v - 62];
    if (v <= 140) return 0;
    if (v >= 181) return 0;
    return std::min(128, static_cast<int>(3.2 * (v - 140)));
}

int ring_bank(int v) {
    int b = 7;
    for (const auto& step : kRingSteps) {
        if (v >= step.first) b = step.second;
    }
    return b;
}

double bubble_mix(int v) {
    const int i = std::min(std::max(v - 124, 0), static_cast<int>(sizeof(kBubbleMix) / sizeof(kBubbleMix[0])) - 1);
    return kBubbleMix[i];
}

// Triangle record of a quad: the emitter's quad_events / flat_quad_events helpers.
void push_quad(std::vector<GsDraw>& out, int32_t stage_ofy, int par_half, const GpuTexture* target,
               const GpuTexture* tex, double x0, double y0, double x1, double y1, const double* uv,
               const int* rgba, bool flat, bool gouraud, const int* c_top, const int* c_bot) {
    const int32_t vx0 = kOfx + gs_q16(x0), vx1 = kOfx + gs_q16(x1);
    const int32_t vy0 = stage_ofy + gs_q16(y0), vy1 = stage_ofy + gs_q16(y1);
    if (flat) {
        // Gouraud strip order BR, TR, BL, TL (flat_quad_events)
        const GsVtx s[4] = {
            {vx1, vy1, 0, 0, c_bot[0], c_bot[1], c_bot[2], c_bot[3]},
            {vx1, vy0, 0, 0, c_top[0], c_top[1], c_top[2], c_top[3]},
            {vx0, vy1, 0, 0, c_bot[0], c_bot[1], c_bot[2], c_bot[3]},
            {vx0, vy0, 0, 0, c_top[0], c_top[1], c_top[2], c_top[3]}};
        for (int t = 0; t < 2; ++t) {
            GsDraw d;
            d.prim = 4;
            d.abe = true;
            d.iip = gouraud;
            d.alpha = kGsAlphaBlend;
            d.ofx = kOfx;
            d.ofy = stage_ofy + par_half;
            d.target = target;
            d.verts = {s[t], s[t + 1], s[t + 2]};
            out.push_back(d);
        }
        return;
    }
    const int32_t U0 = gs_q16(uv[0]), V0 = gs_q16(uv[1]), U1 = gs_q16(uv[2]), V1 = gs_q16(uv[3]);
    const GsVtx V[4] = {
        {vx0, vy0, U0, V0, rgba[0], rgba[1], rgba[2], rgba[3]},
        {vx0, vy1, U0, V1, rgba[0], rgba[1], rgba[2], rgba[3]},
        {vx1, vy0, U1, V0, rgba[0], rgba[1], rgba[2], rgba[3]},
        {vx1, vy1, U1, V1, rgba[0], rgba[1], rgba[2], rgba[3]}};
    for (int t = 0; t < 2; ++t) {
        GsDraw d;
        d.prim = 4;
        d.tme = true;
        d.abe = true;
        d.alpha = kGsAlphaBlend;
        d.ofx = kOfx;
        d.ofy = stage_ofy + par_half;
        d.target = target;
        d.tex = tex;
        d.verts = {V[t], V[t + 1], V[t + 2]};
        out.push_back(d);
    }
}

}  // namespace

// ------------------------------------------------------------------ resources
bool LoadScene::load(Renderer& r, const BuildToc& toc, const IFileSource& game, std::string& err) {
    (void)game;
    std::vector<uint8_t> data;
    if (!toc.read_entry(game, 19654, data, err) || !bg_.parse(std::move(data), err)) {
        err = "load screen backdrop (TOC 19654): " + err;
        return false;
    }
    data.clear();
    if (!toc.read_entry(game, 19669, data, err) || !ui_.parse(std::move(data), err)) {
        err = "load screen panel (TOC 19669): " + err;
        return false;
    }
    data.clear();
    if (!toc.read_entry(game, 19068, data, err) || !font_.load(std::move(data), err)) {
        err = "load screen font (TOC 19068): " + err;
        return false;
    }
    data.clear();
    if (!toc.read_entry(game, 19075, data, err) || !msgs_.load(data, err)) {
        err = "load screen messages (TOC 19075): " + err;
        return false;
    }
    r_ = &r;
    if (!r.create_render_target(kFbW, kFbH, fb0_, err) || !r.create_render_target(kFbW, kFieldH, fld140_, err) ||
        !r.create_render_target(kFbW, kFieldH, fld210_, err)) {
        return false;
    }
    out_ = r.output_target();
    return true;
}

void LoadScene::unload(Renderer& r) {
    for (auto& e : pic_tex_) r.release_texture(e.second);
    for (auto& e : glyph_tex_) r.release_texture(e.second);
    pic_tex_.clear();
    glyph_tex_.clear();
    r.release_texture(fb0_);
    r.release_texture(fld140_);
    r.release_texture(fld210_);
    r_ = nullptr;
}

const GpuTexture* LoadScene::picture_texture(int key, const UiPackage& pk, size_t pic, int bank) {
    const auto k = std::make_tuple(key, pic, bank);
    auto it = pic_tex_.find(k);
    if (it != pic_tex_.end()) return &it->second;
    std::vector<uint8_t> rgba;
    int w = 1, h = 1;
    std::string err;
    GpuTexture tex;
    if (!ui_decode_picture(pk, pic, bank, rgba, w, h, err) || !r_->create_texture(w, h, rgba.data(), tex, err)) {
        failed_ = true;
        last_error_ = err;
        const uint8_t zero[4] = {0, 0, 0, 0};
        r_->create_texture(1, 1, zero, tex, err);
    }
    return &(pic_tex_[k] = tex);
}

const GpuTexture* LoadScene::glyph_texture(uint32_t code) {
    auto it = glyph_tex_.find(code);
    if (it != glyph_tex_.end()) return &it->second;
    std::vector<uint8_t> rgba;
    font_.glyph_rgba(code, rgba);
    std::string err;
    GpuTexture tex;
    if (!r_->create_texture(22, 22, rgba.data(), tex, err)) {
        failed_ = true;
        last_error_ = err;
    }
    return &(glyph_tex_[code] = tex);
}

// ------------------------------------------------------------------ object tree helpers
void LoadScene::sprite_quad(std::vector<GsDraw>& out, const UiPackage& pk, int key, const UiSprite& sp, double gx,
                            double gy, double gsx, double gsy, double galpha, int v, bool field, int bank,
                            const double* alpha_override) {
    const UiFrame& fr = pk.frames[sp.id];
    const GpuTexture* tex = picture_texture(key, pk, fr.image, bank);
    const double x = gx + (sp.x + sp.anchor_x) * gsx;
    const double y = gy + (sp.y + sp.anchor_y) * gsy;
    const double w = sp.w * sp.sx * gsx;
    const double h = sp.h * sp.sy * gsy;
    const int a = a128(alpha_override ? *alpha_override : galpha * sp.alpha);
    const int par = (v & 1) == 0 ? 8 : 0;
    const double uv[4] = {fr.u0 * tex->w, fr.v0 * tex->h, fr.u1 * tex->w, fr.v1 * tex->h};
    const int rgba[4] = {static_cast<int>(sp.color & 0xFF), static_cast<int>((sp.color >> 8) & 0xFF),
                         static_cast<int>((sp.color >> 16) & 0xFF), a};
    if (!field) {
        push_quad(out, kOfyFb0, par, &fb0_, tex, x - 0.5, y - 0.5, x - 0.5 + w, y - 0.5 + h, uv, rgba, false, false,
                  nullptr, nullptr);
    } else {
        push_quad(out, kOfyField, par, field_target(v), tex, x - 0.5, y / 2 - 0.25, x - 0.5 + w,
                  y / 2 - 0.25 + h / 2, uv, rgba, false, false, nullptr, nullptr);
    }
}

void LoadScene::shape_quad(std::vector<GsDraw>& out, const UiPackage& pk, size_t off, double node_alpha, double gx,
                           double gy, int v, bool field, double gsx, double gsy) {
    const auto& d = pk.data;
    auto f32 = [&](size_t p) {
        float f = 0;
        std::memcpy(&f, &d[p], 4);
        return static_cast<double>(f);
    };
    auto u32 = [&](size_t p) {
        uint32_t x = 0;
        std::memcpy(&x, &d[p], 4);
        return x;
    };
    const double nx = f32(off + 8), ny = f32(off + 12);
    const uint32_t n = u32(off + 0x48);
    struct Pt {
        double x, y;
        uint32_t col;
    };
    std::vector<Pt> pts;
    for (uint32_t i = 0; i < n; ++i) {
        const size_t p = off + 0x4C + 12 * size_t(i);
        pts.push_back(Pt{f32(p), f32(p + 4), u32(p + 8)});
    }
    double minx = pts[0].x, maxx = pts[0].x, miny = pts[0].y, maxy = pts[0].y;
    for (const Pt& p : pts) {
        minx = std::min(minx, p.x);
        maxx = std::max(maxx, p.x);
        miny = std::min(miny, p.y);
        maxy = std::max(maxy, p.y);
    }
    const double x0 = gx + (nx + minx) * gsx, x1 = gx + (nx + maxx) * gsx;
    const double y0 = gy + (ny + miny) * gsy, y1 = gy + (ny + maxy) * gsy;
    auto conv = [&](uint32_t col, int* c) {
        const uint32_t a8 = (col >> 24) & 0xFF;
        c[0] = static_cast<int>((col >> 16) & 0xFF);
        c[1] = static_cast<int>((col >> 8) & 0xFF);
        c[2] = static_cast<int>(col & 0xFF);
        c[3] = static_cast<int>(static_cast<double>((a8 + 1) >> 1) * node_alpha + 0.5);
    };
    int top[4] = {0, 0, 0, 0}, bot[4] = {0, 0, 0, 0};
    for (const Pt& p : pts) {
        if (p.y == miny) {
            conv(p.col, top);
            break;
        }
    }
    for (const Pt& p : pts) {
        if (p.y == maxy) {
            conv(p.col, bot);
            break;
        }
    }
    const int par = (v & 1) == 0 ? 8 : 0;
    if (!field) {
        push_quad(out, kOfyFb0, par, &fb0_, nullptr, x0 - 0.5, y0 - 0.5, x1 - 0.5, y1 - 0.5, nullptr, nullptr, true,
                  true, top, bot);
    } else {
        push_quad(out, kOfyField, par, field_target(v), nullptr, x0 - 0.5, y0 / 2 - 0.25, x1 - 0.5, y1 / 2 - 0.25,
                  nullptr, nullptr, true, true, top, bot);
    }
}

void LoadScene::strip_events(std::vector<GsDraw>& out, const UiPackage& pk, size_t off, double alpha, double gx,
                             double gy, int v, const int* col) {
    const auto& d = pk.data;
    auto f32 = [&](size_t p) {
        float f = 0;
        std::memcpy(&f, &d[p], 4);
        return static_cast<double>(f);
    };
    auto u32 = [&](size_t p) {
        uint32_t x = 0;
        std::memcpy(&x, &d[p], 4);
        return x;
    };
    const uint32_t n = u32(off + 0x48);
    const double nx = f32(off + 8), ny = f32(off + 12);
    std::vector<std::pair<double, double>> pts;
    uint32_t c0 = 0;
    for (uint32_t i = 0; i < 2 * n; ++i) {
        const size_t p = off + 0x4C + 12 * size_t(i);
        pts.emplace_back(f32(p), f32(p + 4));
        if (i == 0) c0 = u32(p + 8);
    }
    int r, g, b;
    if (col) {
        r = col[0];
        g = col[1];
        b = col[2];
    } else {
        r = static_cast<int>((c0 >> 16) & 0xFF);
        g = static_cast<int>((c0 >> 8) & 0xFF);
        b = static_cast<int>(c0 & 0xFF);
    }
    const int a = static_cast<int>(static_cast<double>((((c0 >> 24) & 0xFF) + 1) >> 1) * alpha + 0.5);
    const int par = (v & 1) == 0 ? 8 : 0;
    std::vector<GsVtx> V;
    for (const auto& pt : pts) {
        const double x = gx + nx + pt.first - 0.5;
        const double y = (gy + ny + pt.second) / 2 - 0.25;
        V.push_back(GsVtx{kOfx + gs_q16(x), kOfyField + gs_q16(y), 0, 0, r, g, b, a});
    }
    for (size_t i = 0; i + 2 < V.size(); ++i) {
        GsDraw dr;
        dr.prim = 4;
        dr.abe = true;
        dr.alpha = kGsAlphaBlend;
        dr.ofx = kOfx;
        dr.ofy = kOfyField + par;
        dr.target = field_target(v);
        dr.verts = {V[i], V[i + 1], V[i + 2]};
        out.push_back(dr);
    }
}

void LoadScene::glyph_sprite(std::vector<GsDraw>& out, uint32_t code, double x, double y, int v) {
    const int par = (v & 1) == 0 ? 8 : 0;
    const int32_t vx0 = kOfx + gs_q16(x), vx1 = kOfx + gs_q16(x + 22);
    const int32_t vy0 = kOfyField + gs_q16(y), vy1 = kOfyField + gs_q16(y + 11);
    GsDraw d;
    d.prim = 6;
    d.tme = true;
    d.abe = true;
    d.alpha = kGsAlphaBlend;
    d.ate = (kTestGlyph & 1) != 0;
    d.ofx = kOfx;
    d.ofy = kOfyField + par;
    d.target = field_target(v);
    d.tex = glyph_texture(code);
    d.verts = {GsVtx{vx0, vy0, 0, 0, 128, 128, 128, 128}, GsVtx{vx1, vy1, 22 * 16, 22 * 16, 128, 128, 128, 128}};
    out.push_back(d);
}

// ------------------------------------------------------------------ stage items
void LoadScene::fb0_items(std::vector<GsDraw>& out, int v) {
    const int t = v - 62;
    const auto& sp = bg_.sprites;
    if (v >= 63) {
        const double a = 0.6 * smooth(t / 30.0);
        sprite_quad(out, bg_, kKeyBg, sp[10], 0, 0, 1, 1, 1, v, false, 0, &a);
    }
    if (v >= 93) {
        const double a = 0.4 * smooth((v - 92) / 30.0);
        sprite_quad(out, bg_, kKeyBg, sp[9], 0, 0, 1, 1, 1, v, false, ring_bank(v), &a);
    }
    shape_quad(out, bg_, bg_.shapes[0], 0.7529411, 0, 0, v, false);
    if (v >= 63) {
        const double gy = 288.0 + 64.0 * (1.0 - smooth(t / 30.0));
        const double ga = 0.3 * smooth(t / 30.0);
        for (size_t p : {8u, 7u}) {
            const double a = ga * sp[p].alpha;
            sprite_quad(out, bg_, kKeyBg, sp[p], 0, gy, 1, 1, 1, v, false, 0, &a);
        }
    }
    const double gx = -320.0 * (1.0 - smooth(t / 40.0));
    for (size_t p : {6u, 5u, 4u}) {
        const double a = 0.3;
        sprite_quad(out, bg_, kKeyBg, sp[p], gx, 224.0, 1, 1, 1, v, false, 0, &a);
    }
    // part 9: group 0 = 4 bokeh sprites (48x48, alpha 0.2), drawn in reverse order 3..0
    if (v >= 93) {
        const double a = 0.2 * smooth((v - 92) / 30.0);
        for (size_t i : {3u, 2u, 1u, 0u}) {
            sprite_quad(out, bg_, kKeyBg, sp[i], bokeh_x(static_cast<int>(i), v), 312.0, 1, 1, 1, v, false, 0, &a);
        }
    }
}

double LoadScene::bokeh_x(int i, int v) {
    // Travel legs (start vsync, duration) per sprite, fitted (load_system_data.md section 18)
    static const std::vector<std::pair<int, int>> kLegs[4] = {
        {{62, 40}, {172, 30}}, {{72, 25}, {122, 30}}, {{82, 30}}, {{97, 45}}};
    double x = -48.0;
    for (const auto& leg : kLegs[i]) {
        if (v >= leg.first) {
            x = -48.0 + 688.0 * smooth(std::min(1.0, (v - leg.first) / static_cast<double>(leg.second)));
        }
    }
    return x;
}

void LoadScene::field_items(std::vector<GsDraw>& out, int v) {
    if (v < 62 || v > 140) return;
    const double cx = 320.0, cy = 224.0;
    const double sc = smooth((v - 62) / 15.0);  // group 18 pops in: scale 0 -> 1 over 15 vsyncs
    // group 18 = [60 text container, 61 title, 62 group 16, 63 group 17]; drawn in reverse order
    shape_quad(out, ui_, ui_.shapes[6], 0.8, cx, cy, v, true, sc, sc);
    auto sprite_of = [&](uint32_t p) -> const UiSprite& {
        int type = 0;
        uint32_t idx = 0;
        ui_.part(p, type, idx);
        if (type != 0) failed_ = true;
        return ui_.sprites[idx];
    };
    for (uint32_t p = 58; p >= 53; --p) sprite_quad(out, ui_, kKeyUi, sprite_of(p), cx, cy, sc, sc, 0.8, v, true);
    for (uint32_t p = 52; p >= 45; --p) sprite_quad(out, ui_, kKeyUi, sprite_of(p), cx, cy, sc, sc, 1.0, v, true);
    sprite_quad(out, ui_, kKeyUi, sprite_of(61), cx, cy, sc, sc, 1.0, v, true);
    text_items(out, v);
    dots_items(out, v);
}

void LoadScene::text_items(std::vector<GsDraw>& out, int v) {
    size_t mid = 0;
    if (v >= 92 && v <= 122) {
        mid = kMsgCheck;
    } else if (v >= 123 && v <= 138) {
        mid = kMsgLoad;
    } else {
        return;
    }
    std::vector<uint32_t> prefix;
    for (uint16_t c : msgs_.message(kMsgPrefix)) {
        if (c != UiMessages::kEnd) prefix.push_back(c);
    }
    const auto lines = msgs_.lines(mid, prefix, 1);
    // Root text box (type 3 object 0): x, y floats at +8/+12, w, h u32 at +0x20/+0x24 (kaido_ui_scene.text_items)
    const size_t tb = ui_.others[0];
    float fx = 0, fy = 0;
    std::memcpy(&fx, &ui_.data[tb + 8], 4);
    std::memcpy(&fy, &ui_.data[tb + 12], 4);
    uint32_t bw = 0, bh = 0;
    std::memcpy(&bw, &ui_.data[tb + 0x20], 4);
    std::memcpy(&bh, &ui_.data[tb + 0x24], 4);
    const int64_t bx = static_cast<int64_t>(fx), by = static_cast<int64_t>(fy);  // int() truncates
    const int64_t top = by + floordiv(static_cast<int64_t>(bh) - kTextLineH * static_cast<int64_t>(lines.size()), 2);
    for (size_t li = 0; li < lines.size(); ++li) {
        int64_t width = 0;
        for (uint32_t c : lines[li]) width += font_.advance(c);
        int64_t pen = bx + floordiv(static_cast<int64_t>(bw) - width, 2);
        const int64_t y = top + kTextLineH * static_cast<int64_t>(li);
        for (uint32_t c : lines[li]) {
            if (c != 0) glyph_sprite(out, c, static_cast<double>(pen) - 0.5, y / 2.0 - 0.25, v);
            pen += font_.advance(c);
        }
    }
}

void LoadScene::dots_items(std::vector<GsDraw>& out, int v) {
    if (v < 124 || v > 138) return;
    const UiGroup& g15 = ui_.groups[15];
    const double a = smooth((v - 123) / 10.0);
    // group 15 parts (39..44 -> groups 9..14) in reverse order; each group holds one sprite
    for (uint32_t p = 44; p >= 39; --p) {
        int type = 0;
        uint32_t gi = 0;
        ui_.part(p, type, gi);
        const UiGroup& g = ui_.groups[gi];
        const double gx = 320.0 + g15.x + g.x, gy = 224.0 + g15.y + g.y;
        const std::vector<uint32_t> parts = ui_.group_parts(g.id);
        for (auto it = parts.rbegin(); it != parts.rend(); ++it) {
            int tt = 0;
            uint32_t idx = 0;
            ui_.part(*it, tt, idx);
            if (tt == 0) {
                sprite_quad(out, ui_, kKeyUi, ui_.sprites[idx], gx, gy, 1, 1, a, v, true);
            } else if (tt == 2) {
                const size_t off = ui_.shapes[idx];
                int col[3] = {0, 0, 0};
                const bool mixed = off == ui_.shapes[5];  // right bubble turns from teal to blue
                if (mixed) {
                    const double k = bubble_mix(v);
                    const int c0[3] = {11, 121, 146}, c1[3] = {27, 47, 133};
                    for (int c = 0; c < 3; ++c) {
                        col[c] = static_cast<int>(std::nearbyint(c0[c] + (c1[c] - c0[c]) * k));
                    }
                }
                strip_events(out, ui_, off, a, gx, gy, v, mixed ? col : nullptr);
            }
        }
    }
}

// ------------------------------------------------------------------ per-vsync draw lists
void LoadScene::vsync_list(int v, std::vector<GsDraw>& out) {
    // CLEAR0: the fb0 stage starts from zero
    GsDraw clear0;
    clear0.clear = true;
    clear0.target = &fb0_;
    out.push_back(clear0);

    // BG: vertical gradient over the whole fb0 (two Gouraud triangles, ALPHA_BLEND)
    {
        const int32_t x0 = kOfx - 8, x1 = kOfx + 10232;
        const int32_t y0 = 29184 - 8, y1 = 29184 + 7160;
        const int c_top[4] = {105, 105, 105, 128}, c_bot[4] = {163, 163, 163, 128};
        const GsVtx s[4] = {
            {x1, y1, 0, 0, c_bot[0], c_bot[1], c_bot[2], c_bot[3]},
            {x1, y0, 0, 0, c_top[0], c_top[1], c_top[2], c_top[3]},
            {x0, y1, 0, 0, c_bot[0], c_bot[1], c_bot[2], c_bot[3]},
            {x0, y0, 0, 0, c_top[0], c_top[1], c_top[2], c_top[3]}};
        for (int t = 0; t < 2; ++t) {
            GsDraw d;
            d.prim = 4;
            d.abe = true;
            d.iip = true;
            d.alpha = kGsAlphaBlend;
            d.ofx = kOfx;
            d.ofy = (v & 1) == 0 ? kOfyFb0 + 8 : kOfyFb0;
            d.target = &fb0_;
            d.verts = {s[t], s[t + 1], s[t + 2]};
            out.push_back(d);
        }
    }

    fb0_items(out, v);

    // FCLEAR: the field of this vsync starts from zero
    GsDraw fclear;
    fclear.clear = true;
    fclear.target = field_target(v);
    out.push_back(fclear);

    // GLOW40: two taps of the fb0 backdrop, sampled 2:1 vertically with the field parity (the downsample)
    {
        const int par = v & 1;
        for (int tap = 0; tap < 2; ++tap) {
            const int32_t v0 = (par == 0 ? 9 : 1) + 16 * tap;
            GsDraw d;
            d.prim = 6;
            d.tme = true;
            d.abe = true;
            d.alpha = tap == 0 ? kGsAlphaHalf : kGsAlphaAdd;
            d.ofx = kOfx;
            d.ofy = kOfyField;
            d.target = field_target(v);
            d.tex = &fb0_;
            d.verts = {GsVtx{kOfx - 8, kOfyField, 0, v0, 128, 128, 128, 128},
                       GsVtx{kOfx - 8 + 20 * kStrip, kOfyField + 3584, 20 * kStrip, v0 + 7168, 128, 128, 128, 128}};
            out.push_back(d);
        }
    }

    field_items(out, v);

    // FADE: black overlay with ALPHA_BLEND
    {
        const int a = fade_alpha(v);
        GsDraw d;
        d.prim = 6;
        d.abe = true;
        d.alpha = kGsAlphaBlend;
        d.ofx = kOfx;
        d.ofy = kOfyField;
        d.target = field_target(v);
        d.verts = {GsVtx{kOfx, kOfyField, 0, 0, 0, 0, 0, a},
                   GsVtx{kOfx + 20 * kStrip, kOfyField + 3584, 0, 0, 0, 0, 0, a}};
        out.push_back(d);
    }
}

// ------------------------------------------------------------------ frame
void LoadScene::draw(int frame, GsBatch& gs) {
    if (!r_) return;
    if (!fields_cleared_) {
        // The Python model starts from zeroed VRAM: both field buffers are cleared once.
        gs.clear_target(fld140_);
        gs.clear_target(fld210_);
        fields_cleared_ = true;
    }
    const int last = frame + kFieldOffset;
    for (; next_vsync_ <= last; ++next_vsync_) {
        std::vector<GsDraw> list;
        if (next_vsync_ < 181) vsync_list(next_vsync_, list);
        for (const GsDraw& d : list) emit_draw(d, gs);
    }
    if (failed_ && !reported_) {
        reported_ = true;
        log_error("load screen: %s (the frame is drawn with what was decoded)", last_error_.c_str());
    }

    // Presented frame: even rows from field 210 (row y -> output row 2y), odd rows from field 140.
    for (int parity = 0; parity < 2; ++parity) {
        const GpuTexture* field = parity == 0 ? &fld210_ : &fld140_;
        const float flags = 8.0f + (parity ? 16.0f : 0.0f);
        const float W = static_cast<float>(kFbW), H = static_cast<float>(kFbH);
        const GsVertex t1[3] = {{0, 0, 0, 0, 0, 0, 0, 0, flags}, {W, 0, 0, 0, 0, 0, 0, 0, flags},
                                {0, H, 0, 0, 0, 0, 0, 0, flags}};
        const GsVertex t2[3] = {{W, 0, 0, 0, 0, 0, 0, 0, flags}, {0, H, 0, 0, 0, 0, 0, 0, flags},
                                {W, H, 0, 0, 0, 0, 0, 0, flags}};
        gs.add_triangle(out_, field, GsBlend::kNormal, t1);
        gs.add_triangle(out_, field, GsBlend::kNormal, t2);
    }
}
