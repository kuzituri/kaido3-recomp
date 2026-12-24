#include "scenes/parts_art.h"

#include <algorithm>
#include <cmath>

#include "formats/toc.h"
#include "scenes/car_pages_art.h"
#include "scenes/test_run_art.h"

namespace partslib {
namespace {

using garage::CarPagesArt;
using garage::InfoText;
using garage::TestRunArt;

// Shared packages
constexpr uint32_t kTocHeader = 19301;
constexpr uint32_t kTocHelp = 19241;
constexpr uint32_t kTocNotice = 19306;      // OK-only dialog (instance 6)
constexpr uint32_t kTocSpare = 19580;       // part list (shared with CAR PARTS)

// SCRAP PARTS packages (parts_library.md 6)
constexpr uint32_t kTocScrapTitle = 19573;  // 0x165
constexpr uint32_t kTocScrapFrame = 19574;  // 0x166
constexpr uint32_t kTocScrapPopup = 19575;  // 0x167

// Sequences
constexpr int kSeqArrows = 0x2B, kSeqBlink = 0;
constexpr int kSeqNoticeIn = 0x8, kSeqNoticeOut = 0x9;
constexpr int kSeqScrapTitleIn = 0x21C, kSeqScrapRowsIn = 0x20C;
constexpr int kSeqScrapFrameIn = 0x21D, kSeqScrapFrameLoop = 0x21E;
constexpr int kSeqScrapPopupIn = 0x21F, kSeqScrapPopupOut = 0x220;

// Node properties
constexpr int kPropAlpha = 15, kPropBank = 23;

// Help bar (same as SETTING)
constexpr int kHelpFont = 1, kHelpX = 24, kHelpY = 393;

// Scrap popup boxes (parts_library.md 5)
constexpr uint32_t kPopupLightGroup = 45;   // YES, NO
constexpr uint32_t kPopupArrowLeft = 0, kPopupArrowRight = 1;
constexpr uint32_t kPopupYes = 5, kPopupNo = 6;
constexpr uint32_t kPopupNameBox = 0x28, kPopupCountBox = 0x29;
constexpr uint32_t kNoticeText = 17;

// Messages
constexpr uint32_t kMsgYes = 0x2C7, kMsgNo = 0x2C8;
constexpr uint32_t kMsgCount = 0x3FC;
constexpr uint32_t kMsgScrapAsk = 0xE09, kMsgScrapDone = 0xE0A;
constexpr int kLatin = 2;

}  // namespace

bool PartsArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : {kTocScrapTitle, kTocScrapFrame, kTocScrapPopup, kTocSpare, kTocNotice}) {
        if ((id == kTocSpare || id == kTocNotice) && kit.pk_.count(id) != 0) continue;
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "PARTS LIBRARY package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

double PartsArt::blink(const home::HomeArt& kit, int seq, uint32_t obj, int64_t t) {
    const modesel::MotionSeq& sq = kit.seqs_.at(seq);
    return sq.value(obj, kPropAlpha, std::max<int64_t>(t, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
}

bool PartsArt::origin(const home::HomeArt& kit, uint32_t pkid, uint32_t part, int gid, double& x, double& y) {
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

// One child of the group is lit with alpha `a`, the others are off.
void PartsArt::light_children(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, uint32_t part_no, int active_idx, double a) {
    const UiPackage& pk = kit.pkg(pkid);
    int type = 0;
    uint32_t idx = 0;
    pk.part(part_no, type, idx);
    if (type != 1) return;
    const UiComp* row = pk.comp_of(static_cast<int>(pk.groups[idx].id));
    if (row == nullptr) return;
    for (uint32_t i = 0; i < row->n; ++i) {
        cx.ov[{pkid, row->first + i}][kPropAlpha] = static_cast<int>(i) == active_idx ? a : 0.0;
    }
}

// Text kind 34: centred lines inside the box.
void PartsArt::question(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, const InfoText::Glyphs& text) {
    constexpr int kLine = 22;
    double x = 0.0, y = 0.0;
    origin(kit, pk, part, -1, x, y);
    const home::HomeArt::Box b = kit.box(pk, part);
    std::vector<InfoText::Glyphs> lines(1);
    for (uint32_t c : text) {
        if (c == InfoText::kBreak) lines.emplace_back();
        else lines.back().push_back(c);
    }
    y += (b.h - kLine * static_cast<int>(lines.size())) / 2;
    for (const InfoText::Glyphs& line : lines) {
        InfoText::put(kit, cx, pk, part, x + std::floor((b.w - InfoText::width(kit, line, InfoText::kBig)) / 2.0), y, line, InfoText::kBig);
        y += kLine;
    }
}

void PartsArt::scrap_list_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Parts& v, const PartsData& data, bool under_dlg) {
    const int64_t L = cx.L;
    const int64_t ft = L - v.back_from;
    kit.play_seq(cx, kTocScrapFrame, kSeqScrapFrameIn, ft, false, true);
    kit.play_seq(cx, kTocScrapFrame, kSeqScrapFrameLoop, ft, true, true);
    kit.walk(cx, kTocScrapFrame, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    kit.play_seq(cx, kTocScrapTitle, kSeqScrapTitleIn, L - v.page_from, false, true);
    kit.walk(cx, kTocScrapTitle, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    CarPagesArt::SparesDraw sd;
    sd.list = &v.spares;
    sd.parts = &data.parts;
    sd.view = &v.scrap_list;
    sd.page_from = v.page_from;
    sd.page_out = -1;
    sd.steady_from = v.page_from + kScrapListInLen - 1;
    sd.seq_in = kSeqScrapRowsIn;
    sd.texts_from = v.page_from + kit.seqs_.at(kSeqScrapRowsIn).length;
    sd.active = !under_dlg && v.fade_out_at < 0 && v.leave < 0;
    sd.show_fitted = true;
    sd.show_title = false;
    CarPagesArt::draw_spares(kit, cx, sd);
}

void PartsArt::scrap_popup(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Parts& v, const PartsData& data) {
    const bool leaving = v.dlg_out >= 0;
    const int64_t c = cx.L - (leaving ? v.dlg_out : v.dlg_from);
    kit.play_seq(cx, kTocScrapPopup, leaving ? kSeqScrapPopupOut : kSeqScrapPopupIn, c, false, true);
    const bool texts = !leaving && c >= kScrapPopupInLen;

    const double abl = blink(kit, kSeqArrows, 2, cx.L - v.arrow_from);
    cx.ov[{kTocScrapPopup, kPopupArrowLeft}][kPropAlpha] = (texts && v.scrap_qty > 1) ? abl : 0.0;
    cx.ov[{kTocScrapPopup, kPopupArrowRight}][kPropAlpha] = (texts && v.scrap_qty < v.scrap_max) ? abl : 0.0;

    light_children(kit, cx, kTocScrapPopup, kPopupLightGroup, texts ? v.ask : -1, blink(kit, kSeqBlink, 0, cx.L - v.blink_from));

    kit.walk(cx, kTocScrapPopup, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!texts) return;

    TestRunArt::Boxes boxes;
    TestRunArt::collect_boxes(kit, kTocScrapPopup, -1, 0.0, 0.0, boxes);
    TestRunArt::text_at(kit, cx, kTocScrapPopup, boxes, kPopupYes, kMsgYes, kLatin);
    TestRunArt::text_at(kit, cx, kTocScrapPopup, boxes, kPopupNo, kMsgNo, kLatin);

    InfoText::Glyphs ask_text;
    if (data.valid && v.scrap_part_id >= 0) {
        ask_text = CarPagesArt::part_name(kit, data.parts, data.parts.part(v.scrap_part_id));
    }
    const InfoText::Glyphs tail = InfoText::message(kit, kMsgScrapAsk);
    ask_text.insert(ask_text.end(), tail.begin(), tail.end());
    question(kit, cx, kTocScrapPopup, kPopupNameBox, ask_text);

    double cx_x = 0.0, cx_y = 0.0;
    origin(kit, kTocScrapPopup, kPopupCountBox, -1, cx_x, cx_y);
    InfoText::put(kit, cx, kTocScrapPopup, kPopupCountBox, cx_x, cx_y,
                  InfoText::message(kit, kMsgCount, {v.scrap_qty, v.scrap_max}), InfoText::font_of(kit, kTocScrapPopup, kPopupCountBox));
}

void PartsArt::scrap_done(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Parts& v, const PartsData& data) {
    const bool leaving = v.dlg_out >= 0;
    const int64_t c = cx.L - (leaving ? v.dlg_out : v.dlg_from);
    kit.play_seq(cx, kTocNotice, leaving ? kSeqNoticeOut : kSeqNoticeIn, c, false);
    kit.walk(cx, kTocNotice, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (leaving || c < kNoticeInLen) return;

    InfoText::Glyphs done_text;
    if (data.valid && v.scrap_part_id >= 0) {
        done_text = CarPagesArt::part_name(kit, data.parts, data.parts.part(v.scrap_part_id));
    }
    const InfoText::Glyphs tail = InfoText::message(kit, kMsgScrapDone);
    done_text.insert(done_text.end(), tail.begin(), tail.end());
    question(kit, cx, kTocNotice, kNoticeText, done_text);
}

void PartsArt::draw(const home::HomeArt& kit, int64_t L, const Parts& v, const PartsData& data,
                    const GpuTexture& fb, std::vector<GsDraw>& out) {
    const int64_t gone = v.leave >= 0 ? std::max<int64_t>(L - v.leave, 0) : 0;
    if (L < v.first || gone >= kFadeOut) return;

    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.show = true;
    cx.fb = &fb;
    cx.out = &out;

    if (v.fading_inner(L) && L >= v.fade_out_at + kFadeOut) return;

    const bool on_dlg = Parts::is_dialog(v.page);
    const Parts::Page active = on_dlg ? v.under : v.page;
    if (active == Parts::Page::kScrapList) {
        scrap_list_page(kit, cx, v, data, on_dlg);
    }

    // Top status header (19301) and help bar (19241) with SELECT / SHORT CUT MENU grey.
    kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    kit.cp_text(cx);
    cx.ov[{kTocHelp, 0}][kPropBank] = 2.0;
    kit.help_panel(cx);
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);

    const uint32_t help_msg = v.help_bar_msg();
    if (help_msg != 0) {
        int pen = kHelpX;
        for (uint32_t code : kit.msg(help_msg)) {
            kit.emit_glyph(cx, kit.cell_texture(kHelpFont, code, 0), pen, kHelpY, 128);
            pen += code < 130 ? 11 : 22;
        }
    }

    if (v.page == Parts::Page::kScrapPopup) {
        scrap_popup(kit, cx, v, data);
    } else if (v.page == Parts::Page::kScrapDone) {
        scrap_done(kit, cx, v, data);
    }

    // Screen fades (20 in, 40 out) and inner fade_to() overlay.
    if (L - v.back_from < kFadeInLen) kit.emit_black(cx, static_cast<int>(128 * (kFadeInLen - (L - v.back_from)) / kFadeInLen));
    if (v.fade_out_at >= 0 && L >= v.fade_out_at && L < v.fade_out_at + kFadeOut) {
        kit.emit_black(cx, static_cast<int>(128 * (L - v.fade_out_at) / kFadeOut));
    }
    if (gone > 0) kit.emit_black(cx, static_cast<int>(128 * gone / kFadeOut));
}

}  // namespace partslib
