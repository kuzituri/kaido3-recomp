#include "scenes/tour_end.h"

#include <algorithm>

#include "formats/toc.h"
#include "input/pad_state.h"
#include "scenes/battle_hud.h"
#include "scenes/info_text.h"
#include "scenes/load_waits.h"
#include "scenes/rival_info.h"
#include "scenes/test_run_art.h"

namespace tour {
namespace {

using garage::InfoText;

constexpr uint32_t kTocRoll = 19689, kTocPictures = 19690, kTocFirst = 19691, kTocOther = 19692;
constexpr int kSeqRoll = 0x334, kSeqFirstIn = 0x335, kSeqFirst = 0x336, kSeqOtherIn = 0x337, kSeqOther = 0x338, kSeqPictures = 0x339;
constexpr int kPropY = 3, kPropAlpha = 15;
constexpr uint32_t kList = 0x8D, kDim = 0x8C, kShades[] = {0x8A, 0x8B};   // the column of the results, the black over the pictures, the ends of the column
constexpr uint32_t kMsgClock = 0x3B7, kMsgStageResult = 0xA98, kMsgTotalResult = 0xA99, kMsgPlace = 0xA9A, kMsgTh = 0xA9D, kMsgRetire = 0xA9E;

}  // namespace

void Ending::open(int64_t from) {
    first = from;
    skip = last_from = leave = -1;
}

void Ending::update(int64_t L) {
    if (last_from >= 0) return;
    if (skip < 0 && L >= first + kRoll) skip = L;
    if (skip >= 0 && L >= skip + kFade + 2) last_from = L;
}

Ending::Event Ending::tick(int64_t L, uint16_t edges) {
    if (leave >= 0) return Event::kNone;
    if (last_from < 0) {
        if (skip < 0 && L > first && (edges & pad::kStart) != 0) skip = L;
        return Event::kNone;
    }
    const bool ok = (edges & (pad::kCross | pad::kCircle)) != 0, cancel = (edges & (pad::kTriangle | pad::kSquare)) != 0;
    if (L <= last_from + kFadeIn || (!ok && !cancel)) return Event::kNone;
    leave = L;
    return ok ? Event::kOk : Event::kCancel;
}

int64_t Ending::exit_label() const { return leave < 0 ? -1 : leave + kFade + load_waits::frames(21, 1); }

bool EndingArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : {kTocRoll, kTocPictures, kTocFirst, kTocOther}) {
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "end of RECORD TOUR, package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

void EndingArt::roll(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t c, const Ending& v) {
    kit.play_seq(cx, kTocPictures, kSeqPictures, c, false, true);
    kit.walk(cx, kTocPictures, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    kit.play_seq(cx, kTocRoll, kSeqRoll, c, false, true);
    cx.frame_ov[{kTocRoll, 0u}] = 0x0Cu + static_cast<uint32_t>(v.group);

    // The fade of the pictures, the column, its texts, then the fills that hide its ends.
    constexpr std::array<uint32_t, 4> kParts = {kShades[0], kShades[1], kDim, kList};
    std::array<double, kParts.size()> alpha{};
    for (size_t i = 0; i < kParts.size(); ++i) {
        const auto& node = cx.ov[{kTocRoll, kParts[i]}];
        const auto it = node.find(kPropAlpha);
        alpha[i] = it != node.end() ? it->second : kit.node_default(kTocRoll, kParts[i], kPropAlpha);
    }
    const auto only = [&](size_t from, size_t to) {
        for (size_t i = 0; i < kParts.size(); ++i) cx.ov[{kTocRoll, kParts[i]}][kPropAlpha] = i >= from && i < to ? alpha[i] : 0.0;
        kit.walk(cx, kTocRoll, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    };
    only(2, 3);
    only(3, 4);

    const double dy = cx.ov[{kTocRoll, kList}][kPropY] - kit.node_default(kTocRoll, kList, kPropY);
    garage::TestRunArt::Boxes boxes;
    garage::TestRunArt::collect_boxes(kit, kTocRoll, -1, 0.0, 0.0, boxes);
    const auto put = [&](uint32_t part, const InfoText::Glyphs& g) {
        const auto it = boxes.find(part);
        if (it == boxes.end()) return;
        const double y = it->second.second + dy;
        if (y < -40.0 || y > 460.0) return;
        const home::HomeArt::Box b = kit.box(kTocRoll, part);
        InfoText::put(kit, cx, kTocRoll, part, it->second.first - b.x, y - b.y, g, InfoText::font_of(kit, kTocRoll, part));
    };
    const auto msg = [&](uint32_t mid, int bank, const std::vector<garage::TextArg>& args = {}) { return InfoText::message(kit, mid, args, bank); };
    const auto time = [&](int64_t ms) {
        return msg(kMsgClock, 1, {static_cast<int>(ms / 60000), static_cast<int>(ms / 1000 % 60), static_cast<int>(ms % 1000)});
    };
    const auto points = [&](int n) {   // FUN_00221A70
        InfoText::Glyphs g = InfoText::ascii((std::to_string(n) + "pts").c_str(), 16);
        for (uint32_t& glyph : g) glyph |= 1u << 16;
        return g;
    };
    put(2, msg(v.maker, 1));
    put(3, msg(0x142 + v.model, 2));
    put(4, msg(0x16 + v.model, 1));
    for (uint32_t s = 0; s < v.rows.size(); ++s) {
        const Ending::Row& r = v.rows[s];
        const uint32_t at = 5 + 11 * s;
        put(at, msg(garage::RivalTable::course_name_message(static_cast<int>(s)), 1));
        put(at + 1, msg(race::BattleHud::weather_name(r.kind), 1));
        put(at + 2, msg(kMsgStageResult, 2));
        put(at + 3, r.retired ? msg(kMsgTh, 1, {game::kTourTeams}) : r.place < 3 ? msg(kMsgPlace + static_cast<uint32_t>(r.place), 1) : msg(kMsgTh, 1, {r.place + 1}));
        put(at + 4, r.retired ? msg(kMsgRetire, 1) : time(r.ms));
        put(at + 5, points(r.points));
        put(at + 6, msg(kMsgTotalResult, 2));
        put(at + 7, time(r.total_ms));
        put(at + 8, points(r.total));
    }

    only(0, 2);
}

void EndingArt::draw(const home::HomeArt& kit, int64_t L, const Ending& v, const GpuTexture& fb, std::vector<GsDraw>& out) {
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.show = true;
    cx.fb = &fb;
    cx.out = &out;
    const bool last = v.last_from >= 0 && L >= v.last_from;
    const int64_t from = last ? v.last_from : v.first, black = last ? v.leave : v.skip;
    const int64_t gone = black >= 0 ? std::max<int64_t>(L - black, 0) : 0;
    if (L < from || gone >= Ending::kFade) return;
    const int64_t c = L - from + 1;
    if (!last) {
        roll(kit, cx, c, v);
    } else {
        const bool won = v.place == 0;
        const uint32_t pk = won ? kTocFirst : kTocOther;
        kit.play_seq(cx, pk, won ? kSeqFirstIn : kSeqOtherIn, c, false, true);
        kit.play_seq(cx, pk, won ? kSeqFirst : kSeqOther, std::max<int64_t>(c - 61, 0), true, true);   // after the first one
        cx.frame_ov[{pk, won ? 0x0Fu : 0x10u}] = 5u + static_cast<uint32_t>(v.group);
        if (!won) {
            if (v.place < 9) cx.ov[{pk, 0u}][kPropAlpha] = 0.0;
            cx.frame_ov[{pk, 0u}] = 0x0B;
            cx.frame_ov[{pk, 1u}] = static_cast<uint32_t>((v.place + 1) % 10) + 10u;
        }
        kit.walk(cx, pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    }
    if (c < Ending::kFadeIn - 1) kit.emit_black(cx, static_cast<int>(128 * (Ending::kFadeIn - c) / Ending::kFadeIn));
    if (gone > 0) kit.emit_black(cx, static_cast<int>(128 * gone / Ending::kFade));
}

}  // namespace tour
