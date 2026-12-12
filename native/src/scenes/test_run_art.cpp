#include "scenes/test_run_art.h"

#include <map>

#include "ui/ui_resource.h"

namespace garage {
namespace {

constexpr uint32_t kTocBack = 19601;     // backdrop of the TEST RUN screens (tune_up.md 9.1, instance 0x17A)
constexpr uint32_t kTocTiles = 19602;    // state 0: the course tiles (instance 0x17B)
constexpr uint32_t kTocCourse = 19605;   // state 1 / 7: START POSITION and WEATHER (instance 0x17E)
constexpr uint32_t kTocPopup = 19307;    // shift assist popup (instance 0x7)
constexpr uint32_t kTocHeader = 19301;   // top info panel (shared)
constexpr uint32_t kTocHelp = 19241;     // help bar (shared)
constexpr int kSeqBlink = 0;             // highlight blink (period 31), as GARAGE / HOME / TUNE UP
constexpr int kBlinkPeriod = 31;
constexpr int kPropAlpha = 15;
constexpr int kSeqBackIn = 0x26A;        // 19601 slot 0 (40 f): backdrop entry
constexpr int kSeqTilesIn = 0x26C;       // 19602 slot 0 (29 f): tiles entry
constexpr int kSeqBackLoop = 0x26B;      // 19601 slot 1 (140 f): looping sweep
constexpr int kSeqTilesExit = 0x26D;     // 19602 slot 1 (17 f): exit of the tiles (alpha 0), used when leaving state 0
constexpr int kSeqCourseIn = 0x272;      // 19605 slot 0 (35 f): state 1 entry
constexpr int kSeqCourseIn2 = 0x273;     // 19605 slot 1 (20 f)
constexpr uint32_t kHlPart0 = 6;         // 19602 group 2 (4 highlight frames): parts 6..9, tile n = 6 + n
constexpr uint32_t kCaptionPart = 14;    // 19602 root text box (caption, tune_up.md 9.3)
constexpr uint32_t kMsgCaption0 = 0xBBB; // caption = 0xBBB + tile
constexpr uint32_t kHelpTiles0 = 0xBBF;  // help = 0xBBF + tile
constexpr uint32_t kHelpCourse0 = 0xBC5; // state 1 help = 0xBC5 + row (GUESS: row index)
constexpr uint32_t kMsgStart = 1000, kMsgWeather = 999;  // START POSITION, WEATHER
constexpr uint32_t kMsgClockWise = 0xBC3, kMsgWeatherFine = 0x339;
constexpr uint32_t kMsgYes = 0x2C7, kMsgNo = 0x2C8, kMsgShift = 0x343;
constexpr int kLabelFont = 2;            // Latin atlas 19072
constexpr int kHelpFont = 1;             // kanji / kana font 19068
constexpr int kHelpX = 24, kHelpY = 394; // help text pen (as GARAGE / TUNE UP)
constexpr int kTextDy = 1;               // glyph cell top = box y + 1

constexpr int kPropX = 2, kPropY = 3;

}  // namespace

// Text boxes of package pkid with their absolute origin: the walker's rule (child x = group x + x of the child), scale 1.
void TestRunArt::collect_boxes(const home::HomeArt& kit, uint32_t pkid, int gid, double gx, double gy, Boxes& out) {
    const UiPackage& pk = kit.pkg(pkid);
    const UiComp* row = pk.comp_of(gid);
    if (row == nullptr) return;
    for (uint32_t p = row->first; p < row->first + row->n; ++p) {
        int type = 0;
        uint32_t idx = 0;
        pk.part(p, type, idx);
        const double x = kit.node_default(pkid, p, kPropX), y = kit.node_default(pkid, p, kPropY);
        if (type == 1) {
            collect_boxes(kit, pkid, static_cast<int>(pk.groups[idx].id), gx + x, gy + y, out);
        } else if (type == 3) {
            const home::HomeArt::Box b = kit.box(pkid, p);
            out[p] = {gx + x + b.x, gy + y + b.y};
        }
    }
}

// One line of text in text box `part` of package pkid (box origin from collect_boxes).
void TestRunArt::text_at(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, const Boxes& boxes, uint32_t part,
                         uint32_t msg_id, int font) {
    const auto it = boxes.find(part);
    if (it == boxes.end()) return;
    home::HomeArt::Box b = kit.box(pkid, part);
    b.x = static_cast<int>(it->second.first);
    b.y = static_cast<int>(it->second.second);
    const std::vector<uint32_t> codes = kit.msg(msg_id);
    std::vector<int> advs;
    for (uint32_t c : codes) advs.push_back(kit.adv(c));
    kit.line(cx, codes, advs, b, 32, 16, kTextDy, font, 0);
}

void TestRunArt::backdrop(const home::HomeArt& kit, int64_t L, const TestRunView& v, const GpuTexture& fb,
                          std::vector<GsDraw>& out) const {
    (void)L;
    if (v.mode != TestMode::kTest) return;
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.first = v.first;
    cx.fb = &fb;
    cx.out = &out;
    if (L >= v.first) {
        const int64_t c = L - v.first;
        kit.play_seq(cx, kTocBack, kSeqBackIn, c, false);   // 0x26A on 19601 (40 f): plates slide / fade in
        kit.play_seq(cx, kTocBack, kSeqBackLoop, c, true);  // 0x26B (140 f): the four small sprites sweep across
    }
    kit.walk(cx, kTocBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
}

void TestRunArt::ui(const home::HomeArt& kit, int64_t L, const TestRunView& v, const GpuTexture& fb,
                    std::vector<GsDraw>& out) const {
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.first = v.first;
    cx.fb = &fb;
    cx.out = &out;
    if (v.mode == TestMode::kBlack) {
        kit.emit_black(cx, 128);
        return;
    }
    if (v.mode != TestMode::kTest) return;
    const int64_t f = v.first;
    const bool started = L >= f;
    const int64_t c = L - f;

    if (v.screen == kScreenTiles) {
        if (started) {
            kit.play_seq(cx, kTocTiles, kSeqTilesIn, c, false);  // 0x26C on 19602 (29 f); 0x26D (17 f) is the exit (alpha -> 0)
        }
        // Highlight: the tile cursor blinks, the other tiles' highlight frames are hidden.
        for (uint32_t i = 0; i < 4; ++i) cx.ov[{kTocTiles, kHlPart0 + i}][kPropAlpha] = 0.0;
        if (started && L >= v.blink_origin) {
            const int64_t k = (L - v.blink_origin) % kBlinkPeriod;
            cx.ov[{kTocTiles, kHlPart0 + static_cast<uint32_t>(v.tile)}][kPropAlpha] =
                kit.seqs_.at(kSeqBlink).value(0, kPropAlpha, k, 1.0);
        }
        kit.walk(cx, kTocTiles, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        const uint32_t tile = static_cast<uint32_t>(v.tile);
        if (L >= v.first + kTestInputAfter) {  // caption written when the input opens (oracle F3201)
            const std::vector<uint32_t> cap = kit.msg(kMsgCaption0 + tile);
            std::vector<int> advs;
            for (uint32_t cc : cap) advs.push_back(kit.adv(cc));
            kit.line(cx, cap, advs, kit.box(kTocTiles, kCaptionPart), 32, 16, kTextDy, kLabelFont, 0);
        }
        cx.cursor = v.tile;
        kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        kit.cp_text(cx);
        kit.help_panel(cx);
        kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
        int pen = kHelpX;
        for (uint32_t code : kit.msg(kHelpTiles0 + tile)) {
            kit.emit_glyph(cx, kit.cell_texture(kHelpFont, code, 0), pen, kHelpY, 128);
            pen += code < 130 ? 11 : 22;
        }
    }
    if (v.screen == kScreenCourse || v.screen == kScreenPopup) {
        if (started) {
            kit.play_seq(cx, kTocCourse, kSeqCourseIn, c, false);
            kit.play_seq(cx, kTocCourse, kSeqCourseIn2, c, false);
        }
        kit.walk(cx, kTocCourse, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        Boxes boxes;
        collect_boxes(kit, kTocCourse, -1, 0.0, 0.0, boxes);
        text_at(kit, cx, kTocCourse, boxes, 0, kMsgStart, kLabelFont);
        text_at(kit, cx, kTocCourse, boxes, 1, kMsgClockWise + static_cast<uint32_t>(v.dir), kLabelFont);
        text_at(kit, cx, kTocCourse, boxes, 2, kMsgWeather, kLabelFont);
        text_at(kit, cx, kTocCourse, boxes, 3, kMsgWeatherFine, kLabelFont);
        cx.cursor = v.sel;
        kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        kit.cp_text(cx);
        kit.help_panel(cx);
        kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
        int pen = kHelpX;
        for (uint32_t code : kit.msg(kHelpCourse0 + static_cast<uint32_t>(v.sel))) {
            kit.emit_glyph(cx, kit.cell_texture(kHelpFont, code, 0), pen, kHelpY, 128);
            pen += code < 130 ? 11 : 22;
        }
    }
    if (v.screen == kScreenPopup) {
        // Shift assist popup over the state 1 screen (tune_up.md 9.3): YES / NO option boxes and the question.
        kit.walk(cx, kTocPopup, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        Boxes boxes;
        collect_boxes(kit, kTocPopup, -1, 0.0, 0.0, boxes);
        text_at(kit, cx, kTocPopup, boxes, 0, kMsgYes, kLabelFont);
        text_at(kit, cx, kTocPopup, boxes, 1, kMsgNo, kLabelFont);
        text_at(kit, cx, kTocPopup, boxes, 35, kMsgShift, kLabelFont);
    }
    if (v.a128 > 0) kit.emit_black(cx, v.a128);
}

}  // namespace garage
