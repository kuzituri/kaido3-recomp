#include "scenes/battle_notice.h"

#include <algorithm>

#include "formats/toc.h"
#include "input/pad_state.h"
#include "scenes/car_pages_art.h"
#include "scenes/day_shop_art.h"
#include "scenes/info_text.h"
#include "scenes/parts_art.h"
#include "scenes/test_run_art.h"

namespace garage {
namespace {

constexpr uint32_t kTocBack = 19502, kTocPrize = 19504, kTocRival = 19730, kTocLevel = 19503, kTocBox = 19306, kTocCarName = 19448, kTocHelp = 19241, kTocHeader = 19301;
constexpr int kSeqBack = 0x18D, kSeqPrize = 0x18F, kSeqRivalIn = 0x39F, kSeqLevelIn = 0x18E, kSeqBoxIn = 8, kSeqName = 0x2C;
constexpr int64_t kBoxIn = 15, kPlatesIn = 20;
constexpr int kPropBank = 23, kPropAlpha = 15;
constexpr uint32_t kBoxText = 17, kPrizeTitle = 12, kRivalText = 0x12, kLevelTitle = 0x14, kLevelText = 0x15;
constexpr uint32_t kMsgPrizeNumber = 0xF1B, kMsgPrize = 0x9C6, kMsgCar = 0xF1F, kMsgPart = 0xF20, kMsgRival = 0xE9B, kMsgLevelTitle = 0xF1D, kMsgLevel = 0xF1E;
constexpr uint32_t kMsgModel = 0x16, kMsgGrade = 0x142, kMsgRivalName = 0x43F, kMsgTeam = 0x6C0;
constexpr int kRed = 3, kBlue = 4, kGrey = 5;

}  // namespace

void BattleNotice::open(int64_t first, std::vector<WonItem> list) {
    *this = {};
    items = std::move(list);
    from = first;
    gap = item().kind == WonItem::Kind::kLevel ? kGapLevel : kGap;
    if (!reads()) ready = from;
}

bool BattleNotice::update(int64_t L) {
    if (out < 0 || last() || L < next_from()) return false;
    from = next_from();
    ++index;
    gap = item().kind == WonItem::Kind::kLevel ? kGapLevel : kGap;
    box = out = -1;
    ready = reads() ? -1 : from;
    return true;
}

BattleNotice::Event BattleNotice::tick(int64_t L, uint16_t edges) {
    if (out >= 0 || L < input_from() || (edges & pad::kCross) == 0) return Event::kNone;
    if (item().kind == WonItem::Kind::kCar) {
        if (box < 0) {
            box = L;
            return Event::kBox;
        }
        if (L < box + kPageIn) return Event::kNone;
    }
    out = L;
    return Event::kOk;
}

int BattleNotice::black(int64_t L) const {
    if (L < from) return 128;
    if (out >= 0) return static_cast<int>(128 * std::clamp<int64_t>(L - out, 0, kFadeOut) / kFadeOut);
    return static_cast<int>(128 * std::clamp<int64_t>(kFadeIn - (L - from), 0, kFadeIn) / kFadeIn);
}

bool BattleNoticeArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : {kTocBack, kTocPrize, kTocRival, kTocLevel, kTocBox, kTocCarName}) {
        if (kit.pk_.count(id) != 0) continue;
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "notice package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

void BattleNoticeArt::backdrop(const home::HomeArt& kit, int64_t L, const BattleNotice& v, const GpuTexture& target, std::vector<GsDraw>& out,
                               double title) {
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.fb = &target;
    cx.out = &out;
    kit.play_seq(cx, kTocBack, kSeqBack, std::max<int64_t>(L - v.from, 0), false);
    kit.walk(cx, kTocBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (v.item().kind != WonItem::Kind::kPrize || title <= 0.0) return;
    kit.play_seq(cx, kTocPrize, kSeqPrize, kPlatesIn, false);
    cx.ov[{kTocPrize, kPrizeTitle}][kPropAlpha] *= title;
    for (uint32_t part : {9u, 10u, 11u}) cx.ov[{kTocPrize, part}][kPropAlpha] = 0.0;
    kit.walk(cx, kTocPrize, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
}

void BattleNoticeArt::draw(const home::HomeArt& kit, int64_t L, const BattleNotice& v, const game::PartList& parts, const game::DealerData& prices,
                           const GpuTexture& fb,                            std::vector<GsDraw>& out) {
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.show = true;
    cx.car_pkid = 19305;
    cx.fb = &fb;
    cx.out = &out;
    const int64_t t = std::max<int64_t>(L - v.from, 0);
    const int n = v.item().value;
    const auto box = [&](int64_t at, const InfoText::Glyphs& text) {
        kit.play_seq(cx, kTocBox, kSeqBoxIn, at, false);
        kit.walk(cx, kTocBox, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (at >= kBoxIn) partslib::PartsArt::question(kit, cx, kTocBox, kBoxText, text);
    };
    const auto name = [&](uint32_t mid) { return InfoText::message(kit, mid); };
    const bool boxed = v.box >= 0 && L > v.box;

    if (v.item().kind == WonItem::Kind::kCar) {
        const uint32_t model = kit.car(n).car_id;
        cx.frame_ov[{kTocCarName, 0u}] = model;
        kit.play_seq(cx, kTocCarName, kSeqName, t, false);
        cx.ov[{kTocCarName, 1u}][kPropAlpha] = 0.0;
        kit.walk(cx, kTocCarName, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        cx.car_index = n;
        game::CarStats stats = kit.car(n).stats;   // with the power and the torque of the catalogue (FUN_00225730)
        const game::CarStats sheet = dayshop::DayShopArt::catalogue_stats(kit, static_cast<int>(model), prices);
        stats.ps = sheet.ps;
        stats.ps_rpm = sheet.ps_rpm;
        stats.torque_x10 = sheet.torque_x10;
        stats.torque_rpm = sheet.torque_rpm;
        if (t >= kPlatesIn) kit.car_block(cx, &stats, false);
    } else if (v.item().kind == WonItem::Kind::kPrize) {
        kit.play_seq(cx, kTocPrize, kSeqPrize, t, false);
        cx.ov[{kTocPrize, kPrizeTitle}][kPropAlpha] = 0.0;
        kit.walk(cx, kTocPrize, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (t >= kPlatesIn) {
            TestRunArt::Boxes boxes;
            TestRunArt::collect_boxes(kit, kTocPrize, -1, 0.0, 0.0, boxes);
            const auto put = [&](uint32_t part, const InfoText::Glyphs& g) {
                const auto it = boxes.find(part);
                if (it == boxes.end()) return;
                const home::HomeArt::Box b = kit.box(kTocPrize, part);
                InfoText::put(kit, cx, kTocPrize, part, it->second.first - b.x, it->second.second - b.y, g, InfoText::font_of(kit, kTocPrize, part));
            };
            put(0, InfoText::message(kit, kMsgPrizeNumber, {kGrey, kBlue, n + 1}));
            put(1, name(kMsgPrize + static_cast<uint32_t>(n)));
        }
    }

    if (v.item().kind == WonItem::Kind::kLevel) {
        kit.play_seq(cx, kTocLevel, kSeqLevelIn, t, false);
        kit.walk(cx, kTocLevel, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (t >= kPlatesIn) {
            TestRunArt::Boxes boxes;
            TestRunArt::collect_boxes(kit, kTocLevel, -1, 0.0, 0.0, boxes);
            const auto put = [&](uint32_t part, const InfoText::Glyphs& g) {
                const auto it = boxes.find(part);
                if (it == boxes.end()) return;
                const home::HomeArt::Box b = kit.box(kTocLevel, part);
                InfoText::put(kit, cx, kTocLevel, part, it->second.first - b.x, it->second.second - b.y, g, InfoText::font_of(kit, kTocLevel, part));
            };
            partslib::PartsArt::question(kit, cx, kTocLevel, kLevelTitle, name(kMsgLevelTitle));
            put(kLevelText, InfoText::message(kit, kMsgLevel, {n}, kRed));
        }
    }

    if (!boxed && v.item().kind != WonItem::Kind::kLevel) cx.ov[{kTocHelp, 2u}][kPropBank] = 2.0;   // CANCEL greyed; the box over the car and the page of the C-Lv leave it lit
    cx.ov[{kTocHelp, 0u}][kPropBank] = 2.0;               // SHORT CUT MENU greyed
    kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    kit.cp_text(cx);
    kit.help_panel(cx, home::HomeArt::HelpBar::kClosed);
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);

    if (v.item().kind == WonItem::Kind::kPart) {
        InfoText::Glyphs text = CarPagesArt::part_name(kit, parts, parts.part(n));
        for (size_t i = CarPagesArt::part_label(kit, parts, parts.part(n)).size(); i < text.size(); ++i) text[i] = (text[i] & 0xFFFFu) | static_cast<uint32_t>(kBlue) << 16;
        const InfoText::Glyphs tail = name(kMsgPart);
        text.insert(text.end(), tail.begin(), tail.end());
        box(t, text);
    } else if (v.item().kind == WonItem::Kind::kCar) {
        const uint32_t model = kit.car(n).car_id;
        if (boxed)
            box(L - v.box - 1, InfoText::message(kit, kMsgCar, {name(static_cast<uint32_t>(kit.car(n).stats.maker_msg)), name(kMsgModel + model), name(kMsgGrade + model)}));
    } else if (v.item().kind == WonItem::Kind::kRival) {
        kit.play_seq(cx, kTocRival, kSeqRivalIn, t, false);
        kit.walk(cx, kTocRival, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (t >= kBoxIn) {   // three lines from the left edge of the text box, in its middle
            const InfoText::Glyphs text = InfoText::message(kit, kMsgRival, {kBlue, name(kMsgTeam + static_cast<uint32_t>(n)), 0, name(kMsgRivalName + static_cast<uint32_t>(n))});
            const double y = (kit.box(kTocRival, kRivalText).h - 22 * 3) / 2;
            TestRunArt::Boxes boxes;
            TestRunArt::collect_boxes(kit, kTocRival, -1, 0.0, 0.0, boxes);
            const auto it = boxes.find(kRivalText);
            const home::HomeArt::Box b = kit.box(kTocRival, kRivalText);
            if (it != boxes.end()) InfoText::put(kit, cx, kTocRival, kRivalText, it->second.first - b.x, it->second.second - b.y + y, text, InfoText::kBig);
        }
    }
    const int black = v.black(L);
    if (black > 0) kit.emit_black(cx, black);
}

}  // namespace garage
