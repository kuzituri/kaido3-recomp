#include "scenes/rom_art.h"

#include <algorithm>
#include <cmath>

#include "formats/toc.h"
#include "scenes/info_text.h"
#include "scenes/test_run_art.h"

namespace romset {
namespace {

using garage::InfoText;
using garage::TextArg;
using garage::TestRunArt;

// Shared packages
constexpr uint32_t kTocHelp = 19241;
constexpr uint32_t kTocNotice = 19306;    // common OK dialog (instance 6)
constexpr uint32_t kTocAsk = 19307;       // common YES/NO dialog (instance 7)

// ROM SETTING packages (rom_setting.md 6; 19581 and 19599 are not drawn)
constexpr uint32_t kTocBack = 19557;      // 0x152
constexpr uint32_t kTocIcons = 19594;     // 0x16D state 0
constexpr uint32_t kTocGraph = 19595;     // 0x16E graph (all states)
constexpr uint32_t kTocMenu = 19596;      // 0x16F custom menu
constexpr uint32_t kTocKinds = 19597;     // 0x170 kinds popup (4, 5)
constexpr uint32_t kTocParts = 19598;     // 0x171 part list (6)
constexpr uint32_t kTocSlots = 19600;     // 0x173 slot chooser (7..10)

// Sequences
constexpr int kSeqBlink = 0;
constexpr int kSeqArrows = 0x2B;
constexpr int kSeqNoticeIn = 8, kSeqNoticeOut = 9;
constexpr int kSeqPopupIn = 0xA, kSeqPopupOut = 0xB;
constexpr int kSeqBackIn = 0x1EA, kSeqBackLoop = 0x1EB;
constexpr int kSeqIconsIn = 0x236, kSeqIconsOut = 0x237;
constexpr int kSeqGraphIn = 0x238, kSeqGraphLoopLegend = 0x239, kSeqGraphLoopKnob = 0x23A;
constexpr int kSeqMenuIn = 0x23B, kSeqMenuTitle = 0x23C, kSeqMenuOut = 0x23D, kSeqMenuOutExtra = 0x23E;
constexpr int kSeqMenuPopupIn = 0x23F, kSeqMenuPopupOut = 0x240;
constexpr int kSeqKindsIn = 0x241, kSeqKindsOut = 0x242;
constexpr int kSeqPartsIn = 0x243, kSeqPartsOut = 0x244, kSeqPartsDown = 0x245, kSeqPartsUp = 0x246;

// Node properties
constexpr int kPropX = 2, kPropY = 3, kPropSx = 12, kPropAlpha = 15, kPropBank = 23;

// GS geometry (same as HomeArt)
constexpr int32_t kOfx = 27648, kOfyFb0 = 29184;

// Help bar (same as SETTING)
constexpr int kHelpFont = 1, kHelpX = 24, kHelpY = 393;

// Dialog text timing (same as OptionArt)
constexpr int64_t kPopupTexts = 26, kNoticeTexts = 17;
constexpr uint32_t kNoticeText = 17;
constexpr int kLatin = 2;

// Common messages
constexpr uint32_t kMsgYes = 0x2C7, kMsgNo = 0x2C8;
constexpr uint32_t kMsgNumber = 0x326, kMsgSpace = 0x32E;
constexpr uint32_t kMsgSlot = 0xB40;

// Curve RGB colours (rom_setting.md 5.3, 0x3C6BC0)
constexpr int kCurveRgb[5][3] = {
    {192, 0, 0},     // 0 NOW: red
    {0, 128, 0},     // 1 AFTER: green
    {0, 0, 160},     // 2 EMU1: blue
    {192, 96, 0},    // 3 EMU2: orange
    {176, 176, 0},   // 4 EMU3: yellow
};

constexpr double kZoomFactor[5] = {1.0, 0.5, 1.0, 2.0, 1.0};

uint32_t pack_rgb(const int rgb[3]) {
    return (static_cast<uint32_t>(rgb[0]) << 16) | (static_cast<uint32_t>(rgb[1]) << 8) | static_cast<uint32_t>(rgb[2]);
}

// Liang-Barsky segment clipping to [xmin, xmax] x [ymin, ymax].
bool clip_segment(double& x0, double& y0, double& x1, double& y1,
                  double xmin, double ymin, double xmax, double ymax) {
    const double dx = x1 - x0;
    const double dy = y1 - y0;
    double t0 = 0.0, t1 = 1.0;
    auto clip = [&](double p, double q) -> bool {
        if (p == 0.0) return q >= 0.0;
        const double r = q / p;
        if (p < 0.0) {
            if (r > t1) return false;
            if (r > t0) t0 = r;
        } else {
            if (r < t0) return false;
            if (r < t1) t1 = r;
        }
        return true;
    };
    if (!clip(-dx, x0 - xmin) || !clip(dx, xmax - x0) || !clip(-dy, y0 - ymin) || !clip(dy, ymax - y0)) {
        return false;
    }
    const double nx0 = x0 + t0 * dx, ny0 = y0 + t0 * dy;
    const double nx1 = x0 + t1 * dx, ny1 = y0 + t1 * dy;
    x0 = nx0; y0 = ny0; x1 = nx1; y1 = ny1;
    return true;
}

// Smooth curve interpolation (FUN_00142110, rom_setting.md 5.3).
double eval_spline(const float* p, int n, double t) {
    if (n <= 0) return 0.0;
    if (n == 1) return p[0];
    const double nf = static_cast<double>(n - 1);
    const double s = t * nf;
    int i = static_cast<int>(s);
    if (i >= n - 1) i = n - 2;
    if (i < 0) i = 0;
    const double u = s - static_cast<double>(i);

    // Quadratic Lagrange interpolation through (x0,y0), (x1,y1), (x2,y2).
    auto quad = [](double y0, double y1, double y2, double x0, double x1, double x2, double x) {
        const double l0 = ((x - x1) * (x - x2)) / ((x0 - x1) * (x0 - x2));
        const double l1 = ((x - x0) * (x - x2)) / ((x1 - x0) * (x1 - x2));
        const double l2 = ((x - x0) * (x - x1)) / ((x2 - x0) * (x2 - x1));
        return y0 * l0 + y1 * l1 + y2 * l2;
    };

    if (n == 2) return p[0] * (1.0 - u) + p[1] * u;
    if (t < 1.0 / nf) {
        return quad(p[0], p[1], p[2], 0.0, 1.0, 2.0, u);
    }
    if (t + 1.0 / nf > 1.0) {
        const int m = n - 2;
        return quad(p[m - 1], p[m], p[m + 1], -1.0, 0.0, 1.0, s - static_cast<double>(m));
    }
    // Catmull-Rom through p[i-1..i+2]
    const double p0 = p[i - 1], p1 = p[i], p2 = p[i + 1], p3 = p[i + 2];
    const double u2 = u * u, u3 = u2 * u;
    return 0.5 * ((2.0 * p1) + (-p0 + p2) * u + (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) * u2 +
                  (-p0 + 3.0 * p1 - 3.0 * p2 + p3) * u3);
}

std::vector<uint32_t> cat_glyphs(std::vector<uint32_t> a, const std::vector<uint32_t>& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

std::vector<uint32_t> engine_kind_prefix(const home::HomeArt& kit, int type) {
    const uint32_t mid = type == 0 ? 0x9C2u : type == 1 ? 0x9C4u : type == 2 ? 0x9C3u : 0x9C5u;
    return InfoText::message(kit, mid);
}

std::vector<uint32_t> list_title_glyphs(const home::HomeArt& kit, int cat, int eng_type) {
    if (cat >= 1 && cat <= 3) {
        return cat_glyphs(engine_kind_prefix(kit, eng_type), InfoText::message(kit, 0x966u + static_cast<uint32_t>(cat)));
    }
    if (cat == 9) {
        return cat_glyphs(engine_kind_prefix(kit, eng_type), InfoText::message(kit, 0x96Fu));
    }
    return InfoText::message(kit, 0x966u + static_cast<uint32_t>(cat));
}

std::vector<uint32_t> part_row_glyphs(const home::HomeArt& kit, const game::Part& p) {
    const auto lv = InfoText::message(kit, 0x98Eu + static_cast<uint32_t>(p.level));
    if (p.level == 0) return lv;
    uint32_t prefix = 0;
    if (p.cat >= 1 && p.cat <= 3) prefix = 0x9A5u + static_cast<uint32_t>(p.maker);
    else if (p.cat >= 6 && p.cat <= 8) prefix = 0x9AAu + static_cast<uint32_t>(p.maker);
    else if (p.cat == 9 || p.cat == 10 || p.cat == 11) {
        const int sub = (p.cat == 10) ? 0 : (p.cat == 11) ? 1 : p.a;
        prefix = sub == 1 ? 0x9A4u : 0x9A3u;
    }
    if (prefix == 0) return lv;
    return cat_glyphs(cat_glyphs(InfoText::message(kit, prefix), InfoText::message(kit, kMsgSpace)), lv);
}

}  // namespace

bool RomArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : {kTocBack, kTocIcons, kTocGraph, kTocMenu, kTocKinds, kTocParts, kTocSlots, kTocNotice, kTocAsk}) {
        if ((id == kTocNotice || id == kTocAsk) && kit.pk_.count(id) != 0) continue;
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "ROM SETTING package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

double RomArt::blink(const home::HomeArt& kit, int seq, uint32_t obj, int64_t t) {
    const modesel::MotionSeq& sq = kit.seqs_.at(seq);
    return sq.value(obj, kPropAlpha, std::max<int64_t>(t, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
}

bool RomArt::origin(const home::HomeArt& kit, uint32_t pkid, uint32_t part, int gid, double& x, double& y) {
    const UiPackage& pk = kit.pkg(pkid);
    const UiComp* row = pk.comp_of(gid);
    if (row == nullptr) return false;
    for (uint32_t p = row->first; p < row->first + row->n; ++p) {
        if (p == part) return true;
        int type = 0;
        uint32_t idx = 0;
        pk.part(p, type, idx);
        if (type != 1 || !origin(kit, pkid, part, static_cast<int>(pk.groups[idx].id), x, y)) continue;
        x += pk.groups[idx].x;
        y += pk.groups[idx].y;
        return true;
    }
    return false;
}

const UiComp* RomArt::children(const home::HomeArt& kit, uint32_t pkid, uint32_t part_no) {
    const UiPackage& pk = kit.pkg(pkid);
    int type = 0;
    uint32_t idx = 0;
    pk.part(part_no, type, idx);
    return type == 1 ? pk.comp_of(static_cast<int>(pk.groups[idx].id)) : nullptr;
}

void RomArt::mask_children(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, uint32_t part_no, uint32_t mask) {
    const UiComp* row = children(kit, pkid, part_no);
    if (row == nullptr) return;
    for (uint32_t i = 0; i < row->n; ++i) {
        cx.ov[{pkid, row->first + i}][kPropAlpha] = ((mask >> i) & 1u) != 0 ? 1.0 : 0.3;
    }
}

void RomArt::light_children(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, uint32_t part_no, int active_idx, double a) {
    const UiComp* row = children(kit, pkid, part_no);
    if (row == nullptr) return;
    for (uint32_t i = 0; i < row->n; ++i) {
        cx.ov[{pkid, row->first + i}][kPropAlpha] = static_cast<int>(i) == active_idx ? a : 0.0;
    }
}

void RomArt::put_msg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid,
                     const std::vector<TextArg>& args, int bank, int alpha, double dy) {
    double x = 0.0, y = 0.0;
    origin(kit, pk, part, -1, x, y);
    InfoText::put(kit, cx, pk, part, x, y + dy, InfoText::message(kit, mid, args, bank), InfoText::font_of(kit, pk, part), alpha);
}

void RomArt::put_glyphs(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part,
                        const std::vector<uint32_t>& glyphs, int alpha, double dy) {
    double x = 0.0, y = 0.0;
    origin(kit, pk, part, -1, x, y);
    InfoText::put(kit, cx, pk, part, x, y + dy, glyphs, InfoText::font_of(kit, pk, part), alpha);
}

RomArt::GraphScale RomArt::compute_scale(const Rom& v) {
    int ref = 0;
    if (v.zoom == 0 || v.zoom == 4) {
        bool found = false;
        for (int c = 0; c < 5; ++c) {
            if (!v.shown[c] || v.curve[c].n <= 0) continue;
            if (!found) {
                ref = c;
                found = true;
            } else if (v.zoom == 0 && v.curve[c].peak_torque < v.curve[ref].peak_torque) {
                ref = c;
            } else if (v.zoom == 4 && v.curve[c].peak_torque > v.curve[ref].peak_torque) {
                ref = c;
            }
        }
    }
    const Curve& rc = v.curve[ref];
    const double T = rc.peak_torque;
    const double P = rc.peak_ps;
    const double R = rc.redline > 0.0f ? rc.redline : 8000.0;
    const double z = kZoomFactor[std::clamp(v.zoom, 0, 4)];

    GraphScale sc;
    sc.redline = R;
    if (v.zoom == 0 || v.zoom == 4) {
        sc.m0 = (R + 2500.0) * z / 10.0;
        sc.m1 = std::trunc((P + 50.0) / 50.0) * 50.0 * z / 10.0;
        sc.m2 = std::trunc((T / 9.8 + 5.0) / 5.0) * 5.0 * z / 10.0;
    } else {
        if (v.zoom == 1) sc.m0 = (R + 2500.0) / 10.0;
        else if (v.zoom == 2) sc.m0 = (R + 2500.0) * z / 10.0;
        else sc.m0 = 1300.0;
        sc.m1 = std::trunc((P + 100.0) / 50.0) * 50.0 * z / 10.0;
        sc.m2 = std::trunc((T / 9.8 + 10.0) / 5.0) * 5.0 * z / 10.0;
    }
    sc.m0 = std::max(1.0, sc.m0);
    sc.m1 = std::max(1.0, sc.m1);
    sc.m2 = std::max(1.0, sc.m2);
    return sc;
}

void RomArt::draw_segment(home::HomeArt::Ctx& cx, double x0, double y0, double x1, double y1,
                          int r, int g, int b, int a) {
    if (a <= 0) return;
    const double dy_off = prog_dy(true);
    const double dx = x1 - x0;
    const double dy = y1 - y0;
    double qx[4], qy[4];
    // The line is one pixel of a field wide: two lines of the frame.
    if (2.0 * std::fabs(dx) >= std::fabs(dy)) {
        qx[0] = x0; qy[0] = y0 - 1.0;
        qx[1] = x0; qy[1] = y0 + 1.0;
        qx[2] = x1; qy[2] = y1 - 1.0;
        qx[3] = x1; qy[3] = y1 + 1.0;
    } else {
        qx[0] = x0 - 0.5; qy[0] = y0;
        qx[1] = x0 + 0.5; qy[1] = y0;
        qx[2] = x1 - 0.5; qy[2] = y1;
        qx[3] = x1 + 0.5; qy[3] = y1;
    }
    GsVtx V[4];
    for (int i = 0; i < 4; ++i) {
        V[i] = GsVtx{kOfx + gs_q16(qx[i] - 0.5), kOfyFb0 + gs_q16(qy[i] + dy_off), 0, 0, r, g, b, a};
    }
    for (int t = 0; t < 2; ++t) {
        GsDraw d;
        d.prim = 4;
        d.tme = false;
        d.abe = true;
        d.alpha = kGsAlphaBlend;
        d.ofx = kOfx;
        d.ofy = kOfyFb0;
        d.target = cx.fb;
        d.verts = {V[t], V[t + 1], V[t + 2]};
        cx.out->push_back(d);
    }
}

void RomArt::draw_curves(home::HomeArt::Ctx& cx, const Rom& v, const GraphScale& sc) {
    // The scissor of the game: whole pixels, both ends drawn.
    const double clip_left = std::floor(264.0 + 32.0 * 800.0 / sc.m0) - 0.5;
    const double clip_right = std::floor(std::min(264.0 + 32.0 * sc.redline / sc.m0, 584.0)) + 0.5;
    const double clip_top = 48.0;
    const double clip_bottom = 408.0;

    auto draw_one = [&](int c) {
        if (!v.shown[c]) return;
        const Curve& cv = v.curve[c];
        if (cv.n < 2) return;
        const int a = (c == v.sel) ? 0x80 : 0x35;
        const int r = kCurveRgb[c][0], g = kCurveRgb[c][1], b = kCurveRgb[c][2];

        float rpm[32] = {};
        for (int i = 0; i < cv.n; ++i) rpm[i] = static_cast<float>((i + 1) * 400);

        // Torque first, then power (rom_setting.md 5.3).
        for (int pass = 0; pass < 2; ++pass) {
            double px = 0.0, py = 0.0;
            for (int j = 0; j <= cv.n; ++j) {
                const double t = static_cast<double>(j) / static_cast<double>(cv.n);
                const double rv = eval_spline(rpm, cv.n, t);
                const double x = 264.0 + 32.0 * rv / sc.m0;
                double y = 0.0;
                if (pass == 0) {
                    const double tv = eval_spline(cv.torque, cv.n, t);
                    y = 304.0 - 16.0 * (tv / 9.8) / sc.m2;
                } else {
                    const double pv = eval_spline(cv.ps, cv.n, t);
                    y = 368.0 - 32.0 * pv / sc.m1;
                }
                if (j > 0) {
                    double x0 = px, y0 = py, x1 = x, y1 = y;
                    if (clip_segment(x0, y0, x1, y1, clip_left, clip_top, clip_right, clip_bottom)) {
                        draw_segment(cx, x0, y0, x1, y1, r, g, b, a);
                    }
                }
                px = x;
                py = y;
            }
        }
    };

    for (int c = 0; c < 5; ++c) {
        if (c != v.sel) draw_one(c);
    }
    draw_one(v.sel);
}

void RomArt::graph_layer(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Rom& v, const GraphScale& sc) {
    const int64_t L = cx.L;
    const int64_t bt = L - v.back_from;
    // Hold 0x238 at its end so graph, curves, axes and legend are complete from the first picture.
    kit.play_seq(cx, kTocGraph, kSeqGraphIn, kit.seqs_.at(kSeqGraphIn).length, false, true);
    kit.play_seq(cx, kTocGraph, kSeqGraphLoopLegend, bt, true, true);
    kit.play_seq(cx, kTocGraph, kSeqGraphLoopKnob, bt, true, true);

    // Legend highlights (60+k) and swatch shapes (72+k)
    for (int k = 0; k < 5; ++k) {
        const uint32_t uk = static_cast<uint32_t>(k);
        cx.ov[{kTocGraph, 60u + uk}][kPropAlpha] = (k == v.sel) ? 1.0 : 0.0;
        cx.shape_rgb_ov[{kTocGraph, 72u + uk}] = pack_rgb(kCurveRgb[k]);
        cx.ov[{kTocGraph, 72u + uk}][kPropAlpha] = 0.5;
    }

    // Zoom indicator (object 78: sprite id = 30 - zoom)
    cx.frame_ov[{kTocGraph, 78u}] = static_cast<uint32_t>(30 - std::clamp(v.zoom, 0, 4));

    // Set badges (47+k engine, 52+k turbo): 2 -> 23, 1 -> 24, 0 -> hidden
    for (int k = 0; k < 5; ++k) {
        const uint32_t uk = static_cast<uint32_t>(k);
        if (!v.shown[k]) {
            cx.ov[{kTocGraph, 47u + uk}][kPropAlpha] = 0.0;
            cx.ov[{kTocGraph, 52u + uk}][kPropAlpha] = 0.0;
            continue;
        }
        const int eng_m = game::parts_match(v.rec[k].data(), false);
        const int trb_m = game::parts_match(v.rec[k].data(), true);
        if (eng_m == 0) cx.ov[{kTocGraph, 47u + uk}][kPropAlpha] = 0.0;
        else cx.frame_ov[{kTocGraph, 47u + uk}] = eng_m == 2 ? 23u : 24u;
        if (trb_m == 0) cx.ov[{kTocGraph, 52u + uk}][kPropAlpha] = 0.0;
        else cx.frame_ov[{kTocGraph, 52u + uk}] = trb_m == 2 ? 23u : 24u;
    }

    // ROM knob (33) and range light (42): shown only in state 1 (after icons leave)
    const bool show_rom = v.page == Rom::Page::kRomEdit && v.page_out < 0 && L >= v.page_from;
    if (show_rom) {
        const double knob_rpm = v.curve[1].n > 0 ? v.curve[1].torque_rpm : v.curve[0].torque_rpm;
        cx.ov[{kTocGraph, 33u}][kPropX] = 32.0 * knob_rpm / sc.m0 - 2.0;
        const double x_min = 32.0 * v.rom_range_min_rpm / sc.m0;
        const double x_max = 32.0 * v.rom_range_max_rpm / sc.m0;
        cx.ov[{kTocGraph, 42u}][kPropX] = x_min;
        cx.ov[{kTocGraph, 42u}][kPropSx] = 2.0 * (v.rom_range_max_rpm - v.rom_range_min_rpm) / sc.m0;
        (void)x_max;
    } else {
        cx.ov[{kTocGraph, 33u}][kPropAlpha] = 0.0;
        cx.ov[{kTocGraph, 42u}][kPropAlpha] = 0.0;
    }

    kit.walk(cx, kTocGraph, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // Axis numbers (rom_setting.md 5.2)
    const auto put_axis = [&](uint32_t part, int value) {
        double x = 0.0, y = 0.0;
        origin(kit, kTocGraph, part, -1, x, y);
        InfoText::put(kit, cx, kTocGraph, part, x, y, InfoText::message(kit, kMsgNumber, {value}), InfoText::kNarrow);
    };
    for (int i = 0; i < 6; ++i) {
        const int rpm_h = static_cast<int>(2.0 * i * sc.m0 + 0.5) / 100;
        put_axis(10u + static_cast<uint32_t>(i), rpm_h);
        const int trq = static_cast<int>(2.0 * i * sc.m2 + 0.5);
        put_axis(21u - static_cast<uint32_t>(i), trq);
    }
    for (int i = 1; i <= 10; ++i) {
        const int ps = static_cast<int>(i * sc.m1 + 0.5);
        put_axis(9u - static_cast<uint32_t>(i - 1), ps);
    }

    // Curves immediately after 19595's walk.
    draw_curves(cx, v, sc);
}

void RomArt::icons_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Rom& v, bool leaving) {
    const int64_t L = cx.L;
    kit.play_seq(cx, kTocIcons, kSeqIconsIn, L - v.page_from, false, true);
    if (leaving && v.page_out >= 0) kit.play_seq(cx, kTocIcons, kSeqIconsOut, L - v.page_out, false, true);
    mask_children(kit, cx, kTocIcons, 11, 3u);
    const bool open = !leaving && v.page == Rom::Page::kIcons && v.steady(L) && v.leave < 0;
    const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
    light_children(kit, cx, kTocIcons, 12, open ? v.d1 : -1, bl);
    kit.walk(cx, kTocIcons, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (open) put_msg(kit, cx, kTocIcons, 8, 0xB21u + static_cast<uint32_t>(v.d1));
}

void RomArt::menu_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Rom& v, bool popup_open) {
    const int64_t L = cx.L;
    if (popup_open) {
        // 3 -> 4/5: nine icons scaled out, title and name plate 32 px higher.
        kit.play_seq(cx, kTocMenu, kSeqMenuIn, kit.seqs_.at(kSeqMenuIn).length, false, true);
        kit.play_seq(cx, kTocMenu, kSeqMenuOut, kit.seqs_.at(kSeqMenuOut).length, false, true);
        kit.play_seq(cx, kTocMenu, kSeqMenuPopupIn, kit.seqs_.at(kSeqMenuPopupIn).length, false, true);
        light_children(kit, cx, kTocMenu, 33, -1, 0.0);
    } else {
        const int64_t in_t = L - v.page_from;
        kit.play_seq(cx, kTocMenu, kSeqMenuIn, in_t, false, true);
        const bool from_kinds = v.prev == Rom::Page::kEngineKinds || v.prev == Rom::Page::kTurboKinds;
        kit.play_seq(cx, kTocMenu, kSeqMenuTitle, from_kinds ? kit.seqs_.at(kSeqMenuTitle).length : in_t, false, true);   // the title stayed
        if (from_kinds) {
            kit.play_seq(cx, kTocMenu, kSeqMenuPopupOut, in_t, false, true);
        }
        if (v.page_out >= 0) {
            kit.play_seq(cx, kTocMenu, kSeqMenuOut, L - v.page_out, false, true);
            if (v.next == Rom::Page::kEngineKinds || v.next == Rom::Page::kTurboKinds) {
                kit.play_seq(cx, kTocMenu, kSeqMenuPopupIn, L - v.page_out, false, true);
            } else {
                kit.play_seq(cx, kTocMenu, kSeqMenuOutExtra, L - v.page_out, false, true);
            }
        }
        mask_children(kit, cx, kTocMenu, 32, v.menu_mask);
        const bool open = v.page == Rom::Page::kMenu && v.steady(L);   // no light under a dialog
        const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
        light_children(kit, cx, kTocMenu, 33, open ? v.d2 : -1, bl);
    }
    kit.walk(cx, kTocMenu, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    const auto kinds = [](Rom::Page p) { return p == Rom::Page::kEngineKinds || p == Rom::Page::kTurboKinds; };
    const bool sliding = v.page == Rom::Page::kMenu && (v.page_out >= 0 ? kinds(v.next) : kinds(v.prev) && !v.steady(L));
    if (popup_open) {
        const uint32_t title = (v.page == Rom::Page::kEngineKinds) ? 0xB25u : 0xB28u;
        put_msg(kit, cx, kTocMenu, 29, title, {}, 0, 128, -32.0);
    } else if (sliding) {   // the name goes with its bar
        const bool up = v.page_out >= 0;
        const modesel::MotionSeq& sq = kit.seqs_.at(up ? kSeqMenuPopupIn : kSeqMenuPopupOut);
        const int64_t t = std::clamp<int64_t>(L - (up ? v.page_out : v.page_from), 0, sq.length);
        const double y0 = kit.box(kTocMenu, 29).y;
        put_msg(kit, cx, kTocMenu, 29, 0xB25u + static_cast<uint32_t>(v.d2), {}, 0, 128, sq.value(29, kPropY, t, y0) - y0);
    } else if ((v.page == Rom::Page::kMenu && v.steady(L)) || (Rom::is_dialog(v.page) && v.page_out < 0)) {
        put_msg(kit, cx, kTocMenu, 29, 0xB25u + static_cast<uint32_t>(v.d2));
    }
}

void RomArt::kinds_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Rom& v) {
    const int64_t L = cx.L;
    kit.play_seq(cx, kTocKinds, kSeqKindsIn, L - v.page_from, false, true);
    if (v.page_out >= 0) kit.play_seq(cx, kTocKinds, kSeqKindsOut, L - v.page_out, false, true);
    const bool open = v.steady(L);
    const int cur = v.page == Rom::Page::kEngineKinds ? v.d3 : v.d4;
    const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
    light_children(kit, cx, kTocKinds, 28, open ? cur : -1, bl);
    kit.walk(cx, kTocKinds, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!open) return;
    const uint32_t base_msg = v.page == Rom::Page::kEngineKinds ? 0x967u : 0x96Cu;
    for (uint32_t i = 0; i < 3; ++i) put_msg(kit, cx, kTocKinds, i, base_msg + i);
}

void RomArt::part_list_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Rom& v, const RomData& data, bool under_dlg) {
    const int64_t L = cx.L;
    const bool scrolling = !under_dlg && v.scrolling(L);
    const bool open = (under_dlg && v.page_out < 0) || v.steady(L);
    if (!under_dlg) {
        kit.play_seq(cx, kTocParts, kSeqPartsIn, L - v.page_from, false, true);
        if (v.page_out >= 0) kit.play_seq(cx, kTocParts, kSeqPartsOut, L - v.page_out, false, true);
        if (scrolling) {
            kit.play_seq(cx, kTocParts, v.list_scroll_dir > 0 ? kSeqPartsDown : kSeqPartsUp, L - v.list_scroll_from, false, true);
        }
    } else {
        kit.play_seq(cx, kTocParts, kSeqPartsIn, kit.seqs_.at(kSeqPartsIn).length, false, true);
        if (v.page_out >= 0) kit.play_seq(cx, kTocParts, kSeqPartsOut, L - v.page_out, false, true);
    }

    const int n = static_cast<int>(v.list_ids.size());
    const int top = scrolling ? v.list_prev_top : v.list_top;
    const int vis_rows = scrolling ? 6 : 5;
    const int local_cur = v.list_cursor - v.list_top;
    const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
    light_children(kit, cx, kTocParts, 101, open && !under_dlg && n > 0 ? local_cur : -1, bl);

    // Rows without a part are not there; the sixth only while the list moves.
    for (int r = scrolling ? 6 : std::min(n, 5); r < 6; ++r) {
        if (const UiComp* plates = children(kit, kTocParts, 102); plates != nullptr && static_cast<uint32_t>(r) < plates->n) cx.ov[{kTocParts, plates->first + r}][kPropAlpha] = 0.0;
        cx.ov[{kTocParts, 46u + static_cast<uint32_t>(r)}][kPropAlpha] = 0.0;
    }

    // A list opened from the kinds page gets its marks with the texts.
    if (!open && !scrolling && v.prev != Rom::Page::kMenu) {
        for (uint32_t r = 0; r < 6; ++r) cx.ov[{kTocParts, 46u + r}][kPropAlpha] = 0.0;
    }

    // Up / down arrows (obj 2 / 3)
    const double abl = blink(kit, kSeqArrows, 2, L - v.arrow_from);
    cx.ov[{kTocParts, 2u}][kPropAlpha] = (open && v.list_top > 0) ? abl : 0.0;
    cx.ov[{kTocParts, 3u}][kPropAlpha] = (open && v.list_top + 5 < n) ? abl : 0.0;

    // Row plates and curve markers (46+r -> object 10+6r+k; k=1 tests committed)
    for (int r = 0; r < 6; ++r) {
        const int idx = top + r;
        const bool exists = r < vis_rows && idx >= 0 && idx < n;
        for (int k = 0; k < 5; ++k) {
            const uint32_t obj = static_cast<uint32_t>(10 + 6 * r + k);
            bool show_mark = false;
            if (exists && v.shown[k] && data.valid) {
                const game::Part p = data.parts.part(v.list_ids[static_cast<size_t>(idx)]);
                const uint8_t* rec_ptr = (k == 1) ? v.committed.data() : v.rec[k].data();
                show_mark = data.parts.installed(rec_ptr, p);
            }
            cx.ov[{kTocParts, obj}][kPropAlpha] = show_mark ? 1.0 : 0.0;
        }
    }

    kit.walk(cx, kTocParts, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!open && !scrolling) return;

    const int eng_type = v.rec[0][0x0A];
    put_glyphs(kit, cx, kTocParts, 96, list_title_glyphs(kit, v.list_cat, eng_type));
    if (!data.valid) return;
    for (int r = 0; r < vis_rows; ++r) {
        const int idx = top + r;
        if (idx < 0 || idx >= n) continue;
        const game::Part p = data.parts.part(v.list_ids[static_cast<size_t>(idx)]);
        put_glyphs(kit, cx, kTocParts, 4u + static_cast<uint32_t>(r), part_row_glyphs(kit, p));
    }
}

void RomArt::slot_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Rom& v, bool under_dlg) {
    const int64_t L = cx.L;
    const Rom::Page sp = under_dlg ? v.under : v.page;
    if (!under_dlg) {
        kit.play_seq(cx, kTocSlots, kSeqKindsIn, L - v.page_from, false, true);
        if (v.page_out >= 0) kit.play_seq(cx, kTocSlots, kSeqKindsOut, L - v.page_out, false, true);
    } else {
        kit.play_seq(cx, kTocSlots, kSeqKindsIn, kit.seqs_.at(kSeqKindsIn).length, false, true);
        if (v.page_out >= 0) kit.play_seq(cx, kTocSlots, kSeqKindsOut, L - v.page_out, false, true);
    }

    // Header sprite 27: picture 0 SAVE, 1 PUT, 2 ERASE
    cx.frame_ov[{kTocSlots, 27u}] = sp == Rom::Page::kSaveSlot ? 0u : sp == Rom::Page::kPutSlot ? 1u : 2u;

    const uint32_t sm = v.slot_mask();
    mask_children(kit, cx, kTocSlots, 28, sm);
    const bool open = (under_dlg && v.page_out < 0) || v.steady(L);
    const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
    light_children(kit, cx, kTocSlots, 29, open && !under_dlg ? v.e4 : -1, bl);
    kit.walk(cx, kTocSlots, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!open) return;

    for (int i = 0; i < 3; ++i) {
        const int a = ((sm >> i) & 1u) != 0 ? 128 : 38;
        put_msg(kit, cx, kTocSlots, static_cast<uint32_t>(i), kMsgSlot, {i + 1}, 0, a);
    }
}

// Text kind 34: the lines stand in the middle of the box, each one centred.
void RomArt::question(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid, const std::vector<TextArg>& args) {
    constexpr int kLine = 22;
    double x = 0.0, y = 0.0;
    origin(kit, pk, part, -1, x, y);
    const home::HomeArt::Box b = kit.box(pk, part);
    std::vector<InfoText::Glyphs> lines(1);
    for (uint32_t c : InfoText::message(kit, mid, args)) {
        if (c == InfoText::kBreak) lines.emplace_back();
        else lines.back().push_back(c);
    }
    y += (b.h - kLine * static_cast<int>(lines.size())) / 2;
    for (const InfoText::Glyphs& line : lines) {
        InfoText::put(kit, cx, pk, part, x + std::floor((b.w - InfoText::width(kit, line, InfoText::kBig)) / 2.0), y, line, InfoText::kBig);
        y += kLine;
    }
}

void RomArt::dialog_layer(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Rom& v) {
    const bool ok_only = Rom::is_ok_only_dialog(v.page);
    const uint32_t pk = ok_only ? kTocNotice : kTocAsk;
    const bool leaving = v.dlg_out >= 0;
    const int64_t c = cx.L - (leaving ? v.dlg_out : v.dlg_from);
    kit.play_seq(cx, pk, ok_only ? (leaving ? kSeqNoticeOut : kSeqNoticeIn) : (leaving ? kSeqPopupOut : kSeqPopupIn), c, false);
    const bool texts = !leaving && c >= (ok_only ? kNoticeTexts : kPopupTexts);
    if (!ok_only) {
        const double bl = blink(kit, kSeqBlink, 0, cx.L - v.blink_from);
        for (int i = 0; i < 2; ++i) {
            cx.ov[{pk, 8u + static_cast<uint32_t>(i)}][kPropAlpha] = (texts && v.ask == i) ? bl : 0.0;
        }
    }
    kit.walk(cx, pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!texts) return;

    TestRunArt::Boxes boxes;
    TestRunArt::collect_boxes(kit, pk, -1, 0.0, 0.0, boxes);

    uint32_t msg = 0;
    std::vector<TextArg> args;
    switch (v.page) {
    case Rom::Page::kRomConfirm: msg = 0xB38u; break;
    case Rom::Page::kOverwrite: msg = 0xB3Cu; args = {v.e4 + 1}; break;
    case Rom::Page::kAdjustConfirm: msg = 0xB49u; args = {kit.msg(0xB44u + static_cast<uint32_t>(v.sel))}; break;
    case Rom::Page::kAdjustDone: msg = 0xB4Bu; args = {kit.msg(0xB44u + static_cast<uint32_t>(v.sel))}; break;
    case Rom::Page::kNowSelected: msg = 0xB4Au; break;
    case Rom::Page::kLeaveCustom: msg = 0xB44u; break;
    case Rom::Page::kTurboTooLow: msg = 0xB43u; args = {kit.msg(0x98Eu + static_cast<uint32_t>(v.committed[0x12]))}; break;
    case Rom::Page::kTurboChange: msg = 0xB42u; break;
    default: break;
    }

    if (ok_only) {
        question(kit, cx, pk, kNoticeText, msg, args);
    } else {
        TestRunArt::text_at(kit, cx, pk, boxes, 0, kMsgYes, kLatin);
        TestRunArt::text_at(kit, cx, pk, boxes, 1, kMsgNo, kLatin);
        question(kit, cx, pk, 35u, msg, args);
    }
}

void RomArt::draw(const home::HomeArt& kit, int64_t L, const Rom& v, const RomData& data,
                  const GpuTexture& fb, std::vector<GsDraw>& out) {
    const int64_t gone = v.leave >= 0 ? std::max<int64_t>(L - v.leave, 0) : 0;
    if (L < v.first || gone >= kFadeOut) return;

    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.show = true;
    cx.fb = &fb;
    cx.out = &out;

    // 1. 19557 backdrop
    const int64_t bt = L - v.back_from;
    kit.play_seq(cx, kTocBack, kSeqBackIn, bt, false, true);
    kit.play_seq(cx, kTocBack, kSeqBackLoop, bt, true, true);
    kit.walk(cx, kTocBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // 2. 19595 graph + curves right after its walk
    const GraphScale sc = compute_scale(v);
    graph_layer(kit, cx, v, sc);

    // 3. Page package(s)
    const bool on_dlg = Rom::is_dialog(v.page);
    const Rom::Page active = on_dlg ? v.under : v.page;
    switch (active) {
    case Rom::Page::kIcons:
        icons_page(kit, cx, v, v.page_out >= 0);
        break;
    case Rom::Page::kRomEdit:
    case Rom::Page::kRomConfirm:
        break;
    case Rom::Page::kMenu:
        menu_page(kit, cx, v, false);
        break;
    case Rom::Page::kEngineKinds:
    case Rom::Page::kTurboKinds:
        menu_page(kit, cx, v, true);
        kinds_page(kit, cx, v);
        break;
    case Rom::Page::kPartList:
        part_list_page(kit, cx, v, data, on_dlg);
        break;
    case Rom::Page::kSaveSlot:
    case Rom::Page::kEraseSlot:
    case Rom::Page::kPutSlot:
        slot_page(kit, cx, v, on_dlg);
        break;
    default:
        break;
    }

    // 4. Help bar (no top status header 19301)
    cx.ov[{kTocHelp, 0}][kPropBank] = 2.0;   // SELECT / SHORT CUT MENU grey
    kit.help_panel(cx);
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);

    const uint32_t help_msg = v.help_bar_msg();
    if (help_msg != 0) {
        const bool slot = help_msg == 0xB3Bu || help_msg == 0xB3Du || help_msg == 0xB3Eu;
        int pen = kHelpX;
        for (uint32_t c : slot ? InfoText::message(kit, help_msg, {v.e4 + 1}) : kit.msg(help_msg)) {
            const uint32_t code = c & 0xFFFF;
            kit.emit_glyph(cx, kit.cell_texture(kHelpFont, code, 0), pen, kHelpY, 128);
            pen += code < 130 ? 11 : 22;
        }
    }

    // 5. Dialog last, background not darkened
    if (on_dlg) dialog_layer(kit, cx, v);

    // 6. Screen fades (20 in, 40 out)
    if (L - v.first < kFadeInLen) kit.emit_black(cx, static_cast<int>(128 * (kFadeInLen - (L - v.first)) / kFadeInLen));
    if (gone > 0) kit.emit_black(cx, static_cast<int>(128 * gone / kFadeOut));
}

}  // namespace romset
