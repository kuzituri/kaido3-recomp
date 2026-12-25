#include "scenes/parts_shop_art.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

#include "formats/toc.h"
#include "game/part_change.h"
#include "scenes/car_pages_art.h"
#include "scenes/day_shop_art.h"
#include "scenes/info_text.h"
#include "scenes/parts_art.h"
#include "scenes/test_run_art.h"

namespace partsshop {
namespace {

using garage::CarPagesArt;
using garage::InfoText;
using garage::TestRunArt;
using partslib::PartsArt;
using Glyphs = InfoText::Glyphs;

// Package TOC ids (parts_shop.md 1, 8, 8.1).
constexpr uint32_t kTocCarMode0 = 19305;
constexpr uint32_t kTocCarMode2 = 19739;
constexpr uint32_t kTocNotice = 19306;        // inst 6
constexpr uint32_t kTocAsk = 19307;           // inst 7
constexpr uint32_t kTocSpare = 19580;         // inst 8

constexpr uint32_t kTocTop = 19335;           // inst 0x75
constexpr uint32_t kTocTopIcons = 19336;      // inst 0x76
constexpr uint32_t kTocCatIcons = 19337;      // inst 0x77
constexpr uint32_t kTocCatBar = 19338;        // inst 0x78
constexpr uint32_t kTocPageNoTurbo = 19340;   // inst 0x7A
constexpr uint32_t kTocPagePkg[8] = {19339, 19341, 19342, 19343, 19344, 19345, 19346, 19347};

constexpr uint32_t kTocHelpTurbo = 19348;     // inst 0xA1
constexpr uint32_t kTocHelpEngine = 19349;    // inst 0xA2

constexpr uint32_t kTocBarName = 19350;       // inst 0x82
constexpr uint32_t kTocMakerList = 19351;     // inst 0x84
constexpr uint32_t kTocFrameList = 19352;     // inst 0x86
constexpr uint32_t kTocPartPic = 19353;       // inst 0x87
constexpr uint32_t kTocPrice = 19354;         // inst 0x88
constexpr uint32_t kTocTyreSideTitle = 19355; // inst 0x8A

constexpr uint32_t kTocBrandBg = 19358;       // inst 0x8E
constexpr uint32_t kTocWheelStrip = 19359;    // inst 0x90
constexpr uint32_t kTocWheelFrame = 19360;    // inst 0x91
constexpr uint32_t kTocWingList = 19361;      // inst 0x93

constexpr uint32_t kTocSellSub = 19362;       // inst 0x98
constexpr uint32_t kTocSellPanel = 19363;     // inst 0x99
constexpr uint32_t kTocListTitle = 19364;     // inst 0x83
constexpr uint32_t kTocBottomBar = 19365;     // inst 0x85
constexpr uint32_t kTocTyreBar = 19366;       // inst 0x89
constexpr uint32_t kTocList19367 = 19367;     // inst 0x94
constexpr uint32_t kTocFrameDress = 19368;    // inst 0x95
constexpr uint32_t kTocWheelBar = 19370;      // inst 0x8D
constexpr uint32_t kTocWheelOpt = 19372;      // inst 0x92

constexpr uint32_t kTocSellQty = 19496;       // inst 0x9B
constexpr uint32_t kTocSellAsk = 19497;       // inst 0x9C
constexpr uint32_t kTocSellAsk2 = 19498;      // inst 0x9E
constexpr uint32_t kTocSellDone = 19499;      // inst 0x9F

constexpr uint32_t kTocWheelLogo = 19716;     // inst 0x9A
constexpr uint32_t kTocScrapTitle = 19573;    // PARTS TABLE title (shared with SCRAP PARTS)
constexpr uint32_t kTocSellSide = 19725;      // inst 0x9D
constexpr uint32_t kTocDressBar = 19728;      // inst 0x97 (unused: not seen on rally kit, carbon bonnet, mudflap, canard, GT wing, light)
constexpr uint32_t kTocTurboAsk = 19731;      // inst 0xA0

constexpr uint32_t kPackages[] = {
    kTocCarMode0, kTocCarMode2, kTocNotice, kTocAsk, kTocSpare,
    kTocTop, kTocTopIcons, kTocCatIcons, kTocCatBar,
    19339, 19340, 19341, 19342, 19343, 19344, 19345, 19346, 19347,
    kTocHelpTurbo, kTocHelpEngine,
    kTocBarName, kTocMakerList, kTocFrameList, kTocPartPic, kTocPrice, kTocTyreSideTitle,
    kTocBrandBg, kTocWheelStrip, kTocWheelFrame, kTocWingList,
    kTocSellSub, kTocSellPanel, kTocListTitle, kTocBottomBar, kTocTyreBar, kTocList19367, kTocFrameDress,
    kTocWheelBar, kTocWheelOpt,
    kTocSellQty, kTocSellAsk, kTocSellAsk2, kTocSellDone,
    kTocWheelLogo, kTocScrapTitle, kTocSellSide, kTocDressBar, kTocTurboAsk,
};

// Sequences (parts_shop.md 8).
constexpr int kSeqBlink = 0, kSeqArrows = 0x2B;
constexpr int kSeqNoticeIn = 0x8, kSeqNoticeOut = 0x9;
constexpr int kSeqAskIn = 0xA, kSeqAskOut = 0xB;
constexpr int kSeqTopIn = 0x3D, kSeqTopTitleIn = 0x3E, kSeqTopOut = 0x231, kSeqTopIconIn = 0x3F, kSeqTopIconLoop = 0x40;
constexpr int kSeqCatIconsIn = 0x41, kSeqCatIconsLoop = 0x42, kSeqCatBarIn = 0x43;
constexpr int kPageSeqIn[8] = {0x50, 0x54, 0x56, 0x57, 0x58, 0x59, 0x5A, 0x5B};
constexpr int kSeqPageNoTurbo = 0x52;
constexpr int kSeqSellSubIn = 0x224, kSeqSellSubOut = 0x225;
constexpr int kSeqSellListIn = 0x17D, kSeqScrapTitleIn = 0x21C;
constexpr int kSeqSellSideIn = 0x38F, kSeqSellSideOut = 0x390;
constexpr int kSeqSellQtyIn = 0x17E, kSeqSellQtyOut = 0x17F;
constexpr int kSeqSellAskIn = 0x180, kSeqSellAskOut = 0x181;
constexpr int kSeqSellAsk2In = 0x226, kSeqSellAsk2Out = 0x227;
constexpr int kSeqSellDoneIn = 0x228, kSeqSellDoneOut = 0x229;
constexpr int kSeqMakerIn = 0x17B, kSeqMakerOut = 0x17C;
constexpr int kSeq19367In = 0x25D, kSeq19367Out = 0x25E, kSeq19367Down = 0x25F, kSeq19367Up = 0x260;
constexpr int kSeqWingIn = 0x268, kSeqWingOut = 0x269;
constexpr int kSeqBrandIn = 0x287, kSeqWheelLogoIn = 0x375, kSeqWheelBarIn = 0x261;
constexpr int kSeqWheelIn = 0x262, kSeqWheelOut = 0x263, kSeqWheelNext = 0x264, kSeqWheelPrev = 0x265;
constexpr int kSeqOffsetIn = 0x266, kSeqOffsetOut = 0x267;
constexpr int kSeqDressBarIn = 0x39C;
constexpr int kSeqTurboAskIn = 0x3A1, kSeqTurboAskOut = 0x3A2;

constexpr int kPropAlpha = 15, kPropBank = 23;
constexpr int kLatin = 2;
constexpr int kPriceWordBank = 4;   // dark blue bank used by dealers' price box word
constexpr int kTyreHeaderBank = 3;  // red-brown bank for FRONT / REAR headings on 19345
constexpr int kDimAlpha = 38;       // 0.3 * 128

// Messages (parts_shop.md 3, 5, 7, 8.1).
constexpr uint32_t kMsgYes = 0x2C7, kMsgNo = 0x2C8;
constexpr uint32_t kMsgCount = 0x329;
constexpr uint32_t kMsgSpace = 0x32E, kMsgBreak = 0x401;
constexpr uint32_t kMsgTopLabel0 = 0x3BB;
constexpr uint32_t kMsgPriceWord = 0x3BD;
constexpr uint32_t kMsgSideBase = 0x31B;       // BOTH / FRONT / REAR
constexpr uint32_t kMsgKindBase = 0x966;
constexpr uint32_t kMsgCatNameBase = 0xD4E;
constexpr uint32_t kMsgSellPrice = 0xD8E;
constexpr uint32_t kMsgSellSub0 = 0xD76, kMsgSellSub1 = 0xD77;
constexpr uint32_t kMsgTypeN = 0xE06;
constexpr uint32_t kMsgNormal = 0x98E;
constexpr uint32_t kMsgNoneDash = 0x9A1;
constexpr uint32_t kMsgFront = 0x31C, kMsgRear = 0x31D;

Glyphs concat(Glyphs a, const Glyphs& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

Glyphs part_dialog_name(const home::HomeArt& kit, const PartsShop& v, const game::DealerData& data, int id) {
    if (!data.valid || id < 0 || id >= game::PartList::kParts) return {};
    const game::Part p = data.parts.part(id);
    if (v.g == 7 && (v.row == 0 || v.row == 4 || v.row == 5 || v.row == 6 || v.row == 9)) {
        return CarPagesArt::part_label(kit, data.parts, p);
    }
    return CarPagesArt::part_name(kit, data.parts, p);
}

Glyphs tab_title_text(const home::HomeArt& kit, const PartsShop& v) {
    const int rc = v.current_cat();
    if (rc == 0) return {};
    Glyphs name = InfoText::message(kit, kMsgKindBase + static_cast<uint32_t>(rc));
    if (rc >= 1 && rc <= 3) name = concat(CarPagesArt::engine_prefix(kit, v.rec[0x0A]), name);
    if (rc == game::PartList::kMuffler) name = concat(CarPagesArt::engine_prefix(kit, v.rec[0x19]), name);
    return name;
}

Glyphs row_title_text(const home::HomeArt& kit, const PartsShop& v) {
    const int rc = v.current_cat();
    if (rc == 0) return {};
    Glyphs name = InfoText::message(kit, kMsgKindBase + static_cast<uint32_t>(rc));
    if (rc >= 1 && rc <= 3) name = concat(CarPagesArt::engine_prefix(kit, v.rec[0x0A]), name);
    if (rc == game::PartList::kMuffler) name = concat(CarPagesArt::engine_prefix(kit, v.rec[0x19]), name);
    return name;
}

Glyphs fitted_row_summary(const home::HomeArt& kit, const PartsShop& v, const game::DealerData& data) {
    if (!data.valid) return {};
    const int rc = v.current_cat();
    if (v.g == 6) {
        const Glyphs f = CarPagesArt::wheel_value(kit, data.parts, v.rec[0x2B]);
        const Glyphs r = CarPagesArt::wheel_value(kit, data.parts, v.rec[0x2F]);
        return concat(concat(InfoText::ascii("F ", 2), f), concat(InfoText::ascii(" / R ", 5), r));
    }
    if (rc == 0) return {};
    const int id = game::installed_id(data.parts, v.rec.data(), rc, v.g == 5 ? v.side : 0);
    if (id < 0) return {};
    return PartsArt::part_value_for_list(kit, data.parts, data.parts.part(id));
}

Glyphs option_text(const home::HomeArt& kit, const PartsShop& v, int idx) {
    const int rc = v.current_cat();
    if (v.state == State::kMufflerTip || v.under == State::kMufflerTip) {
        return InfoText::message(kit, kMsgTypeN, {idx + 1});
    }
    if (v.state == State::kTyreSide || v.state == State::kWheelSide || v.under == State::kTyreSide ||
        v.under == State::kWheelSide) {
        static constexpr uint32_t kIds[3] = {0x3ECu, 0x3EAu, 0x3EBu};
        return InfoText::message(kit, kIds[std::clamp(idx, 0, 2)]);
    }
    if (v.state == State::kWheelOffset || v.under == State::kWheelOffset) {
        const Glyphs sp = InfoText::message(kit, kMsgSpace);
        if (idx == 0) return concat(concat(InfoText::message(kit, 0x391u), sp), InfoText::message(kit, 0x963u));
        return concat(concat(InfoText::message(kit, 0x965u, {idx}), sp), InfoText::message(kit, 0x964u));
    }
    if (rc == 0x15) return InfoText::message(kit, 0x9B5u + static_cast<uint32_t>(idx));
    if (rc == 0x25) return InfoText::message(kit, 0x9B9u + static_cast<uint32_t>(idx));
    const std::string s = std::to_string(idx + 1);
    return InfoText::ascii(s.c_str(), s.size());
}

}  // namespace

// Helpers that use the private walkers of HomeArt.
struct PartsShopArt::Util {
static void draw_price_box(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int32_t price_k) {
    kit.walk(cx, kTocPrice, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    PartsArt::put_msg(kit, cx, kTocPrice, 2u, kMsgPriceWord, {}, kPriceWordBank);
    dayshop::DayShopArt::put_price_box(kit, cx, kTocPrice, 3u, price_k);
}

static void draw_frame(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t frame_pk, bool skip_layer15,
                       bool with_ramp = false) {
    // White ramp at the bottom: only seen on the pages with the car, over the scene (alpha 0.8, from captures).
    if (frame_pk == kTocFrameList) cx.ov[{kTocFrameList, 6u}][kPropAlpha] = with_ramp ? 0.8 : 0.0;
    if (skip_layer15) cx.layer_filter = home::HomeArt::Ctx::LayerFilter::kSkip15;
    kit.walk(cx, frame_pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (skip_layer15) cx.layer_filter = home::HomeArt::Ctx::LayerFilter::kAll;
}

static Glyphs dark(Glyphs g) {
    for (auto& c : g) if (c != InfoText::kBreak) c = (c & 0xFFFF) | (kPriceWordBank << 16);
    return g;
}

static void draw_tyre_bar(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const PartsShop& v) {
    kit.walk(cx, kTocTyreBar, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    const auto put = [&](uint32_t box, int type, int level) {
        PartsArt::put_msg(kit, cx, kTocTyreBar, box, kMsgKindBase + 0x19u + static_cast<uint32_t>(type));
        PartsArt::put_glyphs(kit, cx, kTocTyreBar, box + 1u,
                             dark(level == 0 ? InfoText::message(kit, kMsgNormal) : CarPagesArt::part_level(kit, 0x19 + type, level)));
    };
    put(0u, v.rec[0x29], v.rec[0x2A]);
    put(2u, v.rec[0x2D], v.rec[0x2E]);
}

static void draw_wheel_bar(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const PartsShop& v, const game::DealerData& data,
                    int64_t from, bool show_r1 = true, bool texts = true) {
    kit.play_seq(cx, kTocWheelBar, kSeqWheelBarIn, std::max<int64_t>(cx.L - from, 0), false, true);
    if (!show_r1) cx.ov[{kTocWheelBar, 8u}][kPropAlpha] = 0.0;
    kit.walk(cx, kTocWheelBar, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!data.valid || !texts) return;
    for (uint32_t box = 0; box < 2; ++box) {
        double x = 0.0, y = 0.0;
        PartsArt::origin(kit, cx, kTocWheelBar, box, -1, x, y);
        InfoText::put(kit, cx, kTocWheelBar, box, x, y,
                      CarPagesArt::wheel_value(kit, data.parts, v.rec[box == 0 ? 0x2B : 0x2F]), InfoText::kNarrow);
    }
}

static void draw_header_and_help(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t help,
                                 bool shortcut_greyed, bool with_strip, bool double_msg, bool cancel_greyed = false) {
    constexpr uint32_t kTocHeader = 19301, kTocHelp = 19241;
    constexpr int kFontKanji = 1, kHelpX = 24, kHelpY = 393;
    kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    kit.cp_text(cx);
    kit.help_panel(cx, with_strip ? home::HomeArt::HelpBar::kOpen : home::HomeArt::HelpBar::kClosed);
    if (shortcut_greyed) cx.ov[{kTocHelp, 0u}][kPropBank] = 2.0;   // SELECT / SHORT CUT MENU greyed
    if (cancel_greyed) cx.ov[{kTocHelp, 2u}][kPropBank] = 2.0;     // CANCEL greyed (as in PARTS LIBRARY help)
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    if (with_strip && help != 0 && help != kMsgSpace) {
        const int passes = double_msg ? 2 : 1;
        for (int pass = 0; pass < passes; ++pass) {
            int pen = kHelpX;
            for (uint32_t code : kit.msg(help)) {
                kit.emit_glyph(cx, kit.cell_texture(kFontKanji, code, 0), pen, kHelpY, 128);
                pen += code < 130 ? 11 : 22;
            }
        }
    }
}

static void draw_top_bg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const PartsShop& v) {
    const int64_t c = std::max<int64_t>(L - v.first, 0);
    kit.play_seq(cx, kTocTopIcons, kSeqTopIconIn, c, false, true);
    kit.play_seq(cx, kTocTopIcons, kSeqTopIconLoop, c, true, true);
    kit.walk(cx, kTocTopIcons, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
}

static void draw_tab(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Glyphs& text) {
    kit.walk(cx, kTocBottomBar, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!text.empty()) PartsArt::put_glyphs(kit, cx, kTocBottomBar, 3u, text);
}

static void draw_bottom_bar(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Glyphs& row_name,
                            const Glyphs& fitted) {
    kit.walk(cx, kTocBarName, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!row_name.empty()) PartsArt::put_glyphs(kit, cx, kTocBarName, 4u, row_name);
    if (!fitted.empty()) PartsArt::put_glyphs(kit, cx, kTocBarName, 5u, fitted);
}

static void draw_car_stats_mode(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t car_pk, const IFileSource* game,
                         const PartsShop& v, const game::DealerData& data, int part_id, bool remove_part = false) {
    cx.car_pkid = car_pk;
    const game::CarStats* ov = nullptr;
    if (data.valid && game != nullptr && part_id >= 0) {
        int id = part_id;
        if (remove_part) {
            const game::Part p = data.parts.part(part_id);
            id = game::shop_stock_id(data.parts, v.rec.data(), game::shop_base_cat(p.cat));
        }
        ov = PartsArt::preview_car_stats(game, v.car_id(), v.rec.data(), id, v.opt_cursor, data.parts);
    }
    kit.car_block(cx, ov, true);
}
};

bool PartsShopArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : kPackages) {
        if (kit.pk_.count(id) != 0) continue;
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "PARTS SHOP package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

void PartsShopArt::fill_lengths(const home::HomeArt& kit, SeqLens& lens) {
    const auto len = [&](int seq, int64_t fb) {
        const auto it = kit.seqs_.find(seq);
        return it != kit.seqs_.end() ? static_cast<int64_t>(it->second.length) : fb;
    };
    lens.top_in = len(kSeqTopIn, lens.top_in);
    lens.top_out = len(kSeqTopOut, lens.top_out);
    lens.top_title_in = len(kSeqTopTitleIn, lens.top_title_in);
    lens.sell_sub_in = len(kSeqSellSubIn, lens.sell_sub_in);
    lens.sell_sub_out = len(kSeqSellSubOut, lens.sell_sub_out);
    lens.sell_list_in = len(kSeqSellListIn, lens.sell_list_in);
    lens.sell_side_in = len(kSeqSellSideIn, lens.sell_side_in);
    lens.sell_side_out = len(kSeqSellSideOut, lens.sell_side_out);
    lens.sell_qty_in = len(kSeqSellQtyIn, lens.sell_qty_in);
    lens.sell_qty_out = len(kSeqSellQtyOut, lens.sell_qty_out);
    lens.sell_ask_in = len(kSeqSellAskIn, lens.sell_ask_in);
    lens.sell_ask_out = len(kSeqSellAskOut, lens.sell_ask_out);
    lens.sell_ask2_in = len(kSeqSellAsk2In, lens.sell_ask2_in);
    lens.sell_ask2_out = len(kSeqSellAsk2Out, lens.sell_ask2_out);
    lens.sell_done_in = len(kSeqSellDoneIn, lens.sell_done_in);
    lens.sell_done_out = len(kSeqSellDoneOut, lens.sell_done_out);
    lens.icons_in = len(kSeqCatIconsIn, lens.icons_in);
    for (int i = 0; i < 8; ++i) lens.page_in[i] = len(kPageSeqIn[i], lens.page_in[i]);
    lens.page_no_turbo_in = len(kSeqPageNoTurbo, lens.page_no_turbo_in);
    lens.maker_in = len(kSeqMakerIn, lens.maker_in);
    lens.maker_out = len(kSeqMakerOut, lens.maker_out);
    lens.list_in = len(kSeq19367In, lens.list_in);
    lens.list_out = len(kSeq19367Out, lens.list_out);
    lens.list_scroll = len(kSeq19367Down, lens.list_scroll);
    lens.wing_in = len(kSeqWingIn, lens.wing_in);
    lens.wing_out = len(kSeqWingOut, lens.wing_out);
    lens.brand_in = len(kSeqBrandIn, lens.brand_in);
    lens.wheel_in = len(kSeqWheelIn, lens.wheel_in);
    lens.wheel_out = len(kSeqWheelOut, lens.wheel_out);
    lens.wheel_scroll = len(kSeqWheelNext, lens.wheel_scroll);
    lens.offset_in = len(kSeqOffsetIn, lens.offset_in);
    lens.offset_out = len(kSeqOffsetOut, lens.offset_out);
    lens.dress_scroll = len(0x252, lens.dress_scroll);
    lens.turbo_ask_in = len(kSeqTurboAskIn, lens.turbo_ask_in);
    lens.turbo_ask_out = len(kSeqTurboAskOut, lens.turbo_ask_out);
    lens.help_in[0] = len(0x4A, lens.help_in[0]);
    lens.help_out[0] = len(0x4E, lens.help_out[0]);
    lens.help_in[1] = len(0x44, lens.help_in[1]);
    lens.help_out[1] = len(0x49, lens.help_out[1]);
    lens.help_turn = len(0x4D, lens.help_turn);
    lens.notice_in = len(kSeqNoticeIn, lens.notice_in);
    lens.notice_out = len(kSeqNoticeOut, lens.notice_out);
    lens.ask_in = len(kSeqAskIn, lens.ask_in);
    lens.ask_out = len(kSeqAskOut, lens.ask_out);
}

void PartsShopArt::draw_top_and_sell_sub(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                         const PartsShop& v, const SeqLens& lens, bool under_dlg) {
    const State active = PartsShop::is_popup_state(v.state) ? v.under : v.state;
    const int64_t c = std::max<int64_t>(L - v.first, 0);

    // 19336 background drawn first (0x3F once on entry, 0x40 loop).
    Util::draw_top_bg(kit, cx, L, v);

    // 19335: 0x3E (title in) once on entry; 0x3D (icons and gold frames in); 0x231 (icons out to state 1, never looped).
    kit.play_seq(cx, kTocTop, kSeqTopTitleIn, c, false, true);
    const bool icons_out = (active == State::kSellSub) || v.top_icons_out >= 0;
    if (icons_out) {
        const int64_t ot = v.top_icons_out >= 0 ? std::max<int64_t>(L - v.top_icons_out, 0) : lens.top_out;
        kit.play_seq(cx, kTocTop, kSeqTopOut, ot, false, true);
    } else {
        kit.play_seq(cx, kTocTop, kSeqTopIn, std::max<int64_t>(L - v.top_icons_from, 0), false, true);
    }
    const bool icons_open = (active == State::kTop) && v.top_icons_out < 0 &&
                            (L - v.top_icons_from >= lens.top_in);
    const double bl = PartsArt::blink(kit, kSeqBlink, 0, L - v.blink_from);
    PartsArt::light_children(kit, cx, kTocTop, 12u,
                             (icons_open && !under_dlg) ? std::clamp(v.top_cursor, 0, 1) : -1, bl);
    kit.walk(cx, kTocTop, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // Box 8 of 19335: BUY / SELL label (stays SELL in state 1).
    const int label_idx = (active == State::kSellSub) ? 1 : std::clamp(v.top_cursor, 0, 1);
    PartsArt::put_msg(kit, cx, kTocTop, 8u, kMsgTopLabel0 + static_cast<uint32_t>(label_idx));

    // Car block (19305) without marks in states 0 and 1.
    cx.car_pkid = kTocCarMode0;
    kit.car_block(cx, nullptr, false);

    if (active == State::kSellSub) {
        const bool leaving = v.state == State::kSellSub && v.state_out >= 0;
        const int64_t sc = std::max<int64_t>(L - (leaving ? v.state_out : v.state_from), 0);
        kit.play_seq(cx, kTocSellSub, leaving ? kSeqSellSubOut : kSeqSellSubIn, sc, false, true);
        const bool open = !leaving && sc >= lens.sell_sub_in;
        // 19362: 18 gold light, 19 white rows.
        PartsArt::light_children(kit, cx, kTocSellSub, 18u,
                                 (open && !under_dlg) ? std::clamp(v.sell_sub_cursor, 0, 1) : -1, bl);
        kit.walk(cx, kTocSellSub, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (open) {
            PartsArt::put_msg(kit, cx, kTocSellSub, 16u, kMsgSellSub0);
            PartsArt::put_msg(kit, cx, kTocSellSub, 17u, kMsgSellSub1);
        }
    }
}

void PartsShopArt::draw_cat_and_rows(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                     const PartsShop& v, const game::DealerData& data, const SeqLens& lens,
                                     bool on_rows, bool under_dlg) {
    const int ci = std::clamp(v.g, 0, 7);
    const bool has_t = v.has_turbo(data);
    const int64_t bt = std::max<int64_t>(L - v.cat_enter_from, 0);
    const int64_t pt = std::max<int64_t>(L - v.cat_page_from, 0);

    // 1. Background / title (19337) drawn first so the category page is visible over it.
    kit.play_seq(cx, kTocCatIcons, kSeqCatIconsIn, bt, false, true);
    kit.play_seq(cx, kTocCatIcons, kSeqCatIconsLoop, bt, true, true);
    kit.walk(cx, kTocCatIcons, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // 2. Category page drawn between title and icon bar so its big letter sits behind the icon band.
    if (ci == 1 && !has_t) {
        kit.play_seq(cx, kTocPageNoTurbo, kSeqPageNoTurbo, pt, false, true);
        kit.walk(cx, kTocPageNoTurbo, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (pt >= lens.page_no_turbo_in) {
            PartsArt::put_msg(kit, cx, kTocPageNoTurbo, 0u, 0xD57u, {}, kPriceWordBank);
            dayshop::DayShopArt::put_price_box(kit, cx, kTocPageNoTurbo, 1u, game::part_price_k(data, game::kBoltOnTurboId));
        }
    } else if (ci == 5) {
        // 19345 (shop tyre page): 56 = FRONT, 57 = REAR; rows r=0..3 (groups 58..61), 62 gold, 63 white.
        const uint32_t pk = kTocPagePkg[5];
        kit.play_seq(cx, pk, kPageSeqIn[5], pt, false, true);
        const bool show_texts = L >= v.cat_page_from + lens.page_in[5];
        const double bl = PartsArt::blink(kit, kSeqBlink, 0, L - v.blink_from);
        PartsArt::light_children(kit, cx, pk, 62u,
                                 (on_rows && !under_dlg && show_texts) ? std::clamp(v.row, 0, 3) : -1, bl);
        kit.walk(cx, pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (show_texts && data.valid) {
            PartsArt::put_msg(kit, cx, pk, 56u, kMsgFront, {}, kTyreHeaderBank);
            PartsArt::put_msg(kit, cx, pk, 57u, kMsgRear, {}, kTyreHeaderBank);
            const uint8_t* db = game::shop_db_rec(data, v.rec.data());
            for (int r = 0; r < 4; ++r) {
                const bool enabled = game::shop_row_enabled(data, db, v.rec.data(), 5, r);
                const int a = enabled ? 128 : kDimAlpha;
                const uint32_t base = static_cast<uint32_t>(3 * r);
                PartsArt::put_msg(kit, cx, pk, base, kMsgKindBase + 0x19u + static_cast<uint32_t>(r), {}, kPriceWordBank, a);
                const auto axle_text = [&](int type, int level) {
                    if (type != r) return InfoText::message(kit, kMsgNoneDash);
                    return level == 0 ? InfoText::message(kit, kMsgNormal) : CarPagesArt::part_level(kit, 0x19 + r, level);
                };
                PartsArt::put_glyphs(kit, cx, pk, base + 1u, axle_text(v.rec[0x29], v.rec[0x2A]));
                PartsArt::put_glyphs(kit, cx, pk, base + 2u, axle_text(v.rec[0x2D], v.rec[0x2E]));
            }
        }
    } else {
        PartsArt::CategoryPageParams p;
        p.cat = ci;
        p.pk = kTocPagePkg[ci];
        p.seq_in = kPageSeqIn[ci];
        p.page_from = v.cat_page_from;
        p.text_ready = p.page_from + lens.page_in[ci];
        p.is_to = false;
        p.on_rows = on_rows;
        p.under_dlg = under_dlg;
        p.shop_mode = true;
        p.bolt_on_turbo = v.bolt_on_turbo(data);
        p.turbo_remove_k = game::kTurboRemoveCostK;
        p.row = v.row;
        p.row_top = v.row_top;
        p.row_prev_top = v.row_prev_top;
        p.row_scroll_dir = v.row_scroll_dir;
        p.row_scroll_from = v.row_scroll_from;
        p.dress_scrolling = ci == 7 && v.dress_scrolling(L, lens);
        p.total_rows = game::shop_row_count(ci);
        uint32_t enabled = 0;
        const uint8_t* db = game::shop_db_rec(data, v.rec.data());
        for (int i = 0; i < p.total_rows && i < 16; ++i) {
            if (game::shop_row_enabled(data, db, v.rec.data(), ci, i)) enabled |= (1u << i);
        }
        p.rows_enabled = enabled;
        p.r1_from = (on_rows && (ci == 0 || ci == 1)) ? v.state_from : -1;
        p.blink_from = v.blink_from;
        p.arrow_from = v.arrow_from;
        p.rec = v.rec.data();
        p.parts = &data.parts;
        p.valid = data.valid;
        p.entry_mode = 2;  // 10 dress-up rows (0x1D..0x26) in PARTS SHOP
        PartsArt::draw_category_page(kit, cx, p);
    }

    // 3. Icon bar and category label (19338).
    kit.play_seq(cx, kTocCatBar, kSeqCatBarIn, bt, false, true);
    const uint32_t mask = on_rows ? (1u << ci) : 0xFFu;
    PartsArt::mask_children(kit, cx, kTocCatBar, 0x1Du, mask);
    const double bl = PartsArt::blink(kit, kSeqBlink, 0, L - v.blink_from);
    PartsArt::light_children(kit, cx, kTocCatBar, 0x1Eu, (on_rows || under_dlg) ? -1 : ci, bl);
    kit.walk(cx, kTocCatBar, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    const uint32_t label_msg = (ci == 1 && !has_t) ? 0xD57u : (kMsgCatNameBase + static_cast<uint32_t>(ci));
    PartsArt::put_msg(kit, cx, kTocCatBar, 0x1Au, label_msg);

    // 4. Car block (19305) without marks in states 0x10 and 0x11.
    cx.car_pkid = kTocCarMode0;
    kit.car_block(cx, nullptr, false);
}

void PartsShopArt::draw_maker_list(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                   const PartsShop& v, const game::DealerData& data, const SeqLens& lens,
                                   bool under_dlg, bool skip_layer15) {
    Util::draw_frame(kit, cx, kTocFrameList, skip_layer15);
    Util::draw_tab(kit, cx, tab_title_text(kit, v));

    const bool leaving = v.state == State::kMakerList && v.state_out >= 0;
    const int64_t t = std::max<int64_t>(L - (leaving ? v.state_out : v.state_from), 0);
    kit.play_seq(cx, kTocMakerList, leaving ? kSeqMakerOut : kSeqMakerIn, t, false, true);
    const bool show_texts = !leaving && t >= lens.maker_in;
    const int rc = v.current_cat();
    int fitted_maker = -1;
    if (show_texts && data.valid) {
        for (int i = 0; i < kMakerCount; ++i) {
            if (game::shop_maker_fitted(data.parts, v.rec.data(), rc, i)) { fitted_maker = i; break; }
        }
    }
    const double bl = PartsArt::blink(kit, kSeqBlink, 0, L - v.blink_from);
    // 19351: 50 fitted marks, 51 gold light (20..24), 52 white rows (40..44).
    PartsArt::light_children(kit, cx, kTocMakerList, 50u, fitted_maker, 1.0);
    PartsArt::light_children(kit, cx, kTocMakerList, 51u,
                             (show_texts && !under_dlg) ? std::clamp(v.maker, 0, kMakerCount - 1) : -1, bl);
    kit.walk(cx, kTocMakerList, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    if (show_texts) {
        const uint32_t maker_base = v.g == 0 ? 0x9A5u : 0x9AAu;
        const Glyphs suffix = InfoText::message(kit, 0xD97u);
        for (int i = 0; i < kMakerCount; ++i) {
            const Glyphs name = concat(InfoText::message(kit, maker_base + static_cast<uint32_t>(i)), suffix);
            PartsArt::put_glyphs(kit, cx, kTocMakerList, 45u + static_cast<uint32_t>(i), name);
        }
    }

    PartsArt::draw_part_picture(kit, cx, v.g, v.row, rc, v.rec.data(), v.state_from);
    Util::draw_bottom_bar(kit, cx, row_title_text(kit, v), fitted_row_summary(kit, v, data));

    cx.car_pkid = kTocCarMode0;
    kit.car_block(cx, nullptr, false);
}

void PartsShopArt::draw_item_or_muffler_list(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                             const PartsShop& v, const game::DealerData& data, const SeqLens& lens,
                                             const IFileSource* game, bool under_dlg, bool skip_layer15) {
    const bool is_fixed = (v.state == State::kFixedItem || (under_dlg && v.under == State::kFixedItem));
    const bool is_item_list = (v.state == State::kItemList || (under_dlg && v.under == State::kItemList));
    const bool is_tyre = (v.g == 5);
    const int rc = v.current_cat();
    const bool has_maker_step = (v.g == 0 || (v.g == 1 && v.row >= 1 && v.row <= 3));

    Util::draw_frame(kit, cx, is_fixed ? kTocFrameDress : kTocFrameList, skip_layer15, v.g == 7);
    Util::draw_tab(kit, cx, tab_title_text(kit, v));

    if (has_maker_step) {
        kit.walk(cx, kTocListTitle, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        const uint32_t maker_base = v.g == 0 ? 0x9A5u : 0x9AAu;
        PartsArt::put_msg(kit, cx, kTocListTitle, 3u, maker_base + static_cast<uint32_t>(std::clamp(v.maker, 0, kMakerCount - 1)));
    }

    if (is_tyre) Util::draw_tyre_bar(kit, cx, v);

    if (!is_fixed) {
        const bool leaving = (v.state == State::kItemList || v.state == State::kMufflerList) && v.state_out >= 0;
        const int64_t t = std::max<int64_t>(L - (leaving ? v.state_out : v.state_from), 0);
        const bool scrolling = !under_dlg && v.list_scrolling(L, lens);
        kit.play_seq(cx, kTocList19367, leaving ? kSeq19367Out : kSeq19367In, t, false, true);
        if (scrolling) kit.play_seq(cx, kTocList19367, v.item_scroll_dir > 0 ? kSeq19367Down : kSeq19367Up, L - v.item_scroll_from, false, true);

        const int n = static_cast<int>(v.items.size());
        const bool show_texts = !leaving && t >= lens.list_in;
        const double bl = PartsArt::blink(kit, kSeqBlink, 0, L - v.blink_from);
        const double abl = under_dlg ? 0.0 : PartsArt::blink(kit, kSeqArrows, 2, L - v.arrow_from);
        cx.ov[{kTocList19367, 0u}][kPropAlpha] = (show_texts && v.item_top > 0) ? abl : 0.0;
        cx.ov[{kTocList19367, 1u}][kPropAlpha] = (show_texts && v.item_top + kListVisible < n) ? abl : 0.0;
        // 19367: 58 arrows, 59 marks, 61 gold light, 62 white rows.
        PartsArt::light_children(kit, cx, kTocList19367, 61u,
                                 (show_texts && !under_dlg && n > 0) ? (v.item_cursor - v.item_top) : -1, bl);
        for (int c = 0; c <= kListVisible; ++c) {
            const int idx = PartsArt::entry_at(c, kListVisible, v.item_top, v.item_prev_top, scrolling);
            if (idx < 0 || idx >= n) {
                PartsArt::hide_child(kit, cx, kTocList19367, 61u, c);
                PartsArt::hide_child(kit, cx, kTocList19367, 62u, c);
            }
            const bool mark = show_texts && data.valid && idx >= 0 && idx < n &&
                              game::is_installed_side(data.parts, v.rec.data(), rc, v.items[static_cast<size_t>(idx)], v.side);
            cx.ov[{kTocList19367, 2u + static_cast<uint32_t>(c)}][kPropAlpha] = mark ? 1.0 : 0.0;
        }
        kit.walk(cx, kTocList19367, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (show_texts && data.valid) {
            for (int c = 0; c <= kListVisible; ++c) {
                const int idx = PartsArt::entry_at(c, kListVisible, v.item_top, v.item_prev_top, scrolling);
                if (idx < 0 || idx >= n) continue;
                const game::Part p = data.parts.part(v.items[static_cast<size_t>(idx)]);
                const Glyphs row_txt = is_item_list ? CarPagesArt::part_level(kit, p.cat, p.level)
                                                    : PartsArt::part_value_for_list(kit, data.parts, p);
                PartsArt::put_glyphs(kit, cx, kTocList19367, 8u + static_cast<uint32_t>(c), row_txt);
            }
        }
    }

    Util::draw_price_box(kit, cx, v.buy_price_k(data));
    if (has_maker_step) Util::draw_bottom_bar(kit, cx, row_title_text(kit, v), fitted_row_summary(kit, v, data));

    if (!v.uses_3d_preview()) {
        PartsArt::draw_part_picture(kit, cx, v.g, v.row, rc, v.rec.data(), v.state_from);
    }

    // Car figures with marks against preview record (not shown on tyres/wheels, section 10).
    if (!is_tyre && v.g != 6) {
        Util::draw_car_stats_mode(kit, cx, kTocCarMode0, game, v, data, v.hovered_id());
    }
}

void PartsShopArt::draw_option_or_tip(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                      const PartsShop& v, const game::DealerData& data, const SeqLens& lens,
                                      const IFileSource* game, bool under_dlg, bool skip_layer15) {
    const bool is_tip = (v.state == State::kMufflerTip || (under_dlg && v.under == State::kMufflerTip));
    const int count = is_tip ? 9 : (v.g == 3 ? 4 : 3);
    Util::draw_frame(kit, cx, kTocFrameList, skip_layer15, skip_layer15 && v.g != 2);
    Util::draw_tab(kit, cx, tab_title_text(kit, v));

    const bool leaving = (v.state == State::kOptionList || v.state == State::kMufflerTip) && v.state_out >= 0;
    const int64_t t = std::max<int64_t>(L - (leaving ? v.state_out : v.state_from), 0);
    const bool scrolling = !under_dlg && v.list_scrolling(L, lens);
    kit.play_seq(cx, kTocList19367, leaving ? kSeq19367Out : kSeq19367In, t, false, true);
    if (scrolling) kit.play_seq(cx, kTocList19367, v.item_scroll_dir > 0 ? kSeq19367Down : kSeq19367Up, L - v.item_scroll_from, false, true);

    const bool show_texts = !leaving && t >= lens.list_in;
    const double bl = PartsArt::blink(kit, kSeqBlink, 0, L - v.blink_from);
    const double abl = under_dlg ? 0.0 : PartsArt::blink(kit, kSeqArrows, 2, L - v.arrow_from);
    cx.ov[{kTocList19367, 0u}][kPropAlpha] = (show_texts && v.opt_top[0] > 0) ? abl : 0.0;
    cx.ov[{kTocList19367, 1u}][kPropAlpha] = (show_texts && v.opt_top[0] + kListVisible < count) ? abl : 0.0;
    PartsArt::light_children(kit, cx, kTocList19367, 61u,
                             (show_texts && !under_dlg) ? (v.opt_cursor[0] - v.opt_top[0]) : -1, bl);
    // The tip mark stands at the current tip, whichever muffler was chosen.
    const int fitted = is_tip ? (v.rec[0x1C] + 3 * v.rec[0x1D])
                     : v.current_cat() == 0x15 ? (v.rec[0x25] ? v.rec[0x26] : -1)
                     : v.current_cat() == 0x21 ? (v.rec[0x35] ? v.rec[0x36] : -1)
                     : v.current_cat() == 0x25 ? (v.rec[0x3D] ? v.rec[0x3E] : -1) : -1;
    for (int c = 0; c <= kListVisible; ++c) {
        const int idx = PartsArt::entry_at(c, kListVisible, v.opt_top[0], v.item_prev_top, scrolling);
        if (idx < 0 || idx >= count) {
            PartsArt::hide_child(kit, cx, kTocList19367, 61u, c);
            PartsArt::hide_child(kit, cx, kTocList19367, 62u, c);
        }
        cx.ov[{kTocList19367, 2u + static_cast<uint32_t>(c)}][kPropAlpha] = (show_texts && idx >= 0 && idx == fitted) ? 1.0 : 0.0;
    }
    kit.walk(cx, kTocList19367, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (show_texts) {
        for (int c = 0; c <= kListVisible; ++c) {
            const int idx = PartsArt::entry_at(c, kListVisible, v.opt_top[0], v.item_prev_top, scrolling);
            if (idx < 0 || idx >= count) continue;
            PartsArt::put_glyphs(kit, cx, kTocList19367, 8u + static_cast<uint32_t>(c), option_text(kit, v, idx));
        }
    }

    Util::draw_price_box(kit, cx, v.buy_price_k(data));
    if (!v.uses_3d_preview()) {
        PartsArt::draw_part_picture(kit, cx, v.g, v.row, v.current_cat(), v.rec.data(), v.state_from);
    } else {
        Util::draw_car_stats_mode(kit, cx, kTocCarMode0, game, v, data, v.hovered_id());
    }
}

void PartsShopArt::draw_tyre_side(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                  const PartsShop& v, const game::DealerData& data, const SeqLens& lens,
                                  bool under_dlg, bool skip_layer15) {
    Util::draw_frame(kit, cx, kTocFrameList, skip_layer15, skip_layer15 && v.g != 2);
    Util::draw_tab(kit, cx, tab_title_text(kit, v));
    kit.walk(cx, kTocTyreSideTitle, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (data.valid && v.selected_id >= 0) {
        const game::Part p = data.parts.part(v.selected_id);
        PartsArt::put_glyphs(kit, cx, kTocTyreSideTitle, 3u, CarPagesArt::part_level(kit, p.cat, p.level));
    }
    Util::draw_tyre_bar(kit, cx, v);

    const bool leaving = v.state == State::kTyreSide && v.state_out >= 0;
    const int64_t t = std::max<int64_t>(L - (leaving ? v.state_out : v.state_from), 0);
    kit.play_seq(cx, kTocList19367, leaving ? kSeq19367Out : kSeq19367In, t, false, true);
    const bool show_texts = !leaving && t >= lens.list_in;
    const double bl = PartsArt::blink(kit, kSeqBlink, 0, L - v.blink_from);
    PartsArt::light_children(kit, cx, kTocList19367, 61u, (show_texts && !under_dlg) ? v.side : -1, bl);
    cx.ov[{kTocList19367, 0u}][kPropAlpha] = 0.0;
    cx.ov[{kTocList19367, 1u}][kPropAlpha] = 0.0;
    for (int c = 0; c <= kListVisible; ++c) {
        if (c >= 3) {
            PartsArt::hide_child(kit, cx, kTocList19367, 61u, c);
            PartsArt::hide_child(kit, cx, kTocList19367, 62u, c);
        }
        cx.ov[{kTocList19367, 2u + static_cast<uint32_t>(c)}][kPropAlpha] = 0.0;
    }
    kit.walk(cx, kTocList19367, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (show_texts) {
        for (int c = 0; c < 3; ++c) {
            PartsArt::put_glyphs(kit, cx, kTocList19367, 8u + static_cast<uint32_t>(c), option_text(kit, v, c));
        }
    }

    Util::draw_price_box(kit, cx, v.buy_price_k(data));
    PartsArt::draw_part_picture(kit, cx, v.g, v.row, v.current_cat(), v.rec.data(), v.state_from);
}

void PartsShopArt::draw_wing_options(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                     const PartsShop& v, const game::DealerData& data, const SeqLens& lens,
                                     const IFileSource* game, bool under_dlg, bool skip_layer15) {
    const State active = under_dlg ? v.under : v.state;
    Util::draw_frame(kit, cx, kTocFrameList, skip_layer15, skip_layer15 && v.g != 2);
    Util::draw_tab(kit, cx, tab_title_text(kit, v));

    const bool leaving = !under_dlg && v.state_out >= 0;
    const int64_t t = std::max<int64_t>(L - (leaving ? v.state_out : v.state_from), 0);
    kit.play_seq(cx, kTocWingList, leaving ? kSeqWingOut : kSeqWingIn, t, false, true);
    const bool types = active == State::kItemList;   // the four wings themselves
    const int cnt = types ? static_cast<int>(v.items.size()) : active == State::kWingPoint ? 2 : active == State::kWingStay ? 4 : 3;
    const int cur = types ? v.item_cursor : active == State::kWingPoint ? v.opt_cursor[1] : active == State::kWingStay ? v.opt_cursor[0] : v.opt_cursor[2];
    int fitted = v.rec[0x39] == 0 || types ? -1 : active == State::kWingPoint ? v.rec[0x3A] : active == State::kWingStay ? v.rec[0x3B] : v.rec[0x3C];
    for (int c = 0; types && data.valid && c < cnt; ++c) {
        if (game::is_installed_side(data.parts, v.rec.data(), v.current_cat(), v.items[static_cast<size_t>(c)], 0)) fitted = c;
    }
    const bool show_texts = !leaving && t >= lens.wing_in;
    const double bl = PartsArt::blink(kit, kSeqBlink, 0, L - v.blink_from);
    // 19361: 40 marks, 41 gold light, 42 white rows.
    PartsArt::light_children(kit, cx, kTocWingList, 40u,
                             (show_texts && fitted >= 0 && fitted < cnt) ? fitted : -1, 1.0);
    PartsArt::light_children(kit, cx, kTocWingList, 41u, (show_texts && !under_dlg) ? cur : -1, bl);
    for (int c = 0; c < 4; ++c) {
        if (c >= cnt) {
            PartsArt::hide_child(kit, cx, kTocWingList, 41u, c);
            PartsArt::hide_child(kit, cx, kTocWingList, 42u, c);
        }
    }
    kit.walk(cx, kTocWingList, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (show_texts) {
        const uint32_t msg = active == State::kWingPoint ? 0xE05u : active == State::kWingStay ? 0xE03u : 0xE04u;
        const Glyphs sp = InfoText::message(kit, kMsgSpace);
        for (int c = 0; c < cnt; ++c) {
            if (types) {
                if (!data.valid) break;
                const game::Part p = data.parts.part(v.items[static_cast<size_t>(c)]);
                PartsArt::put_glyphs(kit, cx, kTocWingList, 0x24u + static_cast<uint32_t>(c), CarPagesArt::part_level(kit, p.cat, p.level));
                continue;
            }
            PartsArt::put_glyphs(kit, cx, kTocWingList, 0x24u + static_cast<uint32_t>(c),
                                 concat(concat(InfoText::message(kit, msg), sp), InfoText::message(kit, 0x326u, {c + 1})));
        }
    }

    Util::draw_price_box(kit, cx, v.buy_price_k(data));
    Util::draw_car_stats_mode(kit, cx, kTocCarMode0, game, v, data, v.hovered_id());
}

void PartsShopArt::draw_wheel_brands(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                     const PartsShop& v, const game::DealerData& data, const SeqLens& lens,
                                     bool under_dlg) {
    const int64_t t = std::max<int64_t>(L - v.state_from, 0);
    kit.play_seq(cx, kTocBrandBg, kSeqBrandIn, t, false, true);
    kit.walk(cx, kTocBrandBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    const bool open = t >= lens.brand_in;   // every text comes when the page is complete
    Util::draw_tab(kit, cx, open ? tab_title_text(kit, v) : Glyphs{});

    kit.play_seq(cx, kTocWheelLogo, kSeqWheelLogoIn, t, false, true);
    kit.walk(cx, kTocWheelLogo, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    Util::draw_wheel_bar(kit, cx, v, data, v.state_from, false, open);

    const int top = v.item_top;
    const bool scrolling = !under_dlg && v.list_scrolling(L, lens);
    kit.play_seq(cx, kTocList19367, kSeq19367In, t, false, true);
    if (scrolling) kit.play_seq(cx, kTocList19367, v.item_scroll_dir > 0 ? kSeq19367Down : kSeq19367Up, L - v.item_scroll_from, false, true);
    const bool show_texts = open;
    const double bl = PartsArt::blink(kit, kSeqBlink, 0, L - v.blink_from);
    const double abl = under_dlg ? 0.0 : PartsArt::blink(kit, kSeqArrows, 2, L - v.arrow_from);
    cx.ov[{kTocList19367, 0u}][kPropAlpha] = (show_texts && top > 0) ? abl : 0.0;
    cx.ov[{kTocList19367, 1u}][kPropAlpha] = (show_texts && top + kListVisible < kWheelBrandCount) ? abl : 0.0;
    PartsArt::light_children(kit, cx, kTocList19367, 61u, (show_texts && !under_dlg) ? (v.brand - top) : -1, bl);
    for (int c = 0; c <= kListVisible; ++c) {
        const int idx = PartsArt::entry_at(c, kListVisible, top, v.item_prev_top, scrolling);
        if (idx < 0 || idx >= kWheelBrandCount) {
            PartsArt::hide_child(kit, cx, kTocList19367, 61u, c);
            PartsArt::hide_child(kit, cx, kTocList19367, 62u, c);
        }
        cx.ov[{kTocList19367, 2u + static_cast<uint32_t>(c)}][kPropAlpha] = 0.0;
    }
    kit.walk(cx, kTocList19367, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (show_texts) {
        for (int c = 0; c <= kListVisible; ++c) {
            const int idx = PartsArt::entry_at(c, kListVisible, top, v.item_prev_top, scrolling);
            if (idx < 0 || idx >= kWheelBrandCount) continue;
            PartsArt::put_msg(kit, cx, kTocList19367, 8u + static_cast<uint32_t>(c), 0x920u + static_cast<uint32_t>(idx));
        }
    }
}

void PartsShopArt::draw_wheel_strip_and_opts(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                             const PartsShop& v, const game::DealerData& data, const SeqLens& lens,
                                             bool under_dlg, bool skip_layer15) {
    const State active = under_dlg ? v.under : v.state;
    Util::draw_frame(kit, cx, kTocWheelFrame, skip_layer15);
    Util::draw_tab(kit, cx, tab_title_text(kit, v));
    Util::draw_wheel_bar(kit, cx, v, data, v.state_from);

    // Wheel strip 19359 is not drawn in 0x20 / 0x21 (it went out before 19372 came in).
    const bool on_strip = (active == State::kWheelStrip);
    const double bl = PartsArt::blink(kit, kSeqBlink, 0, L - v.blink_from);
    if (on_strip) {
        const bool leaving_strip = (v.state == State::kWheelStrip && v.state_out >= 0);
        const int64_t st = std::max<int64_t>(L - (leaving_strip ? v.state_out : v.state_from), 0);
        const bool scrolling = !under_dlg && v.list_scrolling(L, lens);
        kit.play_seq(cx, kTocWheelStrip, leaving_strip ? kSeqWheelOut : kSeqWheelIn, st, false, true);
        if (scrolling) kit.play_seq(cx, kTocWheelStrip, v.item_scroll_dir > 0 ? kSeqWheelNext : kSeqWheelPrev, L - v.item_scroll_from, false, true);

        const int n = static_cast<int>(v.items.size());
        const bool show_strip = !leaving_strip && st >= lens.wheel_in;
        const double abl = !under_dlg ? PartsArt::blink(kit, kSeqArrows, 2, L - v.arrow_from) : 0.0;
        cx.ov[{kTocWheelStrip, 0xBu}][kPropAlpha] = (show_strip && v.item_top > 0) ? abl : 0.0;
        cx.ov[{kTocWheelStrip, 0xCu}][kPropAlpha] = (show_strip && v.item_top + kWheelVisible < n) ? abl : 0.0;
        for (int c = 0; c < 9; ++c) {
            const uint32_t k = static_cast<uint32_t>(c);
            const int idx = PartsArt::entry_at(c, kWheelVisible, v.item_top, v.item_prev_top, scrolling);
            if (idx < 0 || idx >= n) {
                cx.ov[{kTocWheelStrip, 0xDu + k}][kPropAlpha] = cx.ov[{kTocWheelStrip, 0x16u + k}][kPropAlpha] = 0.0;
            } else {
                const int id = v.items[static_cast<size_t>(idx)];
                cx.frame_ov[{kTocWheelStrip, 0xDu + k}] = id == 0x26B ? 0xA9u : static_cast<uint32_t>(std::max(0, id - 0x26C));
            }
            if (c < kWheelVisible) {
                cx.ov[{kTocWheelStrip, k}][kPropAlpha] = (show_strip && !under_dlg && v.item_top + c == v.item_cursor) ? bl : 0.0;
            }
        }
        const int cur_id = (!v.items.empty() && v.item_cursor >= 0 && v.item_cursor < n) ? v.items[static_cast<size_t>(v.item_cursor)] : -1;
        cx.ov[{kTocWheelStrip, 8u}][kPropAlpha] = (show_strip && data.valid && game::is_installed_side(data.parts, v.rec.data(), game::PartList::kWheel, cur_id, v.side)) ? 1.0 : 0.0;
        cx.ov[{kTocWheelStrip, 9u}][kPropAlpha] = (show_strip && data.valid && cur_id == game::installed_id(data.parts, v.rec.data(), game::PartList::kWheel, 1)) ? 1.0 : 0.0;
        cx.ov[{kTocWheelStrip, 10u}][kPropAlpha] = (show_strip && data.valid && cur_id == game::installed_id(data.parts, v.rec.data(), game::PartList::kWheel, 2)) ? 1.0 : 0.0;
        kit.walk(cx, kTocWheelStrip, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (show_strip && cur_id >= 0 && data.valid) {
            PartsArt::put_glyphs(kit, cx, kTocWheelStrip, 0x1Fu,
                                 CarPagesArt::wheel_value(kit, data.parts, data.parts.part(cur_id).level));
        }
    }

    if (active == State::kWheelOffset || active == State::kWheelSide) {
        const bool leaving = !under_dlg && v.state_out >= 0;
        const int64_t ot = std::max<int64_t>(L - (leaving ? v.state_out : v.state_from), 0);
        kit.play_seq(cx, kTocWheelOpt, leaving ? kSeqOffsetOut : kSeqOffsetIn, ot, false, true);
        const bool show_opt = !leaving && ot >= lens.offset_in;
        const int cur = active == State::kWheelSide ? v.side : v.opt_cursor[0];
        // 19372: 27 gold light, 28 white rows.
        PartsArt::light_children(kit, cx, kTocWheelOpt, 27u, (show_opt && !under_dlg) ? cur : -1, bl);
        kit.walk(cx, kTocWheelOpt, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (show_opt) {
            for (int c = 0; c < 3; ++c) {
                PartsArt::put_glyphs(kit, cx, kTocWheelOpt, 0x18u + static_cast<uint32_t>(c), option_text(kit, v, c));
            }
        }
    }

    Util::draw_price_box(kit, cx, v.buy_price_k(data));
}

void PartsShopArt::draw_sell_list(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                  const PartsShop& v, const game::DealerData& data, const SeqLens& lens,
                                  const IFileSource* game, bool from_store, bool under_dlg) {
    // Only the background 19336 with its loop (19335 and 19362 are not drawn in sell lists/panels).
    Util::draw_top_bg(kit, cx, L, v);

    const int64_t pt = std::max<int64_t>(L - v.state_from, 0);
    kit.play_seq(cx, kTocSellPanel, kSeqSellListIn, pt, false, true);
    // 19363 part 2 is EQUIPMENT (state 5 only); state 0xB uses 19573 (PARTS TABLE).
    if (from_store) cx.ov[{kTocSellPanel, 2u}][kPropAlpha] = 0.0;
    kit.walk(cx, kTocSellPanel, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (from_store) {
        kit.play_seq(cx, kTocScrapTitle, kSeqScrapTitleIn, pt, false, true);
        cx.ov[{kTocScrapTitle, 0u}][kPropAlpha] = 0.0;   // the words SCRAP PARTS belong to the PARTS LIBRARY
        kit.walk(cx, kTocScrapTitle, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    }

    int32_t hovered_sell_k = 0;
    int hovered_part_id = -1;
    std::vector<game::PartList::Spare> spares;
    if (data.valid) {
        spares.reserve(v.sell_entries.size());
        for (const game::SellEntry& e : v.sell_entries) {
            game::PartList::Spare sp;
            sp.part = data.parts.part(e.id);
            sp.count = e.count;
            sp.installed = !from_store;
            spares.push_back(sp);
        }
        if (!v.sell_entries.empty()) {
            const int ci = std::clamp(v.sell_list.cursor, 0, static_cast<int>(v.sell_entries.size()) - 1);
            hovered_sell_k = v.sell_entries[static_cast<size_t>(ci)].sell_k;
            hovered_part_id = v.sell_entries[static_cast<size_t>(ci)].id;
        }
    }

    CarPagesArt::SparesDraw sd;
    sd.list = &spares;
    sd.parts = &data.parts;
    sd.view = &v.sell_list;
    sd.page_from = v.state_from;
    sd.page_out = -1;
    sd.steady_from = v.state_from + lens.sell_list_in - 1;
    sd.seq_in = 0x20C;
    sd.texts_from = v.state_from + lens.sell_list_in;
    sd.active = !under_dlg && v.fade_out_at < 0 && v.leave_at < 0;
    sd.show_fitted = !from_store;
    sd.show_title = false;
    sd.show_count = from_store;
    CarPagesArt::draw_spares(kit, cx, sd);

    PartsArt::put_msg(kit, cx, kTocSellPanel, 3u, kMsgSellPrice, {}, kPriceWordBank);
    dayshop::DayShopArt::put_price_box(kit, cx, kTocSellPanel, 4u, hovered_sell_k);

    // Car figures with marks against stock from 19739 (only in state 5 fitted list, not state 0xB store list).
    if (!from_store && hovered_part_id >= 0) {
        Util::draw_car_stats_mode(kit, cx, kTocCarMode2, game, v, data, hovered_part_id, true);
    }
}

void PartsShopArt::draw_sell_panel(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                   const PartsShop& v, const game::DealerData& data, const SeqLens& lens) {
    const bool leaving = v.state_out >= 0;
    const int64_t c = std::max<int64_t>(L - (leaving ? v.state_out : v.state_from), 0);
    const double bl = PartsArt::blink(kit, kSeqBlink, 0, L - v.blink_from);
    const Glyphs name = (data.valid && v.selected_id >= 0 && v.selected_id < game::PartList::kParts)
                        ? CarPagesArt::part_name(kit, data.parts, data.parts.part(v.selected_id))
                        : Glyphs{};

    if (v.state == State::kSellSide) {
        kit.play_seq(cx, kTocSellSide, leaving ? kSeqSellSideOut : kSeqSellSideIn, c, false, true);
        const bool open = !leaving && c >= lens.sell_side_in;
        // 19725: 59 gold light, 60 white rows.
        PartsArt::light_children(kit, cx, kTocSellSide, 59u, open ? std::clamp(v.sell_side, 0, 2) : -1, bl);
        kit.walk(cx, kTocSellSide, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (!open) return;
        const bool is_wheel = (v.selected_id >= 0x26B && v.selected_id < 0x30E);
        PartsArt::put_msg(kit, cx, kTocSellSide, 0x33u, is_wheel ? 0xD8Fu : 0xD90u);
        PartsArt::put_msg(kit, cx, kTocSellSide, 0x34u, kMsgSellPrice, {}, kPriceWordBank);
        dayshop::DayShopArt::put_price_box(kit, cx, kTocSellSide, 0x35u, v.sell_total_k());
        for (int i = 0; i < 3; ++i) {
            PartsArt::put_msg(kit, cx, kTocSellSide, 0x36u + static_cast<uint32_t>(i),
                              kMsgSideBase + static_cast<uint32_t>(i));
        }
        PartsArt::put_msg(kit, cx, kTocSellSide, 1u, kMsgCount, {v.sell_side == 0 ? 2 : 1, 2});
    } else if (v.state == State::kSellQty) {
        kit.play_seq(cx, kTocSellQty, leaving ? kSeqSellQtyOut : kSeqSellQtyIn, c, false, true);
        const bool open = !leaving && c >= lens.sell_qty_in;
        cx.ov[{kTocSellQty, 0x20u}][kPropAlpha] = (open && v.sell_max_qty > 1) ? PartsArt::blink(kit, kSeqArrows, 2, L - v.arrow_from) : 0.0;
        kit.walk(cx, kTocSellQty, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (!open) return;
        if (!name.empty()) PartsArt::put_glyphs(kit, cx, kTocSellQty, 0u, name);
        PartsArt::put_msg(kit, cx, kTocSellQty, 1u, kMsgCount, {v.sell_qty, v.sell_max_qty});
        PartsArt::put_msg(kit, cx, kTocSellQty, 0x1Du, kMsgSellPrice, {}, kPriceWordBank);
        dayshop::DayShopArt::put_price_box(kit, cx, kTocSellQty, 0x1Eu, v.sell_total_k());
    } else if (v.state == State::kSellConfirm || v.state == State::kSellStoreConfirm) {
        kit.play_seq(cx, kTocSellAsk, leaving ? kSeqSellAskOut : kSeqSellAskIn, c, false, true);
        const bool open = !leaving && c >= lens.sell_ask_in;
        // 19497: 50 gold light, 51 white rows.
        PartsArt::light_children(kit, cx, kTocSellAsk, 50u, open ? std::clamp(v.ask, 0, 1) : -1, bl);
        kit.walk(cx, kTocSellAsk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (!open) return;
        if (!name.empty()) PartsArt::put_glyphs(kit, cx, kTocSellAsk, 0u, name);
        const bool is_store = (v.state == State::kSellStoreConfirm);
        PartsArt::put_msg(kit, cx, kTocSellAsk, 1u, kMsgCount,
                          is_store ? std::vector<garage::TextArg>{v.sell_qty, v.sell_max_qty}
                                   : std::vector<garage::TextArg>{1, 1});
        PartsArt::question(kit, cx, kTocSellAsk, 0x2Bu, InfoText::message(kit, 0xD7Bu));
        PartsArt::put_msg(kit, cx, kTocSellAsk, 0x2Cu, kMsgSellPrice, {}, kPriceWordBank);
        dayshop::DayShopArt::put_price_box(kit, cx, kTocSellAsk, 0x2Du, v.sell_total_k());
        PartsArt::put_msg(kit, cx, kTocSellAsk, 0x2Eu, kMsgYes);
        PartsArt::put_msg(kit, cx, kTocSellAsk, 0x2Fu, kMsgNo);
    } else if (v.state == State::kSellConfirmTurbo || v.state == State::kSellConfirmSettings || v.state == State::kSellConfirmRom) {
        kit.play_seq(cx, kTocSellAsk2, leaving ? kSeqSellAsk2Out : kSeqSellAsk2In, c, false, true);
        const bool open = !leaving && c >= lens.sell_ask2_in;
        // 19498: 50 gold light, 51 white rows.
        PartsArt::light_children(kit, cx, kTocSellAsk2, 50u, open ? std::clamp(v.ask, 0, 1) : -1, bl);
        kit.walk(cx, kTocSellAsk2, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (!open) return;
        if (!name.empty()) PartsArt::put_glyphs(kit, cx, kTocSellAsk2, 0u, name);
        PartsArt::put_msg(kit, cx, kTocSellAsk2, 1u, kMsgCount, {1, 1});
        Glyphs q;
        if (v.state == State::kSellConfirmTurbo) q = InfoText::message(kit, 0xD92u);
        else if (v.state == State::kSellConfirmRom) q = InfoText::message(kit, 0xD7Eu);
        else q = concat(concat(InfoText::message(kit, 0xD7Cu), name), InfoText::message(kit, 0xD7Du));
        PartsArt::question(kit, cx, kTocSellAsk2, 0x2Bu, q);
        PartsArt::put_msg(kit, cx, kTocSellAsk2, 0x2Cu, kMsgSellPrice, {}, kPriceWordBank);
        dayshop::DayShopArt::put_price_box(kit, cx, kTocSellAsk2, 0x2Du, v.sell_total_k());
        PartsArt::put_msg(kit, cx, kTocSellAsk2, 0x2Eu, kMsgYes);
        PartsArt::put_msg(kit, cx, kTocSellAsk2, 0x2Fu, kMsgNo);
    } else if (v.state == State::kSellDone) {
        kit.play_seq(cx, kTocSellDone, leaving ? kSeqSellDoneOut : kSeqSellDoneIn, c, false, true);
        kit.walk(cx, kTocSellDone, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (leaving || c < lens.sell_done_in) return;
        if (!name.empty()) PartsArt::put_glyphs(kit, cx, kTocSellDone, 0u, name);
        PartsArt::put_msg(kit, cx, kTocSellDone, 1u, kMsgCount,
                          v.sell_from_store ? std::vector<garage::TextArg>{v.sell_qty, v.sell_max_qty}
                                            : std::vector<garage::TextArg>{1, 1});
        const Glyphs tail = InfoText::message(kit, 0xD80u);
        const bool has_break = (!name.empty() && name.back() == InfoText::kBreak) || (!tail.empty() && tail.front() == InfoText::kBreak);
        const Glyphs done_msg = has_break ? concat(name, tail) : concat(concat(name, InfoText::message(kit, kMsgBreak)), tail);
        PartsArt::question(kit, cx, kTocSellDone, 0x1Bu, done_msg);
        PartsArt::put_msg(kit, cx, kTocSellDone, 0x1Cu, kMsgSellPrice, {}, kPriceWordBank);
        dayshop::DayShopArt::put_price_box(kit, cx, kTocSellDone, 0x1Du, v.sell_total_k());
    }
}

void PartsShopArt::draw_popup(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                              const PartsShop& v, const game::DealerData& data, const SeqLens& lens) {
    const bool leaving = v.state_out >= 0;
    const int64_t c = std::max<int64_t>(L - (leaving ? v.state_out : v.state_from), 0);
    const double bl = PartsArt::blink(kit, kSeqBlink, 0, L - v.blink_from);
    const Glyphs name = part_dialog_name(kit, v, data, v.selected_id);
    const Glyphs br = InfoText::message(kit, kMsgBreak);

    // Special turbo kit equip question (19731: 37 gold light, 38 white rows).
    if (v.state == State::kEquipTurboAsk) {
        kit.play_seq(cx, kTocTurboAsk, leaving ? kSeqTurboAskOut : kSeqTurboAskIn, c, false, true);
        const bool open = !leaving && c >= lens.turbo_ask_in;
        PartsArt::light_children(kit, cx, kTocTurboAsk, 37u, open ? std::clamp(v.ask, 0, 1) : -1, bl);
        kit.walk(cx, kTocTurboAsk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (!open) return;
        PartsArt::question(kit, cx, kTocTurboAsk, 0x23u, InfoText::message(kit, 0xD91u));
        PartsArt::put_msg(kit, cx, kTocTurboAsk, 0u, kMsgYes);
        PartsArt::put_msg(kit, cx, kTocTurboAsk, 1u, kMsgNo);
        return;
    }

    const bool yes_no = PartsShop::is_yes_no_state(v.state);
    Glyphs text;
    switch (v.state) {
    case State::kBuySpecialNotice: text = InfoText::message(kit, 0xD98u); break;
    case State::kSellSpecialNotice: text = InfoText::message(kit, 0xD8Bu); break;
    case State::kSellNoneFitted: text = InfoText::message(kit, 0xD8Cu); break;
    case State::kSellStoreEmpty: text = InfoText::message(kit, 0xD8Du); break;
    case State::kBoltOnAsk: text = InfoText::message(kit, 0xD5Fu); break;
    case State::kBoltOnDone: text = InfoText::message(kit, 0xD61u); break;
    case State::kRemoveTurboAsk: text = InfoText::message(kit, 0xD60u); break;
    case State::kRemoveTurboDone: text = InfoText::message(kit, 0xD62u); break;
    case State::kTurboMoneyShort:
    case State::kMoneyShort:
    case State::kMufflerMoneyShort: text = InfoText::message(kit, 0x3F3u); break;
    case State::kCannotFit:
    case State::kMufflerCannotFit: text = concat(concat(name, br), InfoText::message(kit, 0xD85u)); break;
    case State::kNeedsTurboKit: text = InfoText::message(kit, 0xD93u); break;
    case State::kSameLevel:
    case State::kMufflerSameLevel: text = InfoText::message(kit, 0xD82u); break;
    case State::kLowerLevel:
    case State::kMufflerLowerLevel: text = InfoText::message(kit, 0xD83u); break;
    case State::kBuyAsk:
    case State::kMufflerBuyAsk: text = concat(concat(name, br), InfoText::message(kit, 0x3F4u)); break;
    case State::kBoughtNotice:
    case State::kBoughtNoticeSide:
    case State::kMufflerBought: text = concat(concat(name, br), InfoText::message(kit, 0x3F5u)); break;
    case State::kEquipAsk:
    case State::kMufflerEquipAsk: text = concat(concat(name, br), InfoText::message(kit, 0x3F6u)); break;
    case State::kBothAsk: text = InfoText::message(kit, 0xD73u); break;
    case State::kEquipped:
    case State::kMufflerEquipped: text = concat(concat(name, br), InfoText::message(kit, 0x3F7u)); break;
    default: break;
    }

    if (yes_no) {
        kit.play_seq(cx, kTocAsk, leaving ? kSeqAskOut : kSeqAskIn, c, false);
        const bool texts = !leaving && c >= lens.ask_in;
        for (int i = 0; i < 2; ++i) {
            cx.ov[{kTocAsk, 8u + static_cast<uint32_t>(i)}][kPropAlpha] = (texts && v.ask == i) ? bl : 0.0;
        }
        kit.walk(cx, kTocAsk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (texts) {
            TestRunArt::Boxes boxes;
            TestRunArt::collect_boxes(kit, kTocAsk, -1, 0.0, 0.0, boxes);
            TestRunArt::text_at(kit, cx, kTocAsk, boxes, 0, kMsgYes, kLatin);
            TestRunArt::text_at(kit, cx, kTocAsk, boxes, 1, kMsgNo, kLatin);
            PartsArt::question(kit, cx, kTocAsk, 35u, text);
        }
    } else {
        kit.play_seq(cx, kTocNotice, leaving ? kSeqNoticeOut : kSeqNoticeIn, c, false);
        kit.walk(cx, kTocNotice, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (!leaving && c >= lens.notice_in) {
            PartsArt::question(kit, cx, kTocNotice, 17u, text);
        }
    }
}

size_t PartsShopArt::draw(const home::HomeArt& kit, int64_t L, const PartsShop& v, const game::DealerData& data,
                          const SeqLens& lens, const IFileSource* game, const saveio::SaveData* save,
                          const GpuTexture& fb, std::vector<GsDraw>& out) {
    if (!v.active(L)) return 0;
    const int64_t gone = v.leave_at >= 0 ? std::max<int64_t>(L - v.leave_at, 0) : 0;
    if (gone >= kFadeOut) return 0;

    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.show = true;
    cx.fb = &fb;
    cx.out = &out;

    if (v.fading_inner(L) && L >= v.fade_out_at + kFadeOut) return 0;

    const bool on_dlg = PartsShop::is_popup_state(v.state);
    const State active = on_dlg ? v.under : v.state;
    const bool in_help = PartsShop::is_help_state(active);
    const bool has_preview = v.uses_3d_preview();
    size_t under = 0;

    // Layer-15 parts of the active frame lie behind the 3D preview.
    if (has_preview) {
        const bool is_wheel = (v.g == 6 || active == State::kWheelStrip || active == State::kWheelOffset ||
                               active == State::kWheelSide);
        const uint32_t frame_pk = is_wheel ? kTocWheelFrame
                                : (active == State::kFixedItem) ? kTocFrameDress : kTocFrameList;
        const size_t base = out.size();
        cx.ov[{kTocFrameList, 6u}][kPropAlpha] = 0.0;   // see draw_frame
        cx.layer_filter = home::HomeArt::Ctx::LayerFilter::kOnly15;
        kit.walk(cx, frame_pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        cx.layer_filter = home::HomeArt::Ctx::LayerFilter::kAll;
        under = out.size() - base;
    }

    if (active == State::kTop || active == State::kSellSub) {
        draw_top_and_sell_sub(kit, cx, L, v, lens, on_dlg);
    } else if (active == State::kSellFittedList || active == State::kSellStoreList) {
        draw_sell_list(kit, cx, L, v, data, lens, game, active == State::kSellStoreList, on_dlg);
    } else if (active == State::kSellSide) {
        draw_sell_list(kit, cx, L, v, data, lens, game, false, true);
        draw_sell_panel(kit, cx, L, v, data, lens);
    } else if (active == State::kSellQty) {
        draw_sell_list(kit, cx, L, v, data, lens, game, true, true);
        draw_sell_panel(kit, cx, L, v, data, lens);
    } else if (active == State::kCatIcons) {
        draw_cat_and_rows(kit, cx, L, v, data, lens, false, on_dlg);
    } else if (active == State::kPartRows) {
        draw_cat_and_rows(kit, cx, L, v, data, lens, true, on_dlg);
    } else if (in_help) {
        const bool is_turbo = (active == State::kHelpTurbo);
        const bool fading = (L - v.help_enter_from < lens.help_in[is_turbo ? 1 : 0]) || v.help_out_from >= 0;
        if (fading) draw_cat_and_rows(kit, cx, L, v, data, lens, true, true);
        PartsArt::draw_help_overlay(kit, cx, is_turbo, v.help_page, v.help_prev, v.help_enter_from,
                                    v.help_out_from, v.help_turn_from, lens.help_in[is_turbo ? 1 : 0], lens.help_turn);
    } else if (active == State::kMakerList) {
        draw_maker_list(kit, cx, L, v, data, lens, on_dlg, has_preview);
    } else if (active == State::kItemList && v.g == 7 && v.row == 7 && v.items.size() <= 4) {
        draw_wing_options(kit, cx, L, v, data, lens, game, on_dlg, has_preview);
    } else if (active == State::kItemList || active == State::kMufflerList || active == State::kFixedItem) {
        draw_item_or_muffler_list(kit, cx, L, v, data, lens, game, on_dlg, has_preview);
    } else if (active == State::kOptionList || active == State::kMufflerTip) {
        draw_option_or_tip(kit, cx, L, v, data, lens, game, on_dlg, has_preview);
    } else if (active == State::kTyreSide) {
        draw_tyre_side(kit, cx, L, v, data, lens, on_dlg, has_preview);
    } else if (active == State::kWingPoint || active == State::kWingStay || active == State::kWingPlate) {
        draw_wing_options(kit, cx, L, v, data, lens, game, on_dlg, has_preview);
    } else if (active == State::kWheelBrands) {
        draw_wheel_brands(kit, cx, L, v, data, lens, on_dlg);
    } else if (active == State::kWheelStrip || active == State::kWheelOffset || active == State::kWheelSide) {
        draw_wheel_strip_and_opts(kit, cx, L, v, data, lens, on_dlg, has_preview);
    }

    // Header (day, money) and help bar; SELECT / SHORT CUT MENU is bright only in state 0.
    // Fitted sell list (state 5) and panels over it (6..0xA, 0xE from fitted) omit the help message strip.
    const bool fitted_sell_view =
        (active == State::kSellFittedList || active == State::kSellSide ||
         ((v.state == State::kSellConfirm || v.state == State::kSellConfirmTurbo ||
           v.state == State::kSellConfirmSettings || v.state == State::kSellConfirmRom ||
           v.state == State::kSellDone) && !v.sell_from_store));
    const bool double_help_msg = (v.state == State::kSellStoreList);
    Util::draw_header_and_help(kit, cx, v.help_bar_msg(save, data), v.state != State::kTop,
                               !fitted_sell_view, double_help_msg, in_help);

    // Popups and sell confirm/done panels over the page, header, and help bar.
    if (v.state == State::kSellConfirm || v.state == State::kSellConfirmTurbo ||
        v.state == State::kSellConfirmSettings || v.state == State::kSellConfirmRom ||
        v.state == State::kSellStoreConfirm || v.state == State::kSellDone) {
        draw_sell_panel(kit, cx, L, v, data, lens);
    } else if (on_dlg) {
        draw_popup(kit, cx, L, v, data, lens);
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

}  // namespace partsshop
