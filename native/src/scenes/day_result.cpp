#include "scenes/day_result.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "formats/toc.h"
#include "input/pad_state.h"
#include "scenes/info_text.h"
#include "scenes/mode_select_submenu.h"

namespace dayres {
namespace {

using garage::InfoText;

// Packages (home.md 4.4 / 4.7)
constexpr uint32_t kTocResultBg = 19578;     // instance 0x55: backdrop bands and sweeping streaks
constexpr uint32_t kTocResultPanel = 19579;  // instance 0x56: TODAY'S RESULT / TODAY'S BATTLE panel
constexpr uint32_t kTocHeader = 19301;       // common header
constexpr uint32_t kTocHelp = 19241;         // common help bar

// Sequences (home.md 4.7)
constexpr int kSeqBgIn = 0x208;      // 19578 slot 0 (40 frames)
constexpr int kSeqBgLoop = 0x2C5;    // 19578 slot 1 (140-frame loop)
constexpr int kSeqPanelIn = 0x209;   // 19579 slot 0 (50 frames)
constexpr int kSeqArrows = 0x2B;     // 120-frame alpha pulse on arrow cmd 2

// Node properties
constexpr int kPropAlpha = 15, kPropBank = 23;

// Text parts of 19579 (FUN_00245A30, home.md 4.7)
constexpr uint32_t kPartNickname = 0x71;
constexpr uint32_t kPartTodayLabel = 0x48, kPartTotalLabel = 0x49;
constexpr uint32_t kPartTodayWin = 0x4A, kPartTodayLose = 0x4C;
constexpr uint32_t kPartTotalWin = 0x4B, kPartTotalLose = 0x4D;
constexpr uint32_t kPartTodayPct = 0x4E, kPartTotalPct = 0x4F;
constexpr uint32_t kPartArrows = 0x6D, kPartUp = 0, kPartDown = 1;
constexpr uint32_t kPartRowName = 2;      // name, wins, losses of row 0; the next row 3 parts on
constexpr uint32_t kPartSixthRow = 49;

// Messages (home.md 4.7)
constexpr uint32_t kMsgToday = 0x9F9, kMsgTotal = 0x9FA;
constexpr uint32_t kMsgNumber = 0x326, kMsgNickname = 0x330;
constexpr uint32_t kMsgNick0 = 0x650, kMsgNick1 = 0x688, kMsgRival = 0x6C0;
constexpr uint32_t kMsgPercent = 0x40A;
constexpr uint32_t kMsgNoGames = 0x312;  // "-----"

}  // namespace

TodayResults today_results(const saveio::SaveData* save) {
    TodayResults r;
    if (!save || !save->usable()) return r;
    constexpr int kMaxRivals = 0x165;
    r.total_wins = save->s16(0x24);
    r.total_losses = save->s16(0x26);
    r.today_wins = save->s16(0x60);
    r.today_losses = save->s16(0x62);
    r.entry_count = std::clamp(save->s32(0x5F8), 0, kMaxRivals);
    for (int i = 0; i < r.entry_count; ++i) {
        const int id = save->s32(0x64 + 4 * i);
        if (id < 0 || id >= kMaxRivals) continue;
        r.rows.push_back({id, save->s16(0x5FC + 4 * id + 2), save->s16(0x5FC + 4 * id)});
    }
    r.entry_count = static_cast<int>(r.rows.size());
    return r;
}

void DayResult::open(int64_t from, const saveio::SaveData* save) {
    *this = DayResult{};
    first = from;
    data = today_results(save);
    max_scroll = data.entry_count < 6 ? 0 : data.entry_count - kVisibleRows;
    arrows_from = from;
}

DayResult::Event DayResult::tick(int64_t L, uint16_t edges, const SeqLens& lens) {
    if (!steady(L, lens)) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    if (pressed(pad::kCross) || pressed(pad::kCircle)) {
        leave_at = L;
        return Event::kOk;
    }
    // CANCEL does nothing in state 1 (no cue).
    if (max_scroll > 0) {
        if (pressed(pad::kDown) && scroll < max_scroll) {
            ++scroll;
            return Event::kMove;
        }
        if (pressed(pad::kUp) && scroll > 0) {
            --scroll;
            return Event::kMove;
        }
    }
    return Event::kNone;
}

bool DayResultArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : {kTocResultBg, kTocResultPanel}) {
        if (kit.pk_.count(id) != 0) continue;
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "TODAY'S RESULT package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

void DayResultArt::fill_lengths(const home::HomeArt& kit, SeqLens& lens) {
    const auto seq_len = [&](int seq, int64_t fallback) {
        const auto it = kit.seqs_.find(seq);
        return it != kit.seqs_.end() ? static_cast<int64_t>(it->second.length) : fallback;
    };
    lens.bg_in = seq_len(kSeqBgIn, lens.bg_in);
    lens.bg_loop = seq_len(kSeqBgLoop, lens.bg_loop);
    lens.panel_in = seq_len(kSeqPanelIn, lens.panel_in);
}

bool DayResultArt::origin(const home::HomeArt& kit, uint32_t pkid, uint32_t part, int gid, double& x, double& y) {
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

double DayResultArt::pulse(const home::HomeArt& kit, int seq, uint32_t obj, int64_t t) {
    const auto it = kit.seqs_.find(seq);
    if (it == kit.seqs_.end()) return 1.0;
    const modesel::MotionSeq& sq = it->second;
    return sq.value(obj, kPropAlpha, std::max<int64_t>(t, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
}

void DayResultArt::put_percent(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, int wins, int losses) {
    double gx = 0.0, gy = 0.0;
    if (!origin(kit, pk, part, -1, gx, gy)) return;
    const int total = wins + losses;
    if (total <= 0) {
        InfoText::put(kit, cx, pk, part, gx, gy, InfoText::message(kit, kMsgNoGames), InfoText::font_of(kit, pk, part));
        return;
    }
    const double pct = static_cast<double>(wins) * 100.0 / static_cast<double>(total);
    InfoText::put(kit, cx, pk, part, gx, gy, InfoText::message(kit, kMsgPercent, {pct}), InfoText::font_of(kit, pk, part));
}

void DayResultArt::draw(const home::HomeArt& kit, int64_t L, const DayResult& v, const SeqLens& lens,
                        const GpuTexture& fb, std::vector<GsDraw>& out) {
    if (L < v.first) return;
    if (v.leave_at >= 0 && L - v.leave_at > kFadeOut) return;  // black during the load wait before the day HOME

    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.fb = &fb;
    cx.out = &out;

    const int64_t c = L - v.first;
    // 1. Backdrop (19578): seq 0x208 in + seq 0x2C5 idle loop.
    kit.play_seq(cx, kTocResultBg, kSeqBgIn, c, false, true);
    kit.play_seq(cx, kTocResultBg, kSeqBgLoop, c, true, true);
    kit.walk(cx, kTocResultBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // 2. Panel (19579): seq 0x209 in.
    kit.play_seq(cx, kTocResultPanel, kSeqPanelIn, c, false, true);
    if (v.data.entry_count > 5) {
        cx.ov[{kTocResultPanel, kPartArrows}][kPropAlpha] = v.texts_ready(L, lens) ? pulse(kit, kSeqArrows, 2, L - v.arrows_from) : 0.0;
        if (v.scroll == 0) cx.ov[{kTocResultPanel, kPartUp}][kPropAlpha] = 0.0;
        if (v.scroll == v.max_scroll) cx.ov[{kTocResultPanel, kPartDown}][kPropAlpha] = 0.0;
    } else {
        cx.ov[{kTocResultPanel, kPartArrows}][kPropAlpha] = 0.0;
    }
    cx.ov[{kTocResultPanel, kPartSixthRow}][kPropAlpha] = 0.0;
    kit.walk(cx, kTocResultPanel, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // 3. Texts (FUN_00245A30): appear when 0x209 has ended and stay during the fade-out.
    if (v.texts_ready(L, lens)) {
        const auto put_msg = [&](uint32_t part, uint32_t mid, const std::vector<garage::TextArg>& args = {}, int bank = 0) {
            double gx = 0.0, gy = 0.0;
            if (!origin(kit, kTocResultPanel, part, -1, gx, gy)) return;
            InfoText::put(kit, cx, kTocResultPanel, part, gx, gy, InfoText::message(kit, mid, args, bank),
                          InfoText::font_of(kit, kTocResultPanel, part));
        };
        const saveio::SaveData& sv = kit.save();
        put_msg(kPartNickname, kMsgNickname, {kit.msg(kMsgNick0 + sv.nick_word(0)), kit.msg(kMsgNick1 + sv.nick_word(1))});
        put_msg(kPartTodayLabel, kMsgToday, {}, 4);
        put_msg(kPartTotalLabel, kMsgTotal, {}, 4);
        put_msg(kPartTodayWin, kMsgNumber, {v.data.today_wins});
        put_msg(kPartTodayLose, kMsgNumber, {v.data.today_losses});
        put_msg(kPartTotalWin, kMsgNumber, {v.data.total_wins});
        put_msg(kPartTotalLose, kMsgNumber, {v.data.total_losses});
        put_percent(kit, cx, kTocResultPanel, kPartTodayPct, v.data.today_wins, v.data.today_losses);
        put_percent(kit, cx, kTocResultPanel, kPartTotalPct, v.data.total_wins, v.data.total_losses);
        for (int i = 0; i < kVisibleRows && v.scroll + i < v.data.entry_count; ++i) {
            const BattleRow& row = v.data.rows[static_cast<size_t>(v.scroll + i)];
            const uint32_t part = kPartRowName + 3u * static_cast<uint32_t>(i);
            put_msg(part, kMsgRival + static_cast<uint32_t>(row.rival_id));
            put_msg(part + 1, kMsgNumber, {row.wins});
            put_msg(part + 2, kMsgNumber, {row.losses});
        }
    }

    // 4. Header (19301) stays as on HOME.
    kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    kit.cp_text(cx);

    // 5. Narrow help bar without the grey text panel: SELECT / SHORT CUT MENU and CANCEL grey, OK on.
    kit.help_panel(cx, home::HomeArt::HelpBar::kClosed);
    cx.ov[{kTocHelp, 0}][kPropBank] = 1.0;
    cx.ov[{kTocHelp, 2}][kPropBank] = 1.0;
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);

    // 6. OK fade-out (40 labels to black).
    if (v.leave_at >= 0 && L >= v.leave_at) kit.emit_black(cx, modesel::sub_fade_alpha(L - v.leave_at));
}

}  // namespace dayres
