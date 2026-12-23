#include "scenes/sponsor_info.h"

#include <algorithm>
#include <vector>

#include "formats/toc.h"
#include "scenes/info_screens.h"
#include "scenes/info_text.h"

namespace garage {
namespace {

constexpr uint32_t kTocSponsors = 3126;   // 0x28 bytes for each sponsor: +4 the money
constexpr uint32_t kTocBack = 19449, kTocLogos = 19451, kTocPanel = 19512;
constexpr int kSeqBackIn = 0x15B, kSeqLogosIn = 0x136, kSeqLogosNext = 0x138, kSeqLogosPrevious = 0x139;
constexpr int kSeqPanelIn = 0x193, kSeqNameNext = 0x14B, kSeqNamePrevious = 0x14C, kSeqArrows = 0x2B;
constexpr int kPropX = 2, kPropAlpha = 15;
constexpr uint32_t kArrowRight = 0, kArrowLeft = 1, kArrows = 21;
constexpr uint32_t kMsgName = 0x8D1, kMsgCount = 0xF21, kMsgMoney = 0xF22, kMsgOf = 0xF23, kMsgHelp = 0xE66;
constexpr int kMost = 16;   // contracts at the same time
constexpr double kNameX = 210.0, kNameY = 238.0, kNameW = 220.0, kMoneyX = 294.0, kMoneyY = 300.0, kCountX = 518.0, kCountY = 68.0;

}  // namespace

bool SponsorTable::load(const IFileSource& game, std::string& err) {
    BuildToc toc;
    std::vector<uint8_t> b;
    if (!toc.load(game, err) || !toc.read_entry(game, kTocSponsors, b, err)) return false;
    if (b.size() < money_.size() * 0x28) {
        err = "sponsor table: too short";
        return false;
    }
    for (size_t i = 0; i < money_.size(); ++i) {
        const uint8_t* p = &b[i * 0x28 + 4];
        money_[i] = static_cast<int>(p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24);
    }
    return true;
}

// FUN_002F4E80 and FUN_002F4920.
void InfoArt::sponsor(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const SponsorInfo& v, bool leaving) const {
    using InfoText = garage::InfoText;
    const int64_t L = cx.L;
    const saveio::SaveData& s = kit.save();
    const auto alpha = [&](uint32_t pk, uint32_t part, double a) { cx.ov[{pk, part}][kPropAlpha] = a; };
    const auto at = [&](int n) { return SponsorTable::sponsor(s, (n + v.total) % v.total); };
    const bool open = v.open_at(L);
    kit.play_seq(cx, kTocBack, kSeqBackIn, L - v.from, false, true);
    kit.walk(cx, kTocBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (v.total > 0) {
        const int shown = v.shown(L, SponsorInfo::kLogos);
        const bool turning = v.turning(L, SponsorInfo::kLogos);
        kit.play_seq(cx, kTocLogos, kSeqLogosIn, L - v.from, false, true);
        if (turning) kit.play_seq(cx, kTocLogos, v.dir > 0 ? kSeqLogosNext : kSeqLogosPrevious, L - v.turn, false, true);
        for (int i = 0; i < 4; ++i)
            cx.frame_ov[{kTocLogos, static_cast<uint32_t>(i)}] = static_cast<uint32_t>(at(i == 3 && turning && v.dir < 0 ? shown - 2 : shown + i - 1));
        if (v.total < 3) {
            if (shown < 1) alpha(kTocLogos, 0, 0.0);
            if (shown + 1 >= v.total) alpha(kTocLogos, 2, 0.0);
            alpha(kTocLogos, 3, 0.0);
        }
        kit.walk(cx, kTocLogos, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    }
    const bool turning = v.turning(L, SponsorInfo::kNames);
    kit.play_seq(cx, kTocPanel, kSeqPanelIn, L - v.from, false, true);
    if (turning) kit.play_seq(cx, kTocPanel, v.dir > 0 ? kSeqNameNext : kSeqNamePrevious, L - v.turn, false, true);
    double arrows = 0.0;
    if (open && !leaving && v.total > 0) {
        const modesel::MotionSeq& sq = kit.seqs_.at(kSeqArrows);
        arrows = sq.value(2, kPropAlpha, std::max<int64_t>(L - v.arrows, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
    }
    alpha(kTocPanel, kArrows, arrows);
    if (v.total < 3) {
        if (v.cursor <= 0) alpha(kTocPanel, kArrowLeft, 0.0);
        if (v.cursor >= v.total - 1) alpha(kTocPanel, kArrowRight, 0.0);
    }
    kit.walk(cx, kTocPanel, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (open) {
        const auto put = [&](uint32_t part, double x, double y, const InfoText::Glyphs& g) {
            InfoText::put(kit, cx, kTocPanel, part, x, y, g, InfoText::font_of(kit, kTocPanel, part));
        };
        put(7, kCountX, kCountY, InfoText::message(kit, kMsgCount, {}, 1));
        put(6, kCountX, kCountY, InfoText::message(kit, kMsgOf, {v.total, kMost}, 3));
        put(4, kMoneyX, kMoneyY, InfoText::message(kit, kMsgMoney, {}, 1));
        if (v.total > 0) {
            const int shown = v.shown(L, SponsorInfo::kNames);
            put(5, kMoneyX, kMoneyY, InfoText::money(kit, sponsors_.money(at(shown)), 3, 4));
            const size_t from = cx.out->size();
            const auto name = [&](uint32_t part, int n) {
                const auto& node = cx.ov[{kTocPanel, part}];
                const double moved = node.count(kPropX) != 0 ? node.at(kPropX) - kit.box(kTocPanel, part).x : 0.0;
                put(part, kNameX + moved, kNameY, InfoText::message(kit, kMsgName + static_cast<uint32_t>(at(n))));
            };
            name(2, shown);
            if (turning) name(3, shown + v.dir);
            InfoText::cut(*cx.out, from, kNameX, kNameX + kNameW, true);
        }
    }
    help_line(kit, cx, kMsgHelp);
}

}  // namespace garage
