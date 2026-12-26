#include "scenes/dress_up_art.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

#include "formats/toc.h"
#include "game/dress_up.h"
#include "scenes/day_shop_art.h"
#include "scenes/info_text.h"
#include "scenes/parts_art.h"
#include "scenes/test_run_art.h"

namespace dressup {
namespace {

using garage::InfoText;
using garage::TextArg;
using garage::TestRunArt;
using partslib::PartsArt;
using Glyphs = InfoText::Glyphs;

// Package TOC ids (dress_up_shop.md 1, 7).
constexpr uint32_t kTocHeader = 19301;
constexpr uint32_t kTocHelp = 19241;
constexpr uint32_t kTocCarTop = 19304;   // figures at the top right
constexpr uint32_t kTocNotice = 19306;      // inst 6
constexpr uint32_t kTocAsk = 19307;         // inst 7

constexpr uint32_t kTocBg = 19390;          // inst 0xB2
constexpr uint32_t kTocTop = 19392;         // inst 0xB4
constexpr uint32_t kTocSheetMenu = 19674;   // inst 0xBE
constexpr uint32_t kTocColourMenu = 19629;  // inst 0xB9

constexpr uint32_t kTocEdBg = 19675;        // inst 0xBF
constexpr uint32_t kTocCatHdr = 19681;      // inst 0xC0
constexpr uint32_t kTocList = 19677;        // inst 0xC1
constexpr uint32_t kTocFrame = 19678;       // inst 0xC2
constexpr uint32_t kTocSide0 = 19679;       // inst 0xC3
constexpr uint32_t kTocSide1 = 19680;       // inst 0xC4
constexpr uint32_t kTocInspSide0 = 19687;   // inst 0xC5
constexpr uint32_t kTocInspSide1 = 19688;   // inst 0xC6
constexpr uint32_t kTocSetTitle = 19682;    // inst 0xC7

constexpr uint32_t kTocStrip = 19684;       // inst 0xC8
constexpr uint32_t kTocOverwrite = 19683;   // inst 0xC9
constexpr uint32_t kTocPicker = 19685;      // inst 0xCA
constexpr uint32_t kTocFullCar = 19686;     // inst 0xCB

constexpr uint32_t kPackages[] = {
    kTocCarTop, kTocNotice, kTocAsk,
    kTocBg, kTocTop, kTocSheetMenu, kTocColourMenu,
    kTocEdBg, kTocCatHdr, kTocList, kTocFrame,
    kTocSide0, kTocSide1, kTocInspSide0, kTocInspSide1, kTocSetTitle,
    kTocStrip, kTocOverwrite, kTocPicker, kTocFullCar,
};

// Sequences (dress_up_shop.md 7).
constexpr int kSeqBlink = 0, kSeqRowPulse = 0x2C1;
constexpr int kSeqNoticeIn = 0x8, kSeqNoticeOut = 0x9;
constexpr int kSeqAskIn = 0xA, kSeqAskOut = 0xB;
constexpr int kSeqBgIn = 0x71, kSeqBgLoop = 0x72;
constexpr int kSeqTopIn = 0x75, kSeqTopReturn = 0x76, kSeqTopOut = 0x77;
constexpr int kSeqSheetMenuIn = 0x78, kSeqSheetMenuOut = 0x79;
constexpr int kSeqStickerMenuIn = 0x2AF, kSeqStickerMenuOut = 0x2B0;
constexpr int kSeqColourMenuIn = 0x2BC, kSeqColourMenuOut = 0x2BD;
constexpr int kSeqEdBgIn = 0x307, kSeqEdBgLoop = 0x308;
constexpr int kSeqCatHdrIn = 0x309, kSeqSideTo1 = 0x30A, kSeqSideTo0 = 0x30B;
constexpr int kSeqListIn = 0x30C, kSeqListDown = 0x30D, kSeqListUp = 0x30E;
constexpr int kSeqLayerR = 0x30F, kSeqLayerL = 0x310, kSeqListLoop = 0x311;
constexpr int kSeqFrameIn = 0x312, kSeqFrameOut = 0x313;
constexpr int kSeqSide0In = 0x314, kSeqSide0Out = 0x315, kSeqSide0Attach = 0x316;
constexpr int kSeqSide1In = 0x317, kSeqSide1Out = 0x318, kSeqSide1Attach = 0x319;
constexpr int kSeqInspSide0In = 0x392, kSeqInspSide0Out = 0x393;
constexpr int kSeqInspSide1In = 0x394, kSeqInspSide1Out = 0x395;
constexpr int kSeqSetTitleIn = 0x31A;
constexpr int kSeqFullCarIn = 0x8F;
constexpr int kSeqPickerIn = 0x31F, kSeqPickerOut = 0x320;
constexpr int kSeqStripIn = 0x31D, kSeqStripOut = 0x31E;
constexpr int kSeqOverwriteIn = 0x31B, kSeqOverwriteOut = 0x31C;

// Node properties.
constexpr int kPropX = 2, kPropY = 3, kPropSx = 12, kPropSy = 13, kPropAlpha = 15, kPropBank = 23;
constexpr int kFontKanji = 1, kLatin = 2;
constexpr int kHelpX = 24, kHelpY = 393;
constexpr int kDarkBlueBank = 4;
constexpr int kDimAlpha = 38;  // 0.3 * 128

// Messages (dress_up_shop.md 4).
constexpr uint32_t kMsgYes = 0x2C7, kMsgNo = 0x2C8;
constexpr uint32_t kMsgSpace = 0x32E;
constexpr uint32_t kMsgPriceWord = 0x3BD;
constexpr uint32_t kMsgTopLabel0 = 0xBE8;
constexpr uint32_t kMsgSheetMenu0 = 0xBEE;
constexpr uint32_t kMsgColourMenu0 = 0xC82, kMsgColourSuffix = 0xC8B;
constexpr uint32_t kMsgCatName0 = 0xC0F;
constexpr uint32_t kMsgCounter = 0xC60;
constexpr uint32_t kMsgNumber = 0x326;
constexpr uint32_t kMsgStrip0 = 0xBF7;
constexpr uint32_t kMsgOverwrite0 = 0xC03, kMsgOverwriteDesc0 = 0xC05;
constexpr uint32_t kMsgNormal = 0xBFF, kMsgLuster = 0xC00;

Glyphs concat(Glyphs a, const Glyphs& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

bool is_set_state(State s) {
    return s == State::kSetStamp || s == State::kSetStripMenu || s == State::kOverwrite ||
           s == State::kLusterSet || s == State::kViewSet || s == State::kSetAskStripAll ||
           s == State::kSetAskInitAll || s == State::kAskAttachSet || s == State::kAskAbortSet;
}

bool is_strip_state(State s) {
    return s == State::kStripMenu || s == State::kSetStripMenu ||
           s == State::kAskStripLayer || s == State::kAskStripAll ||
           s == State::kAskInitLayer || s == State::kAskInitAll ||
           s == State::kSetAskStripAll || s == State::kSetAskInitAll;
}

bool is_overlay_state(State s) {
    return s == State::kPicker || s == State::kStripMenu || s == State::kSetStripMenu ||
           s == State::kOverwrite || DressUp::is_popup_state(s);
}

void hsv_to_rgb(int h_deg, int s255, int v255, int& r, int& g, int& b) {
    const double h = static_cast<double>(((h_deg % 360) + 360) % 360) / 60.0;
    const double s = std::clamp(s255, 0, 255) / 255.0;
    const double v = std::clamp(v255, 0, 255) / 255.0;
    const double c = v * s;
    const double x = c * (1.0 - std::abs(std::fmod(h, 2.0) - 1.0));
    const double m = v - c;
    double rf = 0.0, gf = 0.0, bf = 0.0;
    if (h < 1.0) { rf = c; gf = x; }
    else if (h < 2.0) { rf = x; gf = c; }
    else if (h < 3.0) { gf = c; bf = x; }
    else if (h < 4.0) { gf = x; bf = c; }
    else if (h < 5.0) { rf = x; bf = c; }
    else { rf = c; bf = x; }
    r = std::clamp(static_cast<int>(std::lround((rf + m) * 255.0)), 0, 255);
    g = std::clamp(static_cast<int>(std::lround((gf + m) * 255.0)), 0, 255);
    b = std::clamp(static_cast<int>(std::lround((bf + m) * 255.0)), 0, 255);
}

}  // namespace

// Helpers that use the private walkers of HomeArt.
struct DressUpArt::Util {
// Header (day, money) and optional help bar; SELECT / SHORT CUT MENU is always greyed here.
static void draw_header_and_help(const home::HomeArt& kit, home::HomeArt::Ctx& cx, bool with_header,
                          bool with_help, bool with_strip, uint32_t help) {
    if (with_header) {
        kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        kit.cp_text(cx);
    }
    if (!with_help) return;
    kit.help_panel(cx, with_strip ? home::HomeArt::HelpBar::kOpen : home::HomeArt::HelpBar::kClosed);
    cx.ov[{kTocHelp, 0u}][kPropBank] = 2.0;  // SELECT / SHORT CUT MENU greyed
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    if (with_strip && help != 0 && help != kMsgSpace) {
        int pen = kHelpX;
        for (uint32_t code : kit.msg(help)) {
            kit.emit_glyph(cx, kit.cell_texture(kFontKanji, code, 0), pen, kHelpY, 128);
            pen += code < 130 ? 11 : 22;
        }
    }
}

// Emits a horizontal Gouraud-shaded gradient quad from rgb0 (left) to rgb1 (right).
static void emit_gradient_bar(home::HomeArt::Ctx& cx, double x0, double y0, double w, double h,
                       const int rgb0[3], const int rgb1[3], int alpha128) {
    if (alpha128 <= 0 || w <= 0.0 || h <= 0.0) return;
    constexpr int kSteps = 4;
    const int32_t ofx = 0x6C00;
    const int32_t ofy = 0x7200;
    for (int i = 0; i < kSteps; ++i) {
        const double t0 = static_cast<double>(i) / kSteps;
        const double t1 = static_cast<double>(i + 1) / kSteps;
        const auto mix = [&](int c, double t) {
            return std::clamp(static_cast<int>(std::lround(rgb0[c] + (rgb1[c] - rgb0[c]) * t)), 0, 255);
        };
        const int r0 = mix(0, t0), g0 = mix(1, t0), b0 = mix(2, t0);
        const int r1 = mix(0, t1), g1 = mix(1, t1), b1 = mix(2, t1);
        const int32_t vx0 = ofx + gs_q16(x0 + w * t0 - 0.5);
        const int32_t vx1 = ofx + gs_q16(x0 + w * t1 - 0.5);
        const int32_t vy0 = ofy + gs_q16(y0 + prog_dy(true));
        const int32_t vy1 = ofy + gs_q16(y0 + h + prog_dy(true));
        const GsVtx V[4] = {
            {vx0, vy0, 0, 0, r0, g0, b0, alpha128},
            {vx0, vy1, 0, 0, r0, g0, b0, alpha128},
            {vx1, vy0, 0, 0, r1, g1, b1, alpha128},
            {vx1, vy1, 0, 0, r1, g1, b1, alpha128},
        };
        for (int t = 0; t < 2; ++t) {
            GsDraw d;
            d.prim = 4;
            d.tme = false;
            d.abe = true;
            d.iip = true;
            d.alpha = 0x44;  // normal alpha blend
            d.ofx = ofx;
            d.ofy = ofy;
            d.target = cx.fb;
            d.verts = {V[t], V[t + 1], V[t + 2]};
            cx.out->push_back(std::move(d));
        }
    }
}

static void put_sheet_row(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t box,
                   const game::SheetName& sn, int bank) {
    double x = 0.0, y = 0.0;
    PartsArt::origin(kit, cx, kTocList, box, -1, x, y);
    std::vector<TextArg> args;
    for (int i = 0; i < sn.args; ++i) args.push_back(sn.arg[i]);
    InfoText::put(kit, cx, kTocList, box, x, y, InfoText::message(kit, sn.msg, args, bank), InfoText::kNarrow);
}
};

bool DressUpArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : kPackages) {
        if (kit.pk_.count(id) != 0) continue;
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "DRESS UP SHOP package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

void DressUpArt::fill_lengths(const home::HomeArt& kit, SeqLens& lens) {
    const auto len = [&](int seq, int64_t fb) {
        const auto it = kit.seqs_.find(seq);
        return it != kit.seqs_.end() ? static_cast<int64_t>(it->second.length) : fb;
    };
    lens.bg_in = len(kSeqBgIn, lens.bg_in);
    lens.bg_loop = len(kSeqBgLoop, lens.bg_loop);
    lens.top_in = len(kSeqTopIn, lens.top_in);
    lens.top_out = len(kSeqTopOut, lens.top_out);
    lens.sheet_menu_in = len(kSeqSheetMenuIn, lens.sheet_menu_in);
    lens.sheet_menu_out = len(kSeqSheetMenuOut, lens.sheet_menu_out);
    lens.sticker_menu_in = len(kSeqStickerMenuIn, lens.sticker_menu_in);
    lens.sticker_menu_out = len(kSeqStickerMenuOut, lens.sticker_menu_out);
    lens.colour_menu_in = len(kSeqColourMenuIn, lens.colour_menu_in);
    lens.colour_menu_out = len(kSeqColourMenuOut, lens.colour_menu_out);
    lens.ed_bg_in = len(kSeqEdBgIn, lens.ed_bg_in);
    lens.ed_bg_loop = len(kSeqEdBgLoop, lens.ed_bg_loop);
    lens.cat_hdr_in = len(kSeqCatHdrIn, lens.cat_hdr_in);
    lens.cat_side_opt = len(kSeqSideTo1, lens.cat_side_opt);
    lens.list_in = len(kSeqListIn, lens.list_in);
    lens.list_layer_l = len(kSeqLayerR, lens.list_layer_l);
    lens.list_layer_r = len(kSeqLayerL, lens.list_layer_r);
    lens.list_loop = len(kSeqListLoop, lens.list_loop);
    lens.list_scroll = len(kSeqListDown, lens.list_scroll);
    lens.frame_in = len(kSeqFrameIn, lens.frame_in);
    lens.frame_out = len(kSeqFrameOut, lens.frame_out);
    lens.side0_in = len(kSeqSide0In, lens.side0_in);
    lens.side0_out = len(kSeqSide0Out, lens.side0_out);
    lens.side0_attach = len(kSeqSide0Attach, lens.side0_attach);
    lens.side1_in = len(kSeqSide1In, lens.side1_in);
    lens.side1_out = len(kSeqSide1Out, lens.side1_out);
    lens.side1_attach = len(kSeqSide1Attach, lens.side1_attach);
    lens.insp_side0_in = len(kSeqInspSide0In, lens.insp_side0_in);
    lens.insp_side0_out = len(kSeqInspSide0Out, lens.insp_side0_out);
    lens.insp_side1_in = len(kSeqInspSide1In, lens.insp_side1_in);
    lens.insp_side1_out = len(kSeqInspSide1Out, lens.insp_side1_out);
    lens.set_title_in = len(kSeqSetTitleIn, lens.set_title_in);
    lens.full_car_in = len(kSeqFullCarIn, lens.full_car_in);
    lens.picker_in = len(kSeqPickerIn, lens.picker_in);
    lens.picker_out = len(kSeqPickerOut, lens.picker_out);
    lens.strip_in = len(kSeqStripIn, lens.strip_in);
    lens.strip_out = len(kSeqStripOut, lens.strip_out);
    lens.overwrite_in = len(kSeqOverwriteIn, lens.overwrite_in);
    lens.overwrite_out = len(kSeqOverwriteOut, lens.overwrite_out);
    lens.notice_in = len(kSeqNoticeIn, lens.notice_in);
    lens.notice_out = len(kSeqNoticeOut, lens.notice_out);
    lens.ask_in = len(kSeqAskIn, lens.ask_in);
    lens.ask_out = len(kSeqAskOut, lens.ask_out);
}

void DressUpArt::draw_menus(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                            const DressUp& v, const SeqLens& lens, bool under_dlg) {
    const State active = DressUp::is_popup_state(v.state) ? v.under : v.state;
    const int64_t c = std::max<int64_t>(L - v.first, 0);
    const double bl = PartsArt::blink(kit, kSeqBlink, 0, L - v.blink_from);

    // 19390 backdrop: 0x71 in once when the shop opens, 0x72 loop.
    kit.play_seq(cx, kTocBg, kSeqBgIn, c, false, true);
    kit.play_seq(cx, kTocBg, kSeqBgLoop, c, true, true);
    kit.walk(cx, kTocBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // 19392 top menu: stays as title + label bar in states 1 and 3.
    const int top_cur = std::clamp(v.top_cursor, 0, 2);
    if (active == State::kTop) {
        const bool leaving = v.state == State::kTop && v.state_out >= 0;
        const int64_t tt = std::max<int64_t>(L - (leaving ? v.state_out : v.state_from), 0);
        if (leaving) {
            kit.play_seq(cx, kTocTop, kSeqTopOut, tt, false, true);
        } else {
            // 0x76 (title and label bar) plays with 0x75 (cards) when a sub menu closes.
            if (v.prev == State::kSheetMenu || v.prev == State::kColourMenu) {
                kit.play_seq(cx, kTocTop, kSeqTopReturn, tt, false, true);
            }
            kit.play_seq(cx, kTocTop, kSeqTopIn, tt, false, true);
        }
        const bool open = !leaving && (under_dlg || tt >= lens.top_in);
        PartsArt::light_children(kit, cx, kTocTop, 15u, (open && !under_dlg) ? top_cur : -1, bl);
        kit.walk(cx, kTocTop, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        PartsArt::put_msg(kit, cx, kTocTop, 11u, kMsgTopLabel0 + static_cast<uint32_t>(top_cur));
    } else {
        // States 1 and 3: 12, 13, 11 visible; cards 14, 15, 16 hidden.
        kit.play_seq(cx, kTocTop, kSeqTopIn, lens.top_in, false, true);
        cx.ov[{kTocTop, 14u}][kPropAlpha] = 0.0;
        cx.ov[{kTocTop, 15u}][kPropAlpha] = 0.0;
        cx.ov[{kTocTop, 16u}][kPropAlpha] = 0.0;
        kit.walk(cx, kTocTop, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        PartsArt::put_msg(kit, cx, kTocTop, 11u, kMsgTopLabel0 + static_cast<uint32_t>(top_cur));
    }

    // 19674 (state 1: cutting sheet menu).
    if (active == State::kSheetMenu) {
        const bool leaving = v.state == State::kSheetMenu && v.state_out >= 0;
        const int64_t t = std::max<int64_t>(L - (leaving ? v.state_out : v.state_from), 0);
        kit.play_seq(cx, kTocSheetMenu, leaving ? kSeqSheetMenuOut : kSeqSheetMenuIn, t, false, true);
        const bool open = !leaving && t >= lens.sheet_menu_in;
        // Group 37 children 16..19 = gold rows, group 38 = white rows.
        PartsArt::light_children(kit, cx, kTocSheetMenu, 37u,
                                 (open && !under_dlg) ? std::clamp(v.sheet_menu_cursor, 0, 3) : -1, bl);
        kit.walk(cx, kTocSheetMenu, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (open) {
            for (int i = 0; i < 4; ++i) {
                PartsArt::put_msg(kit, cx, kTocSheetMenu, static_cast<uint32_t>(i),
                                  kMsgSheetMenu0 + static_cast<uint32_t>(i));
            }
        }
    }

    // 19629 (state 3: body colour menu).
    if (active == State::kColourMenu) {
        const bool leaving = v.state == State::kColourMenu && v.state_out >= 0;
        const int64_t t = std::max<int64_t>(L - (leaving ? v.state_out : v.state_from), 0);
        kit.play_seq(cx, kTocColourMenu, leaving ? kSeqColourMenuOut : kSeqColourMenuIn, t, false, true);
        const bool open = !leaving && t >= lens.colour_menu_in;
        // Row 4 hidden (objects 3, 19, 35); group 39 gold, group 40 white.
        cx.ov[{kTocColourMenu, 3u}][kPropAlpha] = 0.0;
        cx.ov[{kTocColourMenu, 19u}][kPropAlpha] = 0.0;
        cx.ov[{kTocColourMenu, 35u}][kPropAlpha] = 0.0;
        PartsArt::light_children(kit, cx, kTocColourMenu, 39u,
                                 (open && !under_dlg) ? std::clamp(v.colour_cursor, 0, 2) : -1, bl);
        kit.walk(cx, kTocColourMenu, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (open) {
            const Glyphs sp = InfoText::message(kit, kMsgSpace);
            const Glyphs sfx = InfoText::message(kit, kMsgColourSuffix);
            for (int i = 0; i < 3; ++i) {
                const Glyphs row = concat(concat(InfoText::message(kit, kMsgColourMenu0 + static_cast<uint32_t>(i)), sp), sfx);
                PartsArt::put_glyphs(kit, cx, kTocColourMenu, static_cast<uint32_t>(i), row);
            }
            PartsArt::put_msg(kit, cx, kTocColourMenu, 37u, kMsgPriceWord, {}, kDarkBlueBank);
            dayshop::DayShopArt::put_price_box(kit, cx, kTocColourMenu, 36u, 150);
        }
    }

    // Car figures (same mode as PARTS SHOP top menu).
    cx.car_pkid = kTocCarTop;
    kit.car_block(cx, nullptr, false);
}

size_t DressUpArt::draw_editor(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                             const DressUp& v, const SeqLens& lens, const SheetCallback& sheet,
                             std::vector<GsDraw>& out) {
    const bool is_set = is_set_state(v.state);
    const bool is_inspect = (v.state == State::kInspectSheet);
    const bool overlay_active = is_overlay_state(v.state);
    const bool returning_from_overlay = !overlay_active && is_overlay_state(v.prev);
    const bool entering_from_view = !overlay_active &&
                                    (v.prev == State::kInspectBody || v.prev == State::kViewStamp ||
                                     v.prev == State::kViewSet || v.prev == State::kAskAttachStamp ||
                                     v.prev == State::kAskAttachSet);
    const bool ed_steady = overlay_active || returning_from_overlay || entering_from_view;
    const int64_t ed_t = ed_steady ? 1000 : std::max<int64_t>(L - v.state_from, 0);

    const size_t base = out.size();
    // 19675 editor backdrop: 0x307 in, 0x308 loop.
    kit.play_seq(cx, kTocEdBg, kSeqEdBgIn, ed_t, false, true);
    kit.play_seq(cx, kTocEdBg, kSeqEdBgLoop, std::max<int64_t>(L - v.first, 0), true, true);
    kit.walk(cx, kTocEdBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    const int side = v.current_side();
    const bool opened = ed_t >= lens.cat_hdr_in && ed_t >= lens.list_in;
    // Side panel: 19679 / 19680 (or 19687 / 19688 in state 7).
    const bool side_just_changed = (v.side_opt_from >= 0 && L >= v.side_opt_from);
    if (is_inspect) {
        const uint32_t pk = side == 0 ? kTocInspSide0 : kTocInspSide1;
        const int seq_in = side == 0 ? kSeqInspSide0In : kSeqInspSide1In;
        const int64_t pt = side_just_changed ? (side == 0 ? lens.insp_side0_in : lens.insp_side1_in) : ed_t;
        kit.play_seq(cx, pk, seq_in, pt, false, true);
        cx.ov[{pk, 3u}][kPropAlpha] = opened && v.sheet_badge_visible() ? 1.0 : 0.0;
        kit.walk(cx, pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    } else {
        const uint32_t pk = side == 0 ? kTocSide0 : kTocSide1;
        const int seq_in = side == 0 ? kSeqSide0In : kSeqSide1In;
        const int seq_attach = side == 0 ? kSeqSide0Attach : kSeqSide1Attach;
        const int64_t len_in = side == 0 ? lens.side0_in : lens.side1_in;
        const int64_t len_attach = side == 0 ? lens.side0_attach : lens.side1_attach;
        const int64_t pt = side_just_changed ? len_in : ed_t;
        kit.play_seq(cx, pk, seq_in, pt, false, true);
        if (v.attach_from >= 0 && L >= v.attach_from && L < v.attach_from + len_attach) {
            kit.play_seq(cx, pk, seq_attach, L - v.attach_from, false, true);
        }
        cx.ov[{pk, 7u}][kPropAlpha] = opened && v.sheet_badge_visible() ? 1.0 : 0.0;
        if (is_set) {
            cx.ov[{pk, 8u}][kPropAlpha] = 0.0;
        } else {
            cx.frame_ov[{pk, 8u}] = v.sheet_colourable() ? 2u : 3u;
        }
        kit.walk(cx, pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    }
    // Everything so far (layers 14, 15) belongs to the full-height stage; the sheets and the rest are drawn over its copy.
    const size_t under = out.size() - base;
    if (sheet && opened) {
        sheet(cx, out, false);
        if (!is_inspect) sheet(cx, out, true);
    }

    // 19681 category header.
    kit.play_seq(cx, kTocCatHdr, kSeqCatHdrIn, ed_t, false, true);
    if (v.side_opt_from >= 0 && L >= v.side_opt_from && L < v.side_opt_from + lens.cat_side_opt) {
        kit.play_seq(cx, kTocCatHdr, side == 1 ? kSeqSideTo1 : kSeqSideTo0, L - v.side_opt_from, false, true);
    } else {
        cx.ov[{kTocCatHdr, 4u}][kPropSx] = cx.ov[{kTocCatHdr, 4u}][kPropSy] = (side == 0) ? 1.0 : 0.5;
        cx.ov[{kTocCatHdr, 5u}][kPropSx] = cx.ov[{kTocCatHdr, 5u}][kPropSy] = (side == 1) ? 1.0 : 0.5;
    }
    const bool ed_open = opened;
    const int attached = v.attached_index();
    const garage::ListView& lv = v.current_list();
    if (is_set) {
        cx.ov[{kTocCatHdr, 8u}][kPropAlpha] = 0.0;
        cx.ov[{kTocCatHdr, 6u}][kPropAlpha] = 0.0;
        cx.ov[{kTocCatHdr, 0u}][kPropAlpha] = 0.0;
        cx.ov[{kTocCatHdr, 1u}][kPropAlpha] = 0.0;
    } else {
        const bool cur_attached = attached >= 0 && attached == lv.cursor;
        cx.ov[{kTocCatHdr, 6u}][kPropAlpha] = cur_attached ? 1.0 : 0.0;
    }
    kit.walk(cx, kTocCatHdr, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!is_set && ed_open) {
        PartsArt::put_msg(kit, cx, kTocCatHdr, 0u, kMsgCounter, {v.counter_pos(), v.counter_total()}, kDarkBlueBank);
        PartsArt::put_msg(kit, cx, kTocCatHdr, 1u, kMsgCatName0 + static_cast<uint32_t>(v.current_category()));
    }

    // 19677 sheet list panel.
    kit.play_seq(cx, kTocList, kSeqListIn, ed_t, false, true);
    const int scrolled = lv.scrolled(L);
    const bool scrolling = !overlay_active && scrolled >= 0;
    if (scrolling) {
        kit.play_seq(cx, kTocList, lv.dir > 0 ? kSeqListDown : kSeqListUp, scrolled, false, true);
    }
    const bool layer_scrolling = !is_set && !is_inspect && v.layer_scroll_from >= 0 &&
                                 L >= v.layer_scroll_from && L < v.layer_scroll_from + lens.list_layer_l;
    if (layer_scrolling) {
        kit.play_seq(cx, kTocList, v.layer_scroll_dir > 0 ? kSeqLayerR : kSeqLayerL,
                     L - v.layer_scroll_from, false, true);
    }
    const double bl = PartsArt::blink(kit, kSeqBlink, 0, L - lv.blink);
    const double abl = overlay_active ? 0.0 : PartsArt::blink(kit, kSeqListLoop, 57u, L - lv.arrows);
    const double lbl = overlay_active ? 0.0 : PartsArt::blink(kit, kSeqListLoop, 57u, L - v.layer_arrows_from);
    cx.ov[{kTocList, 57u}][kPropAlpha] = (!is_set && !is_inspect && ed_open) ? lbl : 0.0;
    cx.ov[{kTocList, 58u}][kPropAlpha] = ((is_set || lv.total > kListLines) && ed_open) ? abl : 0.0;

    if (is_set || is_inspect) {
        cx.ov[{kTocList, 57u}][kPropAlpha] = 0.0;
        cx.ov[{kTocList, 61u}][kPropAlpha] = 0.0;
        cx.ov[{kTocList, 62u}][kPropAlpha] = 0.0;
    } else {
        // Layer strip 51..56 with picture frames 0..4 = LAYER 1..5.
        const int layer = v.current_layer();
        if (layer_scrolling && v.layer_scroll_dir > 0) {
            for (int j = 0; j < 6; ++j) {
                cx.frame_ov[{kTocList, 51u + static_cast<uint32_t>(j)}] = static_cast<uint32_t>((layer + 4 + j) % 5);
            }
        } else if (layer_scrolling && v.layer_scroll_dir < 0) {
            for (int j = 0; j < 4; ++j) {
                cx.frame_ov[{kTocList, 51u + static_cast<uint32_t>(j)}] = static_cast<uint32_t>((layer + 1 + j) % 5);
            }
            cx.frame_ov[{kTocList, 55u}] = static_cast<uint32_t>(layer % 5);
            cx.frame_ov[{kTocList, 56u}] = static_cast<uint32_t>(layer % 5);
        } else {
            for (int j = 0; j < 5; ++j) {
                cx.frame_ov[{kTocList, 51u + static_cast<uint32_t>(j)}] = static_cast<uint32_t>((layer + j) % 5);
            }
            cx.ov[{kTocList, 56u}][kPropAlpha] = 0.0;
        }
    }

    const bool solid_row = v.state == State::kPicker || v.state == State::kOverwrite;
    // List 59: 47 texts 4..14, 48 E discs 15..25, 49 gold rows 26..35, 50 white rows 36..46.
    PartsArt::light_children(kit, cx, kTocList, 49u,
                             (ed_open && lv.total > 0 && (!overlay_active || solid_row)) ? lv.line : -1, solid_row ? 1.0 : bl);
    for (int c = 0; c <= kListLines; ++c) {
        const bool is_extra = (c == kListLines);
        if (is_extra && !scrolling) {
            cx.ov[{kTocList, 14u}][kPropAlpha] = 0.0;
            cx.ov[{kTocList, 25u}][kPropAlpha] = 0.0;
            cx.ov[{kTocList, 46u}][kPropAlpha] = 0.0;
            continue;
        }
        const int idx = lv.entry(c, L);
        const bool show_e = ed_open && !is_set && !is_inspect && attached >= 0 && idx == attached;
        cx.ov[{kTocList, 15u + static_cast<uint32_t>(c)}][kPropAlpha] = show_e ? 1.0 : 0.0;
    }
    kit.walk(cx, kTocList, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (ed_open) {
        for (int c = 0; c <= kListLines; ++c) {
            if (c == kListLines && !scrolling) continue;
            const int idx = lv.entry(c, L);
            if (idx < 0 || idx >= lv.total) continue;
            const int id = is_set ? -1 : v.list_entry_id(idx);
            const game::SheetName sn = is_set ? game::preset_name(idx) : game::sheet_name(side, id);
            const int bank = (!is_set && id < 0) ? kDarkBlueBank : 0;
            Util::put_sheet_row(kit, cx, 4u + static_cast<uint32_t>(c), sn, bank);
        }
    }

    // 19678 editor frame (not in 7, 9, 0xB, 0x14, 0x15 and dialogs of 0xB / 0x14).
    const bool show_frame = !is_inspect && v.state != State::kPicker && v.state != State::kOverwrite &&
                            !is_strip_state(v.state);
    if (show_frame) {
        const bool leaving_frame = (v.state == State::kStamp || v.state == State::kSetStamp) && v.state_out >= 0;
        const int64_t ft = leaving_frame ? std::max<int64_t>(L - v.state_out, 0)
                         : overlay_active ? lens.frame_in
                         : std::max<int64_t>(L - v.state_from, 0);
        kit.play_seq(cx, kTocFrame, leaving_frame ? kSeqFrameOut : kSeqFrameIn, ft, false, true);
        kit.walk(cx, kTocFrame, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    }

    // 19682 SET STAMP title (only in SET states).
    if (is_set) {
        kit.play_seq(cx, kTocSetTitle, kSeqSetTitleIn, ed_t, false, true);
        kit.walk(cx, kTocSetTitle, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    }
    return under;
}

void DressUpArt::draw_header_and_help(const home::HomeArt& kit, home::HomeArt::Ctx& cx, bool with_header,
                                      bool with_help, bool with_strip, uint32_t help) {
    Util::draw_header_and_help(kit, cx, with_header, with_help, with_strip, help);
}

void DressUpArt::draw_hsv_picker(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, uint32_t pk_id,
                                 int seq_in, int seq_out, int64_t len_in, int64_t t, bool leaving,
                                 int row, int h, int s, int val, int64_t blink_from) {
    kit.play_seq(cx, pk_id, leaving ? seq_out : seq_in, t, false, true);
    const bool show = !leaving && t >= len_in;
    row = std::clamp(row, -1, 3);   // -1: no row is lit (a question is open)
    h = std::clamp(h, 0, 359);
    s = std::clamp(s, 0, 255);
    val = std::clamp(val, 0, 255);

    // Group 24 = dark frames of all rows, group 23 = light frame over the cursor row (sequence 0x2C1); its marker blinks too.
    PartsArt::light_children(kit, cx, pk_id, 23u, show ? row : -1,
                             PartsArt::blink(kit, kSeqRowPulse, 23u, L - blink_from));
    if (show && row >= 0 && row < 3) {
        cx.ov[{pk_id, static_cast<uint32_t>(row)}][kPropAlpha] = PartsArt::blink(kit, kSeqBlink, 0, L - blink_from);
    }

    // Shift markers 0, 1, 2 by H*248/360, (S*248)>>8, (V*248)>>8.
    const double marker_dx[3] = {
        h * 248.0 / 360.0,
        static_cast<double>((s * 248) >> 8),
        static_cast<double>((val * 248) >> 8),
    };
    const auto prop_of = [&](uint32_t part, int prop) {
        const auto it = cx.ov.find({pk_id, part});
        if (it != cx.ov.end()) {
            const auto pit = it->second.find(prop);
            if (pit != it->second.end()) return pit->second;
        }
        return kit.node_default(pk_id, part, prop);
    };
    double marker_x[3] = {};
    for (uint32_t i = 0; i < 3; ++i) {
        marker_x[i] = prop_of(i, kPropX) + marker_dx[i];
        cx.ov[{pk_id, i}][kPropX] = marker_x[i];
    }

    // Save alpha of sprites 7 & 8 and hide them so we replace them with dynamic gradients.
    const double g7_alpha = prop_of(7u, kPropAlpha);
    const double g8_alpha = prop_of(8u, kPropAlpha);
    cx.ov[{pk_id, 7u}][kPropAlpha] = 0.0;
    cx.ov[{pk_id, 8u}][kPropAlpha] = 0.0;

    // Hide markers during the main walk so we draw them on top of the gradient bars.
    double m_alpha[3] = {};
    for (uint32_t i = 0; i < 3; ++i) {
        m_alpha[i] = prop_of(i, kPropAlpha);
        cx.ov[{pk_id, i}][kPropAlpha] = 0.0;
    }

    kit.walk(cx, pk_id, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // S and V bars: shapes 7 and 8 of group 22, a 256 x 8 quad 4 lines down in their row.
    const UiPackage& pk = kit.pkg(pk_id);
    double gx = 0.0, gy = 0.0;
    PartsArt::origin(kit, cx, pk_id, 6u, -1, gx, gy);
    constexpr double bar_w = 256.0, bar_h = 8.0;
    const double panel_alpha = prop_of(22u, kPropAlpha);
    int s0[3], s1[3], v0[3], v1[3];
    hsv_to_rgb(h, 0, val, s0[0], s0[1], s0[2]);
    hsv_to_rgb(h, 255, val, s1[0], s1[1], s1[2]);
    hsv_to_rgb(h, s, 0, v0[0], v0[1], v0[2]);
    hsv_to_rgb(h, s, 255, v1[0], v1[1], v1[2]);
    const int a7 = std::clamp(static_cast<int>(std::lround(128.0 * panel_alpha * (g7_alpha > 0.0 ? g7_alpha : 1.0))), 0, 128);
    const int a8 = std::clamp(static_cast<int>(std::lround(128.0 * panel_alpha * (g8_alpha > 0.0 ? g8_alpha : 1.0))), 0, 128);
    Util::emit_gradient_bar(cx, gx, gy + 20.0, bar_w, bar_h, s0, s1, a7);
    Util::emit_gradient_bar(cx, gx, gy + 36.0, bar_w, bar_h, v0, v1, a8);

    // Re-draw markers 0, 1, 2 on top of the gradient bars.
    for (uint32_t i = 0; i < 3; ++i) {
        int ti = 0;
        uint32_t idxi = 0;
        pk.part(i, ti, idxi);
        if (ti != 0 || idxi >= pk.sprites.size()) continue;
        double mx = 0.0, my = 0.0;
        PartsArt::origin(kit, cx, pk_id, i, -1, mx, my);
        const std::map<int, double> P = cx.ov[{pk_id, i}];
        kit.emit_sprite(cx, pk_id, i, pk.sprites[idxi], P, marker_x[i], prop_of(i, kPropY),
                        prop_of(i, kPropSx), prop_of(i, kPropSy), panel_alpha * m_alpha[i], mx, my, 1.0, 1.0);
    }

    if (show) {
        PartsArt::put_msg(kit, cx, pk_id, 3u, kMsgNumber, {h});
        PartsArt::put_msg(kit, cx, pk_id, 4u, kMsgNumber, {s});
        PartsArt::put_msg(kit, cx, pk_id, 5u, kMsgNumber, {val});
    }
}

void DressUpArt::draw_picker(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                             const DressUp& v, const SeqLens& lens) {
    const bool leaving = v.state == State::kPicker && v.state_out >= 0;
    const int64_t t = std::max<int64_t>(L - (leaving ? v.state_out : v.state_from), 0);
    draw_hsv_picker(kit, cx, L, kTocPicker, kSeqPickerIn, kSeqPickerOut, lens.picker_in, t, leaving,
                    v.picker_row_index(), v.picker_hue(), v.picker_sat(), v.picker_val(), v.blink_from);
}

void DressUpArt::draw_strip_menu(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                 const DressUp& v, const SeqLens& lens, bool under_dlg) {
    const bool is_set_strip = (v.state == State::kSetStripMenu || v.state == State::kSetAskStripAll ||
                               v.state == State::kSetAskInitAll);
    const bool leaving = (v.state == State::kStripMenu || v.state == State::kSetStripMenu) && v.state_out >= 0;
    const int64_t t = under_dlg ? lens.strip_in : std::max<int64_t>(L - (leaving ? v.state_out : v.state_from), 0);
    kit.play_seq(cx, kTocStrip, leaving ? kSeqStripOut : kSeqStripIn, t, false, true);
    const bool show = !leaving && t >= lens.strip_in;
    const double bl = PartsArt::blink(kit, kSeqBlink, 0, L - v.blink_from);

    const int max_rows = is_set_strip ? 2 : 4;
    PartsArt::light_children(kit, cx, kTocStrip, 38u,
                             (show && !under_dlg) ? std::clamp(v.strip_cursor, 0, max_rows - 1) : -1, bl);
    if (is_set_strip) {
        cx.ov[{kTocStrip, 2u}][kPropAlpha] = 0.0;
        cx.ov[{kTocStrip, 3u}][kPropAlpha] = 0.0;
        PartsArt::hide_child(kit, cx, kTocStrip, 38u, 2);
        PartsArt::hide_child(kit, cx, kTocStrip, 38u, 3);
        PartsArt::hide_child(kit, cx, kTocStrip, 39u, 2);
        PartsArt::hide_child(kit, cx, kTocStrip, 39u, 3);
    }
    kit.walk(cx, kTocStrip, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (show) {
        const uint32_t mask = v.strip_mask();
        if (is_set_strip) {
            PartsArt::put_msg(kit, cx, kTocStrip, 0u, kMsgStrip0 + 1u, {}, 0, (mask & 1u) ? 128 : kDimAlpha);
            PartsArt::put_msg(kit, cx, kTocStrip, 1u, kMsgStrip0 + 3u, {}, 0, (mask & 2u) ? 128 : kDimAlpha);
        } else {
            for (int i = 0; i < 4; ++i) {
                PartsArt::put_msg(kit, cx, kTocStrip, static_cast<uint32_t>(i),
                                  kMsgStrip0 + static_cast<uint32_t>(i), {}, 0,
                                  ((mask >> i) & 1u) ? 128 : kDimAlpha);
            }
        }
    }
}

void DressUpArt::draw_overwrite(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                const DressUp& v, const SeqLens& lens) {
    const bool leaving = v.state == State::kOverwrite && v.state_out >= 0;
    const int64_t t = std::max<int64_t>(L - (leaving ? v.state_out : v.state_from), 0);
    kit.play_seq(cx, kTocOverwrite, leaving ? kSeqOverwriteOut : kSeqOverwriteIn, t, false, true);
    const bool show = !leaving && t >= lens.overwrite_in;
    const double bl = PartsArt::blink(kit, kSeqBlink, 0, L - v.blink_from);
    cx.ov[{kTocOverwrite, 19u}][kPropBank] = 2.0;  // SELECT / SHORT CUT MENU greyed
    PartsArt::light_children(kit, cx, kTocOverwrite, 25u,
                             show ? std::clamp(v.overwrite_cursor, 0, 1) : -1, bl);
    kit.walk(cx, kTocOverwrite, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (show) {
        const int cur = std::clamp(v.overwrite_cursor, 0, 1);
        PartsArt::put_msg(kit, cx, kTocOverwrite, 0u, kMsgOverwrite0);
        PartsArt::put_msg(kit, cx, kTocOverwrite, 1u, kMsgOverwrite0 + 1u);
        PartsArt::put_msg(kit, cx, kTocOverwrite, 18u, kMsgOverwriteDesc0 + static_cast<uint32_t>(cur));
    }
}

void DressUpArt::draw_popup(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                            const DressUp& v, const SeqLens& lens) {
    const bool leaving = v.state_out >= 0;
    const int64_t t = std::max<int64_t>(L - (leaving ? v.state_out : v.state_from), 0);
    const PopupKind kind = v.popup_kind();

    std::vector<TextArg> qargs;
    if (v.state == State::kAskStripLayer || v.state == State::kAskInitLayer) {
        qargs.push_back(v.current_layer() + 1);
    }

    if (kind == PopupKind::kOk) {
        kit.play_seq(cx, kTocNotice, leaving ? kSeqNoticeOut : kSeqNoticeIn, t, false);
        kit.walk(cx, kTocNotice, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (!leaving && t >= lens.notice_in) {
            PartsArt::question(kit, cx, kTocNotice, 17u, InfoText::message(kit, v.popup_msg(), qargs));
        }
        return;
    }

    kit.play_seq(cx, kTocAsk, leaving ? kSeqAskOut : kSeqAskIn, t, false);
    const bool texts = !leaving && t >= lens.ask_in;
    const bool is_luster = (kind == PopupKind::kLuster);
    const int cur = is_luster ? std::clamp(v.luster_cursor, 0, 1) : std::clamp(v.ask, 0, 1);
    const double bl = PartsArt::blink(kit, kSeqBlink, 0, L - v.blink_from);
    for (int i = 0; i < 2; ++i) {
        cx.ov[{kTocAsk, 8u + static_cast<uint32_t>(i)}][kPropAlpha] = (texts && cur == i) ? bl : 0.0;
    }
    kit.walk(cx, kTocAsk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!texts) return;

    TestRunArt::Boxes boxes;
    TestRunArt::collect_boxes(kit, kTocAsk, -1, 0.0, 0.0, boxes);
    if (is_luster) {
        const bool luster_ok = game::luster_allowed(v.work);
        TestRunArt::text_at(kit, cx, kTocAsk, boxes, 0, kMsgNormal, kLatin);
        const size_t from = cx.out->size();
        TestRunArt::text_at(kit, cx, kTocAsk, boxes, 1, kMsgLuster, kLatin);
        for (size_t i = from; !luster_ok && i < cx.out->size(); ++i) {
            for (GsVtx& p : (*cx.out)[i].verts) p.a = p.a * kDimAlpha / 128;
        }
    } else {
        TestRunArt::text_at(kit, cx, kTocAsk, boxes, 0, kMsgYes, kLatin);
        TestRunArt::text_at(kit, cx, kTocAsk, boxes, 1, kMsgNo, kLatin);
    }
    PartsArt::question(kit, cx, kTocAsk, 35u, InfoText::message(kit, v.popup_msg(), qargs));
}

size_t DressUpArt::draw_full_car(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                 const DressUp& v, const SeqLens& lens, bool on_dlg,
                                 std::vector<GsDraw>& out) {
    const State active = on_dlg ? v.under : v.state;
    const int64_t t = on_dlg ? lens.full_car_in : std::max<int64_t>(L - v.state_from, 0);
    kit.play_seq(cx, kTocFullCar, kSeqFullCarIn, t, false, true);

    // Emit object 2 (the white room shape) behind the car first.
    const size_t base = out.size();
    cx.ov[{kTocFullCar, 0u}][kPropAlpha] = 0.0;
    cx.ov[{kTocFullCar, 1u}][kPropAlpha] = 0.0;
    kit.walk(cx, kTocFullCar, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    const size_t under = out.size() - base;

    // Then objects 0 (pad picture) and 1 (STAMP sign, hidden in state 8) over the car.
    cx.ov[{kTocFullCar, 0u}].erase(kPropAlpha);
    cx.ov[{kTocFullCar, 1u}].erase(kPropAlpha);
    kit.play_seq(cx, kTocFullCar, kSeqFullCarIn, t, false, true);
    if (active == State::kInspectBody) cx.ov[{kTocFullCar, 1u}][kPropAlpha] = 0.0;
    cx.ov[{kTocFullCar, 2u}][kPropAlpha] = 0.0;
    kit.walk(cx, kTocFullCar, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    return under;
}

size_t DressUpArt::draw(const home::HomeArt& kit, int64_t L, const DressUp& v, const SeqLens& lens,
                        const GpuTexture& fb, std::vector<GsDraw>& out, const SheetCallback& sheet) {
    if (!v.active(L)) return 0;
    const int64_t gone = v.leave_at >= 0 ? std::max<int64_t>(L - v.leave_at, 0) : 0;
    if (gone >= kFadeOut) return 0;
    if (v.fading_inner(L) && L >= v.fade_out_at + kFadeOut) return 0;

    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.show = true;
    cx.fb = &fb;
    cx.out = &out;

    const bool on_dlg = DressUp::is_popup_state(v.state);
    size_t under = 0;

    if (v.shows_car()) {
        under = draw_full_car(kit, cx, L, v, lens, on_dlg, out);
        Util::draw_header_and_help(kit, cx, true, true, false, kMsgSpace);
        if (on_dlg) draw_popup(kit, cx, L, v, lens);
    } else if (v.editor_visible()) {
        under = draw_editor(kit, cx, L, v, lens, sheet, out);
        if (v.state == State::kPicker) {
            draw_picker(kit, cx, L, v, lens);
        } else if (is_strip_state(v.state)) {
            draw_strip_menu(kit, cx, L, v, lens, on_dlg);
            Util::draw_header_and_help(kit, cx, false, true, true, v.help_bar_msg());
            if (on_dlg) draw_popup(kit, cx, L, v, lens);
        } else if (v.state == State::kOverwrite) {
            draw_overwrite(kit, cx, L, v, lens);
        } else if (on_dlg) {
            draw_popup(kit, cx, L, v, lens);
        } else if (v.state == State::kInspectSheet) {
            Util::draw_header_and_help(kit, cx, false, true, false, kMsgSpace);
        }
    } else {
        draw_menus(kit, cx, L, v, lens, on_dlg);
        Util::draw_header_and_help(kit, cx, true, true, true, v.help_bar_msg());
        if (on_dlg) draw_popup(kit, cx, L, v, lens);
    }

    // Screen fade-in (20), inner fade_to (40), and leave fade-out (40).
    if (L - v.first < kFadeInLen) {
        kit.emit_black(cx, static_cast<int>(128 * (kFadeInLen - (L - v.first)) / kFadeInLen));
    }
    if (v.fade_out_at >= 0 && L >= v.fade_out_at && L < v.fade_out_at + kFadeOut) {
        kit.emit_black(cx, static_cast<int>(128 * (L - v.fade_out_at) / kFadeOut));
    }
    if (gone > 0) {
        kit.emit_black(cx, static_cast<int>(128 * gone / kFadeOut));
    }
    return under;
}

}  // namespace dressup
