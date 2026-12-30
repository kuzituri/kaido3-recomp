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
constexpr uint32_t kArrowRight = 0, kArrowLeft = 1, kArrows = 21, kCancelHint = 25, kStamp = 26;
constexpr uint32_t kMsgName = 0x8D1, kMsgCount = 0xF21, kMsgMoney = 0xF22, kMsgOf = 0xF23, kMsgHelp = 0xE66, kMsgHelpEmpty = 0x32E;
constexpr int kMost = 16;   // contracts at the same time
constexpr double kNameX = 210.0, kNameY = 238.0, kNameW = 220.0, kMoneyX = 294.0, kMoneyY = 300.0, kCountX = 518.0, kCountY = 68.0;

}  // namespace

void SponsorTable::cancel_contract(saveio::SaveData& s, int id) {
    if (!s.usable() || id < 0 || id >= kCount) return;
    const size_t byte = 0xCE54 + static_cast<size_t>(id) / 8;
    s.set_u8(byte, static_cast<uint8_t>(s.u8(byte) & ~(1u << (id % 8))));
    // Strip the sponsor's sticker id (equals id for all 40) from every owned car; sys+0x3880 is not in this list.
    const int count = s.owned_cars();
    int node = s.s16(0xE40);
    for (int i = 0; i < count && node >= 0 && i < 256; ++i) {
        const int rec = s.s16(0xD76 + 4 * static_cast<size_t>(node));
        const size_t base = 0xE48 + 0xD8 * static_cast<size_t>(rec);
        if (rec >= 0 && base + 0x7C <= s.sys.size()) {
            for (size_t slot = 0x6C; slot <= 0x7B; ++slot) {
                if (s.u8(base + slot) == static_cast<uint8_t>(id)) s.set_u8(base + slot, 0xFF);
            }
        }
        node = s.s16(0xD74 + 4 * static_cast<size_t>(node));
    }
}

bool SponsorTable::load(const IFileSource& game, std::string& err) {
    BuildToc toc;
    std::vector<uint8_t> b;
    if (!toc.load(game, err) || !toc.read_entry(game, kTocSponsors, b, err)) return false;
    if (b.size() < money_.size() * 0x28) {
        err = "sponsor table: too short";
        return false;
    }
    for (size_t i = 0; i < money_.size(); ++i) {
        const uint8_t* p = &b[i * 0x28];
        money_[i] = static_cast<int>(p[4] | p[5] << 8 | p[6] << 16 | static_cast<uint32_t>(p[7]) << 24);
        car_num_[i] = static_cast<int16_t>(p[0x20] | (p[0x21] << 8));
        test_num_[i] = static_cast<int16_t>(p[0x22] | (p[0x23] << 8));
    }
    return true;
}

// FUN_002F4E80 and FUN_002F4920.
void InfoArt::sponsor(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const SponsorInfo& v, bool leaving) const {
    using InfoText = garage::InfoText;
    using State = SponsorInfo::State;
    const int64_t L = cx.L;
    const saveio::SaveData& s = kit.save();
    const auto alpha = [&](uint32_t pk, uint32_t part, double a) { cx.ov[{pk, part}][kPropAlpha] = a; };
    const auto at = [&](int n) { return v.total > 0 ? SponsorTable::sponsor(s, (n + v.total) % v.total) : -1; };
    const bool open = v.open_at(L);
    const bool on_view = v.state == State::kView;
    kit.play_seq(cx, kTocBack, kSeqBackIn, L - v.from, false, true);
    kit.walk(cx, kTocBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (v.state == State::kEmpty) {
        help_line(kit, cx, kMsgHelpEmpty);
        return;
    }
    if (v.total > 0) {
        const int shown = v.shown(L, SponsorInfo::kLogos);
        const bool turning = v.turning(L, SponsorInfo::kLogos);
        kit.play_seq(cx, kTocLogos, kSeqLogosIn, L - v.from, false, true);
        if (turning) kit.play_seq(cx, kTocLogos, v.dir > 0 ? kSeqLogosNext : kSeqLogosPrevious, L - v.turn, false, true);
        for (int i = 0; i < 4; ++i) {
            const int sid = at(i == 3 && turning && v.dir < 0 ? shown - 2 : shown + i - 1);
            if (sid >= 0) cx.frame_ov[{kTocLogos, static_cast<uint32_t>(i)}] = static_cast<uint32_t>(sid);
        }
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
    if (open && on_view && !leaving && v.total > 0) {
        const modesel::MotionSeq& sq = kit.seqs_.at(kSeqArrows);
        arrows = sq.value(2, kPropAlpha, std::max<int64_t>(L - v.arrows, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
    }
    alpha(kTocPanel, kArrows, arrows);
    if (v.total < 3) {
        if (v.cursor <= 0) alpha(kTocPanel, kArrowLeft, 0.0);
        if (v.cursor >= v.total - 1) alpha(kTocPanel, kArrowRight, 0.0);
    }
    if (!on_view) alpha(kTocPanel, kCancelHint, 0.0);
    cx.frame_ov[{kTocPanel, kStamp}] = v.state == State::kDone ? 1u : 0u;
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
            const int sid = at(shown);
            if (sid >= 0) put(5, kMoneyX, kMoneyY, InfoText::money(kit, sponsors_.money(sid), 3, 4));
            const size_t from = cx.out->size();
            const auto name = [&](uint32_t part, int n) {
                const int nid = at(n);
                if (nid < 0) return;
                const auto& node = cx.ov[{kTocPanel, part}];
                const double moved = node.count(kPropX) != 0 ? node.at(kPropX) - kit.box(kTocPanel, part).x : 0.0;
                put(part, kNameX + moved, kNameY, InfoText::message(kit, kMsgName + static_cast<uint32_t>(nid)));
            };
            name(2, shown);
            if (turning) name(3, shown + v.dir);
            InfoText::cut(*cx.out, from, kNameX, kNameX + kNameW, true);
        }
    }
    help_line(kit, cx, on_view ? kMsgHelp : kMsgHelpEmpty);
}

}  // namespace garage
