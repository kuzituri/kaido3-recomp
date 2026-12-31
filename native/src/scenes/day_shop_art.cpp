#include "scenes/day_shop_art.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#include "formats/toc.h"
#include "game/dealer.h"
#include "game/new_game.h"
#include "scenes/test_run_art.h"

namespace dayshop {
namespace {

using garage::InfoText;
using garage::TestRunArt;
using garage::TextArg;

// Package TOC ids (dealers.md 2.1, 3.2).
constexpr uint32_t kTocMenuBg = 19331;       // 0x6A
constexpr uint32_t kTocMenuUi = 19330;       // 0x6B
constexpr uint32_t kTocMkBg = 19333;         // 0x6D
constexpr uint32_t kTocMkTitle = 19332;      // 0x6E
constexpr uint32_t kTocMkLogo = 19446;       // 0x0C
constexpr uint32_t kTocMkRow = 19447;        // 0x0D
constexpr uint32_t kTocCarBackdrop = 19334;  // 0x6F
constexpr uint32_t kTocCarList = 19324;      // 0x0A
constexpr uint32_t kTocCarName = 19448;      // 0x0E
constexpr uint32_t kTocColours = 19325;      // 0x0B
constexpr uint32_t kTocPayment = 19588;      // 0x70
constexpr uint32_t kTocTrade = 19589;        // 0x71
constexpr uint32_t kTocConfirm = 19590;      // 0x72
constexpr uint32_t kTocPrice = 19607;        // 0x74
constexpr uint32_t kTocNotice = 19306;       // 6
constexpr uint32_t kTocAsk = 19307;          // 7
constexpr uint32_t kTocHeader = 19301;
constexpr uint32_t kTocHelp = 19241;
// RECORD CHALLENGE (record_challenge.md 5)
constexpr uint32_t kTocRecordMakers = 19317, kTocRecordTitle = 19318, kTocRecordCar = 19319, kTocRecordList = 19320;
constexpr uint32_t kRecordWord = 13, kRecordPoints = 14, kCarPoints = 2, kCarHeader = 3, kCarWord = 4, kCarRp = 5;
constexpr uint32_t kWordMakers = 0x13, kWordCar = 0xB, kWordCaMakers = 0xD, kWordCaCar = 4;   // TIME ATTACK, CA ATTACK
constexpr int kSeqRecordIn = 0x24, kSeqRecordTitle = 0x25, kSeqRecordLoop = 0x3B2, kSeqRecordList = 0x333, kPointsAt = 0xEC68;
constexpr uint32_t kTocRpPrice = 19554, kWordExchangeMakers = 0x10, kWordExchangeCar = 7, kMsgRp = 0xA79, kMsgRpValue = 0x3FD, kMsgBuy = 0xA5C, kMsgAdded = 0xA5D, kMsgShort = 0xA60;
constexpr double kRpX = 520.0, kRpY = 328.0;   // group 2 of 19554
// VS BATTLE (vs_battle.md 3)
constexpr uint32_t kTocVsMakers = 19722, kTocVsCar = 19723, kVsMakersPlate = 13, kVsCarPlate = 1, kVsCarList = 2;
constexpr int kSeqVsMakersIn = 0x384, kSeqVsMakersLoop = 0x385, kSeqVsCarLoop = 0x386;
constexpr uint32_t kMsgShift = 0x343, kMsgPoints = 0x326;

// Sequences.
constexpr int kSeqBlink = 0;
constexpr int kSeqMenuBgIn = 0x3A;
constexpr int kSeqMenuBgLoop = 0x3B;
constexpr int kSeqMenuUiIn = 0x3C;
constexpr int kSeqMkBgIn = 0x4F;
constexpr int kSeqMkBgLoop = 0x3B3;
constexpr int kSeqMkTitleIn = 0x230;
constexpr int kSeqMkLogoIn = 0x26;
constexpr int kSeqMkLogoChange = 0x27;
constexpr int kSeqMkRowIn = 0x2A;
constexpr int kSeqArrows = 0x2B;
constexpr int kSeqName = 0x2C;
constexpr int kSeqDotsIn = 0x2D;
constexpr int kSeqDotsOut = 0x2E;
constexpr int kSeqColIn = 0x31;
constexpr int kSeqColOut = 0x32;
constexpr int kSeqListR1 = 0x276;
constexpr int kSeqPayIn = 0x22A;
constexpr int kSeqPayOut = 0x22B;
constexpr int kSeqTradeIn = 0x22C;
constexpr int kSeqTradeOut = 0x22D;
constexpr int kSeqConfIn = 0x22E;
constexpr int kSeqConfOut = 0x22F;
constexpr int kSeqNoticeIn = 0x08;
constexpr int kSeqNoticeOut = 0x09;
constexpr int kSeqAskIn = 0x0A;
constexpr int kSeqAskOut = 0x0B;

// Node properties.
constexpr int kPropAlpha = 15, kPropBank = 23;

// Fonts / atlas.
constexpr int kFontKanji = 1;
constexpr int kFontLatin = 2;
constexpr uint32_t kCommaCell = 21, kCpCell = 33;
constexpr int kCpBank = 4;
constexpr int kFigureBank = 3;
constexpr uint32_t kKindRight = 20;
constexpr int kHelpX = 24, kHelpY = 393;

// Car list 19324 parts (matching car_select_art.cpp).
constexpr uint32_t kLitDot0 = 4, kDot0 = 24, kNumberBox = 45, kArrows = 46, kEndCaps = 47;
constexpr int kDots = 20;

// Messages.
constexpr uint32_t kMsgMenuLabel0 = 0x3E0;
constexpr uint32_t kMsgYes = 0x2C7, kMsgNo = 0x2C8;
constexpr uint32_t kMsgPayTitle = 0xDA3;
constexpr uint32_t kMsgCash = 0xD9B, kMsgTrade = 0xD9C, kMsgCancel = 0xD9D;
constexpr uint32_t kMsgNoMoney = 0xDA1, kMsgGarageFull = 0xDA2, kMsgNoMoneyTrade = 0xDAF;
constexpr uint32_t kMsgChangeCar = 0xDA4, kMsgPlate = 0xDA5;
constexpr uint32_t kMsgTradeTitle = 0xDAD, kMsgPriceWord = 0xDD3;
constexpr uint32_t kMsgTradeAll = 0xDA6, kMsgTradeCarOnly = 0xDA7, kMsgStateCar = 0xDA8;
constexpr uint32_t kMsgTradeConfirm = 0xDAE;
constexpr uint32_t kNoticeText = 17, kAskText = 35;

constexpr double kDisabledAlpha = 0.3;
constexpr int64_t kLogoShown = 24;

// Maker logo frame by maker id 0..17 (FUN_0021F720, dealers.md 3.1).
constexpr uint32_t kMakerFrames[18] = {1, 5, 8, 9, 10, 11, 16, 17, 18, 0, 2, 6, 7, 12, 13, 14, 19, 15};

}  // namespace

uint32_t DayShopArt::maker_frame(int maker_id) {
    if (maker_id < 0 || maker_id >= 18) return 0;
    return kMakerFrames[maker_id];
}

bool DayShopArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    const uint32_t pkgs[] = {
        kTocMenuBg, kTocMenuUi, kTocMkBg, kTocMkTitle, kTocMkLogo, kTocMkRow,
        kTocCarBackdrop, kTocCarList, kTocCarName, kTocColours,
        kTocPayment, kTocTrade, kTocConfirm, kTocPrice, kTocNotice, kTocAsk, kTocRecordMakers, kTocRecordTitle, kTocRecordCar, kTocRecordList, kTocRpPrice, kTocVsMakers, kTocVsCar,
    };
    for (uint32_t id : pkgs) {
        if (kit.pk_.count(id) != 0) continue;
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "DAY SHOP package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

void DayShopArt::fill_lengths(const home::HomeArt& kit, SeqLens& lens) {
    const auto len = [&](int seq, int64_t fb) {
        const auto it = kit.seqs_.find(seq);
        return it != kit.seqs_.end() ? static_cast<int64_t>(it->second.length) : fb;
    };
    lens.menu_bg_in = len(kSeqMenuBgIn, lens.menu_bg_in);
    lens.menu_bg_loop = len(kSeqMenuBgLoop, lens.menu_bg_loop);
    lens.menu_ui_in = len(kSeqMenuUiIn, lens.menu_ui_in);
    lens.mk_bg_in = len(kSeqMkBgIn, lens.mk_bg_in);
    lens.mk_bg_loop = len(kSeqMkBgLoop, lens.mk_bg_loop);
    lens.mk_title_in = len(kSeqMkTitleIn, lens.mk_title_in);
    lens.mk_logo_in = len(kSeqMkLogoIn, lens.mk_logo_in);
    lens.mk_logo_change = len(kSeqMkLogoChange, lens.mk_logo_change);
    lens.mk_row_in = len(kSeqMkRowIn, lens.mk_row_in);
    lens.arrows_loop = len(kSeqArrows, lens.arrows_loop);
    lens.dots_in = len(kSeqDotsIn, lens.dots_in);
    lens.dots_out = len(kSeqDotsOut, lens.dots_out);
    lens.col_in = len(kSeqColIn, lens.col_in);
    lens.col_out = len(kSeqColOut, lens.col_out);
    lens.pay_in = len(kSeqPayIn, lens.pay_in);
    lens.pay_out = len(kSeqPayOut, lens.pay_out);
    lens.trade_in = len(kSeqTradeIn, lens.trade_in);
    lens.trade_out = len(kSeqTradeOut, lens.trade_out);
    lens.conf_in = len(kSeqConfIn, lens.conf_in);
    lens.conf_out = len(kSeqConfOut, lens.conf_out);
    lens.notice_in = len(kSeqNoticeIn, lens.notice_in);
    lens.notice_out = len(kSeqNoticeOut, lens.notice_out);
    lens.ask_in = len(kSeqAskIn, lens.ask_in);
    lens.ask_out = len(kSeqAskOut, lens.ask_out);
}

bool DayShopArt::origin(const home::HomeArt& kit, uint32_t pkid, uint32_t part, int gid, double& x, double& y) {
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

const UiComp* DayShopArt::children(const home::HomeArt& kit, uint32_t pkid, uint32_t group_part) {
    const UiPackage& pk = kit.pkg(pkid);
    int type = 0;
    uint32_t idx = 0;
    pk.part(group_part, type, idx);
    if (type != 1) return nullptr;
    return pk.comp_of(static_cast<int>(pk.groups[idx].id));
}

double DayShopArt::blink(const home::HomeArt& kit, int seq, uint32_t obj, int64_t t) {
    const modesel::MotionSeq& sq = kit.seqs_.at(seq);
    return sq.value(obj, kPropAlpha, std::max<int64_t>(t, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
}

void DayShopArt::put_msg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid,
                         const std::vector<TextArg>& args, int bank, int alpha) {
    double x = 0.0, y = 0.0;
    origin(kit, pk, part, -1, x, y);
    InfoText::put(kit, cx, pk, part, x, y, InfoText::message(kit, mid, args, bank), InfoText::font_of(kit, pk, part), alpha);
}

void DayShopArt::put_price_box(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, int32_t cp_k,
                               int bank) {
    const bool neg = cp_k < 0;
    const std::string s = std::to_string(neg ? -cp_k : cp_k);
    std::string grouped;
    if (neg) grouped += '-';
    for (size_t i = 0; i < s.size(); ++i) {
        if (i > 0 && (s.size() - i) % 3 == 0) grouped += ',';
        grouped += s[i];
    }
    grouped += ",000";
    std::vector<std::pair<uint32_t, int>> cells;
    for (char ch : grouped) {
        if (ch == '-') cells.emplace_back(22u, bank);
        else if (ch == ',') cells.emplace_back(kCommaCell, bank);
        else cells.emplace_back(static_cast<uint32_t>(1 + (ch - '0')), bank);
    }
    cells.emplace_back(kCpCell, kCpBank);
    int total = 0;
    std::vector<int> advs;
    for (const auto& c : cells) {
        advs.push_back(kit.adv(c.first));
        total += advs.back();
    }
    double gx = 0.0, gy = 0.0;
    origin(kit, pk, part, -1, gx, gy);
    const home::HomeArt::Box b = kit.box(pk, part);
    const double pen0 = std::floor(gx + b.x + 0.5) + (b.kind == kKindRight ? b.w - total : (b.kind & 2u) ? std::floor((b.w - total) / 2.0) : 0);
    const double y = std::floor(gy + b.y + 0.5);
    double pen = pen0;
    for (size_t i = 0; i < cells.size(); ++i) {
        kit.emit_glyph(cx, kit.cell_texture(kFontLatin, cells[i].first, cells[i].second), pen, y, 128);
        pen += advs[i];
    }
}

void DayShopArt::put_centred_lines(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part,
                                   const InfoText::Glyphs& text, int y_offset_lines) {
    constexpr int kLine = 22;
    double x = 0.0, y = 0.0;
    origin(kit, pk, part, -1, x, y);
    const home::HomeArt::Box b = kit.box(pk, part);
    std::vector<InfoText::Glyphs> lines(1);
    for (uint32_t c : text) {
        if (c == InfoText::kBreak) lines.emplace_back();
        else lines.back().push_back(c);
    }
    y += (b.h - kLine * static_cast<int>(lines.size())) / 2 + y_offset_lines * kLine;
    for (const InfoText::Glyphs& line : lines) {
        InfoText::put(kit, cx, pk, part, x + std::floor((b.w - InfoText::width(kit, line, InfoText::kBig)) / 2.0), y,
                      line, InfoText::kBig);
        y += kLine;
    }
}

void DayShopArt::backdrop(const home::HomeArt& kit, int64_t L, const GpuTexture& fb, std::vector<GsDraw>& out, double weight, bool record, int versus) {
    const size_t from = out.size();
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.fb = &fb;
    cx.out = &out;
    if (record)
        for (uint32_t p : {kCarPoints, kCarHeader, kCarWord, kCarRp}) cx.ov[{kTocRecordCar, p}][kPropAlpha] = 0.0;
    if (versus) {
        for (uint32_t p : {0u, kVsCarPlate, kVsCarList}) cx.ov[{kTocVsCar, p}][kPropAlpha] = 0.0;
        kit.play_seq(cx, kTocVsCar, kSeqVsCarLoop, L, true, true);
    }
    kit.walk(cx, versus ? kTocVsCar : record ? kTocRecordCar : kTocCarBackdrop, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (weight >= 1.0) return;
    for (size_t i = from; i < out.size(); ++i)
        for (GsVtx& p : out[i].verts) p.a = static_cast<int32_t>(std::floor(p.a * weight + 0.5));
}

void DayShopArt::menu_backdrop(const home::HomeArt& kit, int64_t L, const DayShop& v, const SeqLens& lens,
                               const GpuTexture& fb, std::vector<GsDraw>& out, double weight) {
    const size_t from = out.size();
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.fb = &fb;
    cx.out = &out;
    kit.play_seq(cx, kTocMenuBg, kSeqMenuBgIn, lens.menu_bg_in, false, true);   // measured: at rest from the start
    kit.play_seq(cx, kTocMenuBg, kSeqMenuBgLoop, std::max<int64_t>(L - v.entry_from, 0), true, true);
    kit.walk(cx, kTocMenuBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (weight >= 1.0) return;
    for (size_t i = from; i < out.size(); ++i)
        for (GsVtx& p : out[i].verts) p.a = static_cast<int32_t>(std::floor(p.a * weight + 0.5));
}

game::CarStats DayShopArt::catalogue_stats(const home::HomeArt& kit, int model, const game::DealerData& data) {
    game::CarStats stats = kit.car(-1).stats;
    const size_t at = static_cast<size_t>(model) * 0x1C00 + 0x28C;
    if (model < 0 || at + 16 > data.car_db.size()) return stats;
    float f[4];
    std::memcpy(f, data.car_db.data() + at, sizeof f);
    stats.ps = static_cast<int>(f[0]);
    stats.ps_rpm = static_cast<int>(f[1]);
    stats.torque_x10 = static_cast<int>(std::lround(f[2] * 10.0f));
    stats.torque_rpm = static_cast<int>(f[3]);
    return stats;
}

void DayShopArt::draw_menu(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const DayShop& v,
                           const SeqLens& lens, bool with_bg) {
    if (with_bg) {
        kit.play_seq(cx, kTocMenuBg, kSeqMenuBgIn, lens.menu_bg_in, false, true);   // measured: at rest from the start
        kit.play_seq(cx, kTocMenuBg, kSeqMenuBgLoop, std::max<int64_t>(L - v.entry_from, 0), true, true);
        kit.walk(cx, kTocMenuBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    }

    const int64_t ui_c = std::max<int64_t>(L - v.entry_from, 0);
    kit.play_seq(cx, kTocMenuUi, kSeqMenuUiIn, ui_c, false, true);
    const bool open = v.menu_ready(L, lens);
    const bool show_light = open && v.fade_out_at < 0;
    const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
    for (int i = 0; i < kMenuItems; ++i) {
        const uint32_t u = static_cast<uint32_t>(i);
        const bool enabled = ((v.mask >> u) & 1u) != 0;
        if (!enabled) {
            auto& node = cx.ov[{kTocMenuUi, 2u + u}];
            const double cur = node.count(kPropAlpha) ? node[kPropAlpha] : kit.node_default(kTocMenuUi, 2u + u, kPropAlpha);
            node[kPropAlpha] = cur * kDisabledAlpha;
        }
        cx.ov[{kTocMenuUi, 7u + u}][kPropAlpha] = (show_light && i == v.menu_cursor) ? bl : 0.0;
    }
    kit.walk(cx, kTocMenuUi, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    put_msg(kit, cx, kTocMenuUi, 17u, kMsgMenuLabel0 + static_cast<uint32_t>(v.menu_cursor));
}

void DayShopArt::draw_makers(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const DayShop& v,
                             const SeqLens& lens) {
    const int64_t c = std::max<int64_t>(L - v.entry_from, 0);
    const uint32_t bg = v.versus ? kTocVsMakers : v.record ? kTocRecordMakers : kTocMkBg, title = v.record ? kTocRecordTitle : kTocMkTitle;
    if (v.versus) cx.frame_ov[{bg, kVsMakersPlate}] = 0xD + static_cast<uint32_t>(v.versus);
    else if (v.record) cx.frame_ov[{bg, kRecordWord}] = v.exchange ? kWordExchangeMakers : v.record_kind == 1 ? kWordCaMakers : kWordMakers;
    kit.play_seq(cx, bg, v.versus ? kSeqVsMakersIn : v.record ? kSeqRecordIn : kSeqMkBgIn, v.replay_mk_bg ? c : lens.mk_bg_in, false, true);
    kit.play_seq(cx, bg, v.versus ? kSeqVsMakersLoop : v.record ? kSeqRecordLoop : kSeqMkBgLoop, c, true, true);
    kit.walk(cx, bg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (v.record && !v.versus) record_points(kit, cx, bg, kRecordPoints);

    kit.play_seq(cx, title, v.record ? kSeqRecordTitle : kSeqMkTitleIn, c, false, true);
    if (!v.exchange && !v.versus) kit.walk(cx, title, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // Large logo 19446: part 0 = maker (old during 0x27), part 1 = new maker during 0x27.
    const bool changing = v.logo_change_from >= 0 && (L - v.logo_change_from) <= lens.mk_logo_change;
    const int cur_mk = v.current_maker();
    const int prev_mk = v.makers.empty() ? 0
                      : v.makers[static_cast<size_t>(std::clamp(v.maker_prev, 0, static_cast<int>(v.makers.size()) - 1))];
    if (changing) {
        cx.frame_ov[{kTocMkLogo, 0u}] = maker_frame(prev_mk);
        cx.frame_ov[{kTocMkLogo, 1u}] = maker_frame(cur_mk);
        kit.play_seq(cx, kTocMkLogo, kSeqMkLogoChange, L - v.logo_change_from, false);
    } else {
        cx.frame_ov[{kTocMkLogo, 0u}] = maker_frame(cur_mk);
        cx.ov[{kTocMkLogo, 0u}][kPropAlpha] = c >= kLogoShown ? 1.0 : 0.0;   // measured: no zoom at the entry
        cx.ov[{kTocMkLogo, 1u}][kPropAlpha] = 0.0;
    }
    kit.walk(cx, kTocMkLogo, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // Row 19447: text 27, group 28 arrows, group 29 bar, group 30 7 gold frames, group 31 8 icons, group 32 8 opening frames.
    kit.play_seq(cx, kTocMkRow, kSeqMkRowIn, c, false, true);
    const bool open = c >= lens.mk_row_in;
    const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
    const int n = static_cast<int>(v.makers.size());
    const int rel_cur = n > 0 ? (v.maker_cursor - v.maker_win + n) % n : 0;

    if (const UiComp* hl = children(kit, kTocMkRow, 30u)) {
        for (uint32_t i = 0; i < hl->n; ++i) {
            const uint32_t part = hl->first + i;
            cx.ov[{kTocMkRow, part}][kPropAlpha] = (open && (v.fade_out_at < 0 || v.exchange) && static_cast<int>(i) == rel_cur) ? bl : 0.0;
        }
    }
    if (const UiComp* icons = children(kit, kTocMkRow, 31u)) {
        for (uint32_t i = 0; i < icons->n; ++i) {
            const uint32_t part = icons->first + i;
            if (static_cast<int>(i) < kVisibleMakers && static_cast<int>(i) < n) {
                const int mk = v.makers[static_cast<size_t>((v.maker_win + static_cast<int>(i)) % n)];
                cx.frame_ov[{kTocMkRow, part}] = maker_frame(mk);
            } else {
                cx.ov[{kTocMkRow, part}][kPropAlpha] = 0.0;
            }
        }
    }
    if (const UiComp* frames = children(kit, kTocMkRow, 32u)) {
        for (uint32_t i = 0; i < frames->n; ++i) {
            if (static_cast<int>(i) >= std::min(n, kVisibleMakers)) {
                cx.ov[{kTocMkRow, frames->first + i}][kPropAlpha] = 0.0;
            }
        }
    }
    const modesel::MotionSeq& arrows = kit.seqs_.at(kSeqArrows);
    cx.ov[{kTocMkRow, 28u}][kPropAlpha] = (open && n > kVisibleMakers)
        ? arrows.value(2, kPropAlpha, (c - lens.mk_row_in) % (static_cast<int64_t>(arrows.length) + 1), 1.0)
        : 0.0;
    kit.walk(cx, kTocMkRow, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (open && n > 0) {
        put_msg(kit, cx, kTocMkRow, 27u, static_cast<uint32_t>(cur_mk));
    }
}

void DayShopArt::draw_name(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int model, int64_t t) {
    cx.frame_ov[{kTocCarName, 0u}] = static_cast<uint32_t>(model);
    kit.play_seq(cx, kTocCarName, kSeqName, t, false);
    cx.ov[{kTocCarName, 1u}][kPropAlpha] = 0.0;
    kit.walk(cx, kTocCarName, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
}

void DayShopArt::draw_car_list(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, int index, int total,
                               int64_t from, int64_t out_from, int64_t blink_from, bool show_arrows,
                               int64_t arrows_from) {
    const int64_t c = std::max<int64_t>(L - from, 0);
    const bool leaving = out_from >= 0;
    kit.play_seq(cx, kTocCarList, leaving ? kSeqDotsOut : kSeqDotsIn, leaving ? L - out_from : c, false);
    const double bl = blink(kit, kSeqBlink, 0, L - blink_from);
    const int count = std::min(total, kDots);
    for (int i = 0; i < kDots; ++i) {
        const uint32_t n = static_cast<uint32_t>(i);
        cx.ov[{kTocCarList, kLitDot0 + n}][kPropAlpha] = (!leaving && i == index && L >= blink_from) ? bl : 0.0;
        if (i >= count) cx.ov[{kTocCarList, kDot0 + n}][kPropAlpha] = 0.0;
    }
    cx.ov[{kTocCarList, kDot0 + kDots}][kPropAlpha] = 0.0;
    cx.ov[{kTocCarList, kEndCaps}][kPropAlpha] = 0.0;
    const modesel::MotionSeq& arrows = kit.seqs_.at(kSeqArrows);
    cx.ov[{kTocCarList, kArrows}][kPropAlpha] = leaving ? (total > 1 ? 1.0 : 0.0) : show_arrows && total > 1
        ? arrows.value(2, kPropAlpha, std::max<int64_t>(c - arrows_from, 0) % (static_cast<int64_t>(arrows.length) + 1), 1.0)
        : 0.0;
    kit.walk(cx, kTocCarList, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    const auto two = [](int n, std::vector<uint32_t>& to) {
        to.push_back(n < 10 ? 0u : 1u + static_cast<uint32_t>(n / 10 % 10));
        to.push_back(1u + static_cast<uint32_t>(n % 10));
    };
    std::vector<uint32_t> no = {50, 77, 23};
    two(index + 1, no);
    no.insert(no.end(), {24, 0});
    two(total, no);
    std::vector<int> advs;
    for (uint32_t code : no) advs.push_back(kit.adv(code));
    kit.line(cx, no, advs, kit.box(kTocCarList, kNumberBox), 32, 16, 0, kFontLatin, 0);
}

void DayShopArt::draw_colours(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, int64_t col_from,
                              int64_t col_out, int64_t blink_from, int model, int colour, int colour_count,
                              int colour_win, const game::DealerData& data, const SeqLens& lens) {
    const bool closing = col_out >= 0;
    const int64_t c = std::max<int64_t>(L - (closing ? col_out : col_from), 0);
    kit.play_seq(cx, kTocColours, closing ? kSeqColOut : kSeqColIn, c, false);
    const bool open = !closing && c >= lens.col_in;
    const double bl = blink(kit, kSeqBlink, 0, L - blink_from);
    const int visible = std::min(colour_count - colour_win, kVisibleColours);

    cx.ov[{kTocColours, 62u}][kPropAlpha] = 0.0; // end caps hidden
    if (const UiComp* hl = children(kit, kTocColours, 63u)) {
        for (uint32_t i = 0; i < hl->n; ++i) {
            const int ci = colour_win + static_cast<int>(i);
            cx.ov[{kTocColours, hl->first + i}][kPropAlpha] =
                (open && static_cast<int>(i) < visible && ci == colour) ? bl : 0.0;
        }
    }
    if (const UiComp* discs = children(kit, kTocColours, 64u)) {
        for (uint32_t i = 0; i < discs->n; ++i) {
            const uint32_t slot_part = discs->first + i;
            if (static_cast<int>(i) >= visible) {
                cx.ov[{kTocColours, slot_part}][kPropAlpha] = 0.0;
                continue;
            }
            const int ci = colour_win + static_cast<int>(i);
            if (const UiComp* pair = children(kit, kTocColours, slot_part)) {
                for (uint32_t k = 0; k < std::min<uint32_t>(pair->n, 2u); ++k) {
                    cx.colour_ov[{kTocColours, pair->first + k}] = game::paint_colour(model, ci, static_cast<int>(k), data.car_db);
                }
            }
        }
    }
    kit.walk(cx, kTocColours, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
}

void DayShopArt::draw_price(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int32_t price_k, bool current_mark,
                            bool owned_mode, int64_t list_from) {
    if (owned_mode) cx.frame_ov[{kTocPrice, 3u}] = 2u;   // PURCHASE PRICE in place of PRICE
    if (list_from >= 0) {
        kit.play_seq(cx, kTocPrice, kSeqListR1, std::max<int64_t>(cx.L - list_from, 0), true);
        if (!current_mark) cx.ov[{kTocPrice, 0u}][kPropAlpha] = 0.0;
    } else {
        cx.ov[{kTocPrice, 4u}][kPropAlpha] = 0.0;   // R1 CAR LIST plate
    }
    kit.walk(cx, kTocPrice, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    put_price_box(kit, cx, kTocPrice, 2u, price_k);
}

void DayShopArt::draw_payment_panel(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, int64_t panel_from,
                                    int64_t panel_out, int64_t blink_from, int pay_cursor, bool has_owned,
                                    int maker_msg, int model, const SeqLens& lens) {
    const bool closing = panel_out >= 0;
    const int64_t c = std::max<int64_t>(L - (closing ? panel_out : panel_from), 0);
    kit.play_seq(cx, kTocPayment, closing ? kSeqPayOut : kSeqPayIn, c, false);
    const bool open = !closing && c >= lens.pay_in;
    const double bl = blink(kit, kSeqBlink, 0, L - blink_from);
    for (int i = 0; i < 3; ++i) {
        const uint32_t u = static_cast<uint32_t>(i);
        cx.ov[{kTocPayment, 12u + u}][kPropAlpha] = (open && i == pay_cursor) ? bl : 0.0;
    }
    kit.walk(cx, kTocPayment, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!open) return;

    const TextArg mk = InfoText::message(kit, static_cast<uint32_t>(maker_msg));
    const TextArg full = InfoText::message(kit, 0x16u + static_cast<uint32_t>(model));
    const TextArg shrt = InfoText::message(kit, 0x142u + static_cast<uint32_t>(model));
    put_centred_lines(kit, cx, kTocPayment, 44u, InfoText::message(kit, kMsgPayTitle, {mk, full, shrt}));
    put_msg(kit, cx, kTocPayment, 0u, kMsgCash);
    put_msg(kit, cx, kTocPayment, 1u, kMsgTrade, {}, 0, has_owned ? 128 : 38);
    put_msg(kit, cx, kTocPayment, 2u, kMsgCancel);
}

void DayShopArt::draw_trade_choice_panel(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, int64_t panel_from,
                                         int64_t panel_out, int64_t blink_from, int cursor, int32_t base_price_k,
                                         int32_t val_all_k, int32_t val_car_k, const SeqLens& lens) {
    const bool closing = panel_out >= 0;
    const int64_t c = std::max<int64_t>(L - (closing ? panel_out : panel_from), 0);
    kit.play_seq(cx, kTocTrade, closing ? kSeqTradeOut : kSeqTradeIn, c, false);
    const bool open = !closing && c >= lens.trade_in;
    const double bl = blink(kit, kSeqBlink, 0, L - blink_from);
    if (const UiComp* hl = children(kit, kTocTrade, 0x40u)) {
        for (uint32_t i = 0; i < hl->n; ++i) {
            cx.ov[{kTocTrade, hl->first + i}][kPropAlpha] = (open && static_cast<int>(i) == cursor) ? bl : 0.0;
        }
    }
    kit.walk(cx, kTocTrade, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!open) return;

    put_centred_lines(kit, cx, kTocTrade, 0u, InfoText::message(kit, kMsgTradeTitle));
    put_msg(kit, cx, kTocTrade, 1u, kMsgPriceWord, {}, kCpBank);
    put_msg(kit, cx, kTocTrade, 3u, kMsgTradeAll);
    put_msg(kit, cx, kTocTrade, 4u, kMsgTradeCarOnly);
    put_msg(kit, cx, kTocTrade, 5u, kMsgStateCar);
    put_price_box(kit, cx, kTocTrade, 2u, base_price_k, kFigureBank);
    put_price_box(kit, cx, kTocTrade, 6u, val_all_k);
    put_price_box(kit, cx, kTocTrade, 7u, val_car_k);
    put_price_box(kit, cx, kTocTrade, 8u, base_price_k - val_all_k, kFigureBank);
    put_price_box(kit, cx, kTocTrade, 9u, base_price_k - val_car_k, kFigureBank);
}

void DayShopArt::draw_trade_confirm_panel(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, int64_t panel_from,
                                          int64_t panel_out, int64_t blink_from, int cursor, int old_maker,
                                          int old_model, int new_maker, int new_model, const SeqLens& lens) {
    const bool closing = panel_out >= 0;
    const int64_t c = std::max<int64_t>(L - (closing ? panel_out : panel_from), 0);
    kit.play_seq(cx, kTocConfirm, closing ? kSeqConfOut : kSeqConfIn, c, false);
    const bool open = !closing && c >= lens.conf_in;
    const double bl = blink(kit, kSeqBlink, 0, L - blink_from);
    if (const UiComp* hl = children(kit, kTocConfirm, 0x24u)) {
        for (uint32_t i = 0; i < hl->n; ++i) {
            cx.ov[{kTocConfirm, hl->first + i}][kPropAlpha] = (open && static_cast<int>(i) == cursor) ? bl : 0.0;
        }
    }
    kit.walk(cx, kTocConfirm, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!open) return;

    std::vector<TextArg> names;
    for (const auto& [maker, model] : {std::pair{old_maker, old_model}, std::pair{new_maker, new_model}}) {
        names.push_back(InfoText::message(kit, static_cast<uint32_t>(maker)));
        names.push_back(InfoText::message(kit, 0x16u + static_cast<uint32_t>(model)));
        names.push_back(InfoText::message(kit, 0x142u + static_cast<uint32_t>(model)));
    }
    put_centred_lines(kit, cx, kTocConfirm, 0x21u, InfoText::message(kit, kMsgTradeConfirm, names));
    put_msg(kit, cx, kTocConfirm, 0x22u, kMsgYes);
    put_msg(kit, cx, kTocConfirm, 0x23u, kMsgNo);
}

void DayShopArt::draw_notice_panel(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, int64_t panel_from,
                                   int64_t panel_out, const SeqLens& lens, uint32_t mid,
                                   const std::vector<TextArg>& args) {
    const bool closing = panel_out >= 0;
    const int64_t c = std::max<int64_t>(L - (closing ? panel_out : panel_from), 0);
    kit.play_seq(cx, kTocNotice, closing ? kSeqNoticeOut : kSeqNoticeIn, c, false);
    kit.walk(cx, kTocNotice, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!closing && c >= lens.notice_in) {
        put_centred_lines(kit, cx, kTocNotice, kNoticeText, InfoText::message(kit, mid, args));
    }
}

void DayShopArt::draw_ask_panel(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, int64_t panel_from,
                                int64_t panel_out, int64_t blink_from, int64_t fade_out_at, int cursor,
                                const SeqLens& lens, uint32_t mid, const std::vector<TextArg>& args, bool no_ok) {
    const bool closing = panel_out >= 0;
    const int64_t c = std::max<int64_t>(L - (closing ? panel_out : panel_from), 0);
    kit.play_seq(cx, kTocAsk, closing ? kSeqAskOut : kSeqAskIn, c, false);
    const bool texts = !closing && c >= lens.ask_in;
    const double bl = blink(kit, kSeqBlink, 0, L - blink_from);
    for (int i = 0; i < 2; ++i) {
        cx.ov[{kTocAsk, 8u + static_cast<uint32_t>(i)}][kPropAlpha] = (texts && fade_out_at < 0 && cursor == i) ? bl : 0.0;
    }
    kit.walk(cx, kTocAsk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (texts) {
        TestRunArt::Boxes boxes;
        TestRunArt::collect_boxes(kit, kTocAsk, -1, 0.0, 0.0, boxes);
        TestRunArt::text_at(kit, cx, kTocAsk, boxes, 0, kMsgYes, kFontLatin);
        const size_t no_from = cx.out->size();
        TestRunArt::text_at(kit, cx, kTocAsk, boxes, 1, kMsgNo, kFontLatin);
        if (!no_ok)
            for (size_t i = no_from; i < cx.out->size(); ++i)
                for (GsVtx& p : (*cx.out)[i].verts) p.a = static_cast<int32_t>(p.a * 0.3);
        put_centred_lines(kit, cx, kTocAsk, kAskText, InfoText::message(kit, mid, args));
    }
}

void DayShopArt::help_bar(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t help, bool shortcut_greyed) {
    kit.help_panel(cx);
    if (shortcut_greyed) cx.ov[{kTocHelp, 0u}][kPropBank] = 2.0; // SELECT / SHORT CUT MENU greyed
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    if (help != 0 && help != 0x32Eu) {
        int pen = kHelpX;
        for (uint32_t code : kit.msg(help)) {
            kit.emit_glyph(cx, kit.cell_texture(kFontKanji, code, 0), pen, kHelpY, 128);
            pen += code < 130 ? 11 : 22;
        }
    }
}

void DayShopArt::record_points(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part) {
    const saveio::SaveData& save = kit.save();
    const int points = save.usable() ? static_cast<int16_t>(save.u8(kPointsAt) | save.u8(kPointsAt + 1) << 8) : 0;
    InfoText::put(kit, cx, pk, part, 0.0, 0.0, InfoText::message(kit, kMsgPoints, {points}), InfoText::font_of(kit, pk, part));
}

void DayShopArt::record_header(const home::HomeArt& kit, home::HomeArt::Ctx& cx, bool with_car, uint32_t help, bool exchange, int versus, int kind) {
    if (with_car && versus) {
        for (uint32_t p = exchange ? 3 : 2; p < 7; ++p) cx.ov[{kTocVsCar, p}][kPropAlpha] = 0.0;
        cx.frame_ov[{kTocVsCar, kVsCarPlate}] = 3 + static_cast<uint32_t>(versus);
        kit.walk(cx, kTocVsCar, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    } else if (with_car) {
        for (uint32_t p : {0u, 1u, 6u, 7u, 8u, 9u, 10u}) cx.ov[{kTocRecordCar, p}][kPropAlpha] = 0.0;
        cx.frame_ov[{kTocRecordCar, kCarWord}] = exchange ? kWordExchangeCar : kind == 1 ? kWordCaCar : kWordCar;
        kit.walk(cx, kTocRecordCar, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        record_points(kit, cx, kTocRecordCar, kCarPoints);
    }
    help_bar(kit, cx, help, true);
}

void DayShopArt::draw_header_and_help(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t help,
                                      bool shortcut_greyed) {
    kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    kit.cp_text(cx);
    help_bar(kit, cx, help, shortcut_greyed);
}

void DayShopArt::draw_fade(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, int64_t fade_out_at,
                           int64_t fade_in_from) {
    if (fade_out_at >= 0) {
        const int64_t k = std::clamp<int64_t>(L - fade_out_at, 0, kFadeOut);
        kit.emit_black(cx, static_cast<int>(128 * k / kFadeOut));
    } else if (fade_in_from >= 0) {
        const int64_t c = L - fade_in_from;
        if (c >= 0 && c < kFadeInLen) kit.emit_black(cx, static_cast<int>(128 * (kFadeInLen - c) / kFadeInLen));
    }
}

void DayShopArt::draw(const home::HomeArt& kit, int64_t L, const DayShop& v, const game::DealerData& data,
                      const SeqLens& lens, const game::CarStats* show_stats, const GpuTexture& fb,
                      std::vector<GsDraw>& out, bool with_menu_bg) {
    if (L < v.first) return;
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.show = true;
    cx.car_pkid = 19305;
    cx.cp_add = v.unshown_k;
    cx.fb = &fb;
    cx.out = &out;

    if (v.mode == Mode::kMenu) {
        draw_menu(kit, cx, L, v, lens, with_menu_bg);
    } else if (v.state == DealerState::kMakers) {
        draw_makers(kit, cx, L, v, lens);
    } else {
        // States 1..0xB: 2D elements drawn over the 3D car layer.
        const bool in_trade_list = (v.state == DealerState::kTradeCar || v.state == DealerState::kTradeChoice ||
                                    v.state == DealerState::kTradeConfirm || v.state == DealerState::kNoMoneyTrade || (v.record && v.record_category == 1));
        const int shown_model = in_trade_list
            ? [&]() {
                  const uint8_t* rec = game::owned_car_record(kit.save(), v.trade_car_cursor);
                  return rec ? static_cast<int>(rec[0x08] | (rec[0x09] << 8)) : v.current_model();
              }()
            : v.current_model();

        draw_name(kit, cx, shown_model, std::max<int64_t>(L - v.logo_name_from, 0));

        if (v.state == DealerState::kCars) {
            draw_car_list(kit, cx, L, v.model_cursor, static_cast<int>(v.models.size()),
                          v.dots_from >= 0 ? v.dots_from : v.entry_from, v.dots_out, v.blink_from,
                          v.state == DealerState::kCars);
        } else if (v.state == DealerState::kTradeCar) {
            draw_car_list(kit, cx, L, v.trade_car_cursor, std::max(1, kit.save().owned_cars()),
                          v.dots_from >= 0 ? v.dots_from : v.entry_from, v.dots_out, v.blink_from, true);
        }

        if (v.state == DealerState::kColours || v.col_out >= 0) {
            draw_colours(kit, cx, L, v.col_from, v.col_out, v.blink_from, v.current_model(), v.colour,
                         v.colour_count, v.colour_win, data, lens);
        }

        if (v.record && !v.versus && v.state == DealerState::kTradeCar) {   // R1 CAR LIST
            kit.play_seq(cx, kTocRecordList, kSeqRecordList, std::max<int64_t>(L - v.dots_from, 0), true);
            kit.walk(cx, kTocRecordList, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        }
        cx.car_index = in_trade_list ? v.trade_car_cursor : -1;
        kit.car_block(cx, show_stats, false);

        const int32_t price_shown = in_trade_list
            ? game::trade_value(game::owned_car_record(kit.save(), v.trade_car_cursor), true, data)
            : v.car_price(&kit.save(), data);
        if (v.exchange) {
            InfoText::put(kit, cx, kTocRpPrice, 0, kRpX, kRpY, InfoText::message(kit, kMsgRp, {}, 3), InfoText::font_of(kit, kTocRpPrice, 0));
            InfoText::put(kit, cx, kTocRpPrice, 1, kRpX, kRpY, InfoText::message(kit, kMsgRpValue, {0, v.rp_price(data), 4}), InfoText::font_of(kit, kTocRpPrice, 1));
        }
        const bool is_cur = in_trade_list && v.trade_car_cursor == kit.save().current_index();
        if (!v.record && v.state != DealerState::kChangeCar && v.state != DealerState::kNumberPlate) {
            draw_price(kit, cx, price_shown, is_cur, in_trade_list,
                       v.state == DealerState::kTradeCar ? v.dots_from : -1);
        }
    }

    // Panels (19588, 19589, 19590) lie over everything except the header and the help bar.
    if (v.mode == Mode::kNewCar) {
        switch (v.state) {
        case DealerState::kPayment:
            draw_payment_panel(kit, cx, L, v.panel_from, v.panel_out, v.blink_from, v.pay_cursor, v.has_owned,
                               v.current_maker(), v.current_model(), lens);
            break;
        case DealerState::kTradeChoice:
            draw_trade_choice_panel(kit, cx, L, v.panel_from, v.panel_out, v.blink_from, v.trade_choice_cursor,
                                    v.base_price_k, v.trade_val_all_k, v.trade_val_car_k, lens);
            break;
        case DealerState::kTradeConfirm: {
            int old_model = 0;
            if (const uint8_t* rec = game::owned_car_record(kit.save(), v.trade_car_cursor)) {
                old_model = static_cast<int>(rec[0x08] | (rec[0x09] << 8));
            }
            draw_trade_confirm_panel(kit, cx, L, v.panel_from, v.panel_out, v.blink_from, v.trade_confirm_cursor,
                                     kit.car(v.trade_car_cursor).stats.maker_msg, old_model, v.current_maker(),
                                     v.current_model(), lens);
            break;
        }
        default: break;
        }
    }

    // Header (day) and help bar: SELECT / SHORT CUT MENU greyed in dealers and while no_car_yet in SHOP menu.
    const bool shortcut_greyed = v.mode != Mode::kMenu || game::no_car_yet(kit.save());
    if (v.record && v.record_category == 1 && v.state == DealerState::kShift) kit.help_panel(cx);   // the game draws the bar twice there
    if (v.record) record_header(kit, cx, v.state != DealerState::kMakers, v.help_msg(), v.exchange || (v.versus && v.state == DealerState::kTradeCar), v.versus, v.record_kind);
    else draw_header_and_help(kit, cx, v.help_msg(), shortcut_greyed);

    // Modal popups / dialogs (19306, 19307) drawn over header and help bar.
    if (v.mode == Mode::kNewCar) {
        switch (v.state) {
        case DealerState::kBuyCar:
        case DealerState::kCarAdded:
        case DealerState::kCarShort: {
            const uint32_t model = static_cast<uint32_t>(v.current_model());
            const std::vector<TextArg> name = {InfoText::message(kit, static_cast<uint32_t>(v.current_maker())), InfoText::message(kit, 0x16u + model), InfoText::message(kit, 0x142u + model)};
            if (v.state == DealerState::kBuyCar) draw_ask_panel(kit, cx, L, v.panel_from, v.panel_out, v.blink_from, v.fade_out_at, v.ask_cursor, lens, kMsgBuy, name);
            else if (v.state == DealerState::kCarAdded) draw_notice_panel(kit, cx, L, v.panel_from, v.panel_out, lens, kMsgAdded, name);
            else draw_notice_panel(kit, cx, L, v.panel_from, v.panel_out, lens, kMsgShort);
            break;
        }
        case DealerState::kNoMoney:
            draw_notice_panel(kit, cx, L, v.panel_from, v.panel_out, lens, kMsgNoMoney);
            break;
        case DealerState::kGarageFull:
            draw_notice_panel(kit, cx, L, v.panel_from, v.panel_out, lens, kMsgGarageFull);
            break;
        case DealerState::kNoMoneyTrade:
            draw_notice_panel(kit, cx, L, v.panel_from, v.panel_out, lens, kMsgNoMoneyTrade);
            break;
        case DealerState::kShift:
            draw_ask_panel(kit, cx, L, v.panel_from, v.panel_out, v.blink_from, v.fade_out_at, v.ask_cursor, lens, kMsgShift, {}, v.manual_ok);
            break;
        case DealerState::kChangeCar:
            draw_ask_panel(kit, cx, L, v.panel_from, v.panel_out, v.blink_from, v.fade_out_at, v.ask_cursor, lens,
                           kMsgChangeCar);
            break;
        case DealerState::kNumberPlate:
            draw_ask_panel(kit, cx, L, v.panel_from, v.panel_out, v.blink_from, v.fade_out_at, v.ask_cursor, lens,
                           kMsgPlate);
            break;
        default: break;
        }
    }

    // Fade overlays.
    draw_fade(kit, cx, L, v.fade_out_at, v.fade_in_from);
}

}  // namespace dayshop
