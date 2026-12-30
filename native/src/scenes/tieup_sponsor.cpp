#include "scenes/parts_preview.h"
#include "scenes/tieup_sponsor.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>

#include "formats/toc.h"
#include "game/ca_points.h"
#include "platform/log.h"
#include "render/model_xform.h"
#include "scenes/battle_reward.h"
#include "scenes/info_text.h"
#include "scenes/test_run_art.h"

namespace tieup {
namespace {

using garage::InfoText;
using garage::RivalTable;
using garage::SponsorTable;
using garage::TestRunArt;

// Packages (tieup_sponsor.md)
constexpr uint32_t kTocHeader = 19301, kTocHelp = 19241;
constexpr uint32_t kTocNotice = 19306, kTocAsk = 19307;
constexpr uint32_t kTocBack = 19449, kTocPanel = 19450, kTocLogos = 19451;
constexpr uint32_t kTocBattleBg = 19456, kTocBattleIcons = 19452, kTocBattleData = 19453, kTocBattleHelp = 19457;
constexpr uint32_t kTocSuccess = 19454, kTocFailure = 19455, kTocResLogo = 19458;
constexpr uint32_t kTocNotMade = 19459, kTocFull = 19460;

// Sequences (tieup_sponsor.md: slot 0 = entry, slot 1 = exit, slot 2 = loop)
constexpr int kSeqBackIn = 0x15B;
constexpr int kSeqPanelIn = 0x134, kSeqPanelOut = 0x135;
constexpr int kSeqLogosIn = 0x136, kSeqLogosOut = 0x137;
constexpr int kSeqLogosNext = 0x138, kSeqLogosPrev = 0x139;
constexpr int kSeqNameNext = 0x14B, kSeqNamePrev = 0x14C;
constexpr int kSeqArrows = 0x2B;
constexpr int kSeqBattleBgIn = 0x13E, kSeqBattleBgLoop = 0x15A;
constexpr int kSeqBattleIconsIn = 0x13A, kSeqBattleIconsOut = 0x13B;
constexpr int kSeqBattleDataIn = 0x13C, kSeqBattleDataOut = 0x13D;
constexpr int kSeqHelpIn = 0x143, kSeqHelpOut = 0x144;
constexpr int kSeqLogoIn = 0x145, kSeqLogoOut = 0x146;
constexpr int kSeqSuccessIn = 0x13F, kSeqSuccessOut = 0x140, kSeqSuccessLoop = 0x14F;
constexpr int kSeqFailureIn = 0x141, kSeqFailureOut = 0x142;
constexpr int kSeqNotMadeIn = 8, kSeqNotMadeOut = 9;
constexpr int kSeqFullIn = 0x150, kSeqFullOut = 0x151;
constexpr int kSeqNoticeIn = 0x8, kSeqNoticeOut = 0x9;
constexpr int kSeqAskIn = 0xA, kSeqAskOut = 0xB;

// Node properties & parts
constexpr int kPropX = 2, kPropAlpha = 15, kPropBank = 23;
constexpr uint32_t kArrowRight = 0, kArrowLeft = 1, kArrows = 0x15, kBadge = 9, kStamp = 0x1A;
constexpr uint32_t kNoticeText = 17, kAskText = 35;
constexpr uint32_t kBattleLight = 4;   // the two gold tiles of the battle page
constexpr uint32_t kFullLight = 6;   // the two lights of YES / NO

// Messages (tieup_sponsor.md)
constexpr uint32_t kMsgName = 0x8D1;
constexpr uint32_t kMsgHelpEmpty = 0x32E;
constexpr uint32_t kMsgCountLabel = 0xF21, kMsgFeeLabel = 0xF22, kMsgOf = 0xF23;
constexpr uint32_t kMsgNone = 0xF24, kMsgFull = 0xF25;
constexpr uint32_t kMsgAskEnd = 0xF26, kMsgEnded = 0xF27;
constexpr uint32_t kMsgSuccess = 0xF28, kMsgFailure = 0xF29, kMsgNotMade = 0xF2A;
constexpr uint32_t kMsgBattleIcon = 0xF2B;
constexpr uint32_t kMsgBattleHelp = 0xF2D;
constexpr uint32_t kMsgHelpTry = 0xF2F, kMsgHelpCancel = 0xF30, kMsgHelpChoose = 0xF31;
constexpr uint32_t kMsgRefused = 0xF33;
constexpr uint32_t kMsgAssist = 0x343;
constexpr uint32_t kMsgYes = 0x2C7, kMsgNo = 0x2C8;
constexpr uint32_t kMsgWay = 0x333, kMsgDashes = 0x371;
constexpr uint32_t kMsgTime = 0x3B7, kMsgPoints = 0x3B1;   // number and "pts"
constexpr uint32_t kLatinNames = 0x15;

int battle_kind_part0_frame(int kind) {
    switch (kind) {
    case 0: return 9;
    case 1: return 5;
    case 2:
    case 7: return 10;
    case 3: return 7;
    case 4: return 8;
    case 5: return 11;
    case 6: return 6;
    default: return 9;
    }
}

int battle_kind_part5_frame(int kind) {
    switch (kind) {
    case 1:
    case 6: return 3;
    case 2:
    case 5:
    case 7: return 4;
    default: return -1;
    }
}

constexpr uint32_t kMsgHelpTitle = 0xF32;
// FUN_00319D00: name of the kind of a battle.
uint32_t kind_name(int kind) {
    switch (kind) {
    case 1: case 8: return 0x369;
    case 2: case 7: return 0x3A3;
    case 3: return 0x37E;
    case 4: return 0x38A;
    case 5: return 0x3A4;
    case 6: return 0x36B;
    default: return 0x39E;
    }
}

std::pair<uint32_t, uint32_t> help_pic_and_msg(int kind) {
    switch (kind) {
    case 0: return {4u, 0xF34u};
    case 1: return {0u, 0xF35u};
    case 2:
    case 7: return {5u, 0xF3Au};
    case 3: return {2u, 0xF38u};
    case 4: return {3u, 0xF39u};
    case 5: return {6u, 0xF36u};
    case 6: return {1u, 0xF37u};
    default: return {4u, 0xF34u};
    }
}

InfoText::Glyphs time_glyphs(const home::HomeArt& kit, int32_t frames, int bank = 0) {
    constexpr int64_t kMaxMs = 99LL * 60000 + 59LL * 1000 + 999;
    const int64_t total_ms = std::clamp<int64_t>(static_cast<int64_t>(frames) * 1000 / 60, 0, kMaxMs);
    const int mins = static_cast<int>(total_ms / 60000);
    const int secs = static_cast<int>((total_ms / 1000) % 60);
    const int ms = static_cast<int>(total_ms % 1000);
    return InfoText::message(kit, kMsgTime, {mins, secs, ms}, bank);
}

}  // namespace

// FUN_0022C2F0 case 3: sponsor test outcome without modifying 0x49CC, distance, or car wear.
int apply_sponsor_result(saveio::SaveData& save, int sponsor, int rival_id, bool won) {
    if (!save.usable()) return won ? 0 : 1;
    garage::take_from_parking(save, rival_id);
    if (won) {
        const int fans = garage::current_level_failed(save) ? 1 : 15;
        save.set_s32(0xC30, save.s32(0xC30) + fans);
        save.set_s32(0xD6C, save.s32(0xD6C) + fans);
        if (SponsorTable::contracts(save) < TieUp::kMaxContracts) {
            if (sponsor >= 0 && sponsor < TieUp::kMaxKnown) {
                const size_t byte = 0xCE54 + static_cast<size_t>(sponsor) / 8;
                save.set_u8(byte, static_cast<uint8_t>(save.u8(byte) | (1u << (sponsor % 8))));
                save.set_s32(0xC20, save.s32(0xC20) + 1);
            }
            return 0;
        }
        return 2;
    }
    save.set_s32(0xD6C, std::max(0, save.s32(0xD6C) - 3));
    return 1;
}

// Drawing helpers (nested, so that they see HomeArt as its friend does).
struct TieUpArt::Parts {
static InfoText::Glyphs name_msg(const home::HomeArt& kit, uint32_t mid, int sid) {
    if (sid < 0) return InfoText::message(kit, mid);
    const std::vector<uint16_t> raw = kit.raw_msg(mid);
    const bool has_arg = std::find(raw.begin(), raw.end(), static_cast<uint16_t>(0xFFFB)) != raw.end();
    if (has_arg) return InfoText::message(kit, mid, {kit.msg(kMsgName + static_cast<uint32_t>(sid))});
    InfoText::Glyphs g = InfoText::message(kit, kMsgName + static_cast<uint32_t>(sid));
    const InfoText::Glyphs tail = InfoText::message(kit, mid);
    g.insert(g.end(), tail.begin(), tail.end());
    return g;
}

static void put_box(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, const InfoText::Glyphs& g,
             const TestRunArt::Boxes& boxes) {
    const auto it = boxes.find(part);
    if (it == boxes.end()) return;
    const home::HomeArt::Box b = kit.box(pk, part);
    InfoText::put(kit, cx, pk, part, it->second.first - b.x, it->second.second - b.y, g, InfoText::font_of(kit, pk, part));
}

static void draw_centered_text(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part,
                        const InfoText::Glyphs& text) {
    constexpr int kLine = 22;
    TestRunArt::Boxes boxes;
    TestRunArt::collect_boxes(kit, pk, -1, 0.0, 0.0, boxes);
    const auto it = boxes.find(part);
    if (it == boxes.end()) return;
    const home::HomeArt::Box b = kit.box(pk, part);
    const double x = it->second.first - b.x;
    double y = it->second.second - b.y;
    std::vector<InfoText::Glyphs> lines(1);
    for (uint32_t c : text) {
        if (c == InfoText::kBreak) lines.emplace_back();
        else lines.back().push_back(c);
    }
    y += (b.h - kLine * static_cast<int>(lines.size())) / 2;
    for (const InfoText::Glyphs& line : lines) {
        InfoText::put(kit, cx, pk, part, x + std::floor((b.w - InfoText::width(kit, line, InfoText::kBig)) / 2.0), y,
                      line, InfoText::kBig);
        y += kLine;
    }
}

static void popup_notice(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t from, int64_t out, int64_t in_len,
                  const InfoText::Glyphs& text) {
    const bool closing = out >= 0;
    const int64_t c = cx.L - (closing ? out : from);
    kit.play_seq(cx, kTocNotice, closing ? kSeqNoticeOut : kSeqNoticeIn, c, false);
    kit.walk(cx, kTocNotice, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!closing && c >= in_len) draw_centered_text(kit, cx, kTocNotice, kNoticeText, text);
}

static void popup_yes_no(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t from, int64_t out, int64_t in_len,
                  int ask, int64_t blink_from, const InfoText::Glyphs& text) {
    const bool closing = out >= 0;
    const int64_t c = cx.L - (closing ? out : from);
    kit.play_seq(cx, kTocAsk, closing ? kSeqAskOut : kSeqAskIn, c, false);
    const bool texts = !closing && c >= in_len;
    const modesel::MotionSeq& sq = kit.seqs_.at(0);
    const double bl = sq.value(0, kPropAlpha, std::max<int64_t>(cx.L - blink_from, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
    for (int i = 0; i < 2; ++i) {
        cx.ov[{kTocAsk, 8u + static_cast<uint32_t>(i)}][kPropAlpha] = (texts && ask == i) ? bl : 0.0;
    }
    kit.walk(cx, kTocAsk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!texts) return;
    TestRunArt::Boxes boxes;
    TestRunArt::collect_boxes(kit, kTocAsk, -1, 0.0, 0.0, boxes);
    TestRunArt::text_at(kit, cx, kTocAsk, boxes, 0, kMsgYes, InfoText::kLatin);
    TestRunArt::text_at(kit, cx, kTocAsk, boxes, 1, kMsgNo, InfoText::kLatin);
    draw_centered_text(kit, cx, kTocAsk, kAskText, text);
}
};

// ------------------------------------------------------------------ TieUp state machine
bool TieUp::is_known(const saveio::SaveData& s, int id) {
    return s.usable() && id >= 0 && id < kMaxKnown && (s.u8(0xCE4C + static_cast<size_t>(id) / 8) >> (id % 8) & 1) != 0;
}

bool TieUp::is_contracted(const saveio::SaveData& s, int id) {
    return s.usable() && id >= 0 && id < kMaxKnown && SponsorTable::contracted(s, id);
}

void TieUp::refresh_known(const saveio::SaveData& s) {
    known.fill(0xFF);
    known_count = 0;
    if (!s.usable()) return;
    for (int i = 0; i < kMaxKnown; ++i) {
        if (is_known(s, i)) known[static_cast<size_t>(known_count++)] = static_cast<uint8_t>(i);
    }
}

void TieUp::refresh_contracts(const saveio::SaveData& s) {
    contracts.fill(0xFF);
    contract_count = 0;
    display_mask = 0;
    if (!s.usable()) return;
    for (int i = 0; i < kMaxKnown; ++i) {
        if (!SponsorTable::contracted(s, i)) continue;
        display_mask |= (1ull << i);
        if (contract_count < kMaxContracts) contracts[static_cast<size_t>(contract_count++)] = static_cast<uint8_t>(i);
    }
}

int TieUp::sponsor_at_list(int idx) const {
    const int n = active_count();
    if (n <= 0) return -1;
    const int k = ((idx % n) + n) % n;
    return is_choose_group() ? static_cast<int>(contracts[static_cast<size_t>(k)])
                             : static_cast<int>(known[static_cast<size_t>(k)]);
}

int64_t TieUp::page_in_len(State s) const {
    switch (s) {
    case State::kSuccess: return std::max(lens.success_in, lens.logo_in);
    case State::kFailure: return std::max(lens.failure_in, lens.logo_in);
    case State::kNotMade: return std::max(lens.notmade_in, lens.logo_in);
    case State::kFull: return lens.full_in;
    default: return 0;
    }
}

int64_t TieUp::page_out_len(State s) const {
    switch (s) {
    case State::kSuccess: return std::max(lens.success_out, lens.logo_out);
    case State::kFailure: return std::max(lens.failure_out, lens.logo_out);
    case State::kNotMade: return std::max(lens.notmade_out, lens.logo_out);
    case State::kFull: return lens.full_out;
    default: return 0;
    }
}

void TieUp::open(int64_t first_label, const saveio::SaveData& save, int cursor_sponsor) {
    const SeqLens keep_lens = lens;
    const bool keep_battle = battle_built;
    *this = TieUp{};
    lens = keep_lens;
    battle_built = keep_battle;
    first = fade_in_from = first_label;
    refresh_known(save);
    refresh_contracts(save);
    if (known_count == 0) {
        state = State::kNone;
        dlg_from = first_label;
        return;
    }
    state = State::kList;
    cursor = 0;
    for (int i = 0; i < known_count; ++i) {
        if (known[static_cast<size_t>(i)] == static_cast<uint8_t>(cursor_sponsor)) {
            cursor = i;
            break;
        }
    }
    before = cursor;
    list_from = first_label;
    list_enter = true;
    arrows = first_label + list_in_len() + 1;
}

void TieUp::open_result(int64_t first_label, const saveio::SaveData& save, int kind, int sponsor) {
    const SeqLens keep_lens = lens;
    const bool keep_battle = battle_built;
    *this = TieUp{};
    lens = keep_lens;
    battle_built = keep_battle;
    first = fade_in_from = first_label;
    result_sponsor = sponsor;
    refresh_known(save);
    refresh_contracts(save);
    cursor = 0;
    for (int i = 0; i < known_count; ++i) {
        if (known[static_cast<size_t>(i)] == static_cast<uint8_t>(sponsor)) {
            cursor = i;
            break;
        }
    }
    before = cursor;
    state = kind == 0 ? State::kSuccess : kind == 1 ? State::kFailure : State::kFull;
    ask = 0;   // kFull starts on YES
    page_from = first_label;
    blink_from = first_label + page_in_len(state);
}

void TieUp::fill_battle_data(const RivalTable* rivals) {
    battle_kind = 0;
    battle_course = 0;
    battle_uphill = false;
    battle_target_frames = 0;
    battle_target_pts = 0;
    if (!rivals || battle_rival < 0) return;
    const uint8_t* raw = rivals->raw_row(battle_rival);
    if (!raw) return;
    const auto u32 = [](const uint8_t* q) {
        return static_cast<int32_t>(static_cast<uint32_t>(q[0]) | (static_cast<uint32_t>(q[1]) << 8) |
                                    (static_cast<uint32_t>(q[2]) << 16) | (static_cast<uint32_t>(q[3]) << 24));
    };
    battle_kind = raw[0x30];
    battle_course = raw[0x48];
    battle_uphill = (raw[0x37] & 0x20) != 0;
    battle_target_frames = u32(raw + 0x18);
    battle_target_pts = u32(raw + 0x20);
}

void TieUp::return_from_course(int64_t first_label, const saveio::SaveData& save) {
    first = fade_in_from = battle_from = first_label;
    leave_at = battle_out = list_back_out = course_out = race_out = -1;
    dlg_from = dlg_out = page_from = page_out = -1;
    refresh_known(save);
    refresh_contracts(save);
    for (int i = 0; i < known_count; ++i) {
        if (known[static_cast<size_t>(i)] == static_cast<uint8_t>(battle_sponsor)) {
            cursor = i;
            break;
        }
    }
    before = cursor;
    state = State::kBattle;
    battle_cursor = 1;
    battle_enter = true;
    battle_car_changed = true;
    blink_from = first_label + battle_in_len();
}

void TieUp::update(int64_t L, saveio::SaveData* save) {
    if (leave_at >= 0 || course_out >= 0 || race_out >= 0) return;
    if (battle_out >= 0) {
        if (L >= battle_out + kFadeOut) {
            battle_out = -1;
            state = State::kBattle;
            battle_from = fade_in_from = L;
            battle_cursor = 0;
            battle_enter = true;
            battle_car_changed = true;
            blink_from = L + battle_in_len();
        }
        return;
    }
    if (list_back_out >= 0) {
        if (L >= list_back_out + kFadeOut) {
            list_back_out = -1;
            state = State::kList;
            fade_in_from = list_from = L;
            list_enter = true;
            arrows = L + list_in_len() + 1;
            dir = 0;
            turn = -1;
            before = cursor;
        }
        return;
    }

    // Popups closing (19306 / 19307 / 19457)
    if (dlg_out >= 0) {
        const bool is_ask = (state == State::kAskEnd || state == State::kAskReplace || state == State::kAssist);
        const bool is_help = (state == State::kHelp);
        const int64_t out_len = is_help ? lens.help_out : is_ask ? lens.ask_out : lens.notice_out;
        if (L > dlg_out + out_len) {
            dlg_out = -1;
            const State prev = state;
            state = dlg_next;
            if (state == State::kEnded) {
                // FUN_00238D20: end the contract when state 4 begins; list badge/help/count update when it closes.
                dlg_from = L;
                const int sid = sponsor_at_list(cursor);
                if (save && save->usable() && sid >= 0) {
                    SponsorTable::cancel_contract(*save, sid);
                    ++written;
                }
            } else if (state == State::kReplaced) {
                dlg_from = L;
            } else if (state == State::kSuccess) {
                if (save && save->usable()) refresh_contracts(*save);
                page_from = L;
                page_out = -1;
            } else if (state == State::kList) {
                dlg_from = -1;
                if (prev == State::kEnded && save && save->usable()) refresh_contracts(*save);
                list_enter = false;
                arrows = L;
            } else if (state == State::kChoose) {
                dlg_from = -1;
                list_enter = false;
                arrows = L;
            } else if (state == State::kBattle) {
                dlg_from = -1;
                battle_enter = false;
                blink_from = L;
            }
        }
        return;
    }

    // Result pages closing
    if (page_out >= 0 && L > page_out + page_out_len(state)) {
        page_out = -1;
        state = page_next;
        if (state == State::kChoose) {
            if (save && save->usable()) refresh_contracts(*save);
            choose_cursor = 0;
            before = 0;
            dir = 0;
            turn = -1;
            list_enter = true;
            list_from = L;
            arrows = L + list_in_len() + 1;
        } else if (state == State::kNotMade) {
            page_from = L;
        } else if (state == State::kList) {
            if (save && save->usable()) {
                refresh_known(*save);
                refresh_contracts(*save);
            }
            if (known_count == 0) {
                state = State::kNone;
                dlg_from = L;
                return;
            }
            cursor = 0;
            for (int i = 0; i < known_count; ++i) {
                if (known[static_cast<size_t>(i)] == static_cast<uint8_t>(result_sponsor)) {
                    cursor = i;
                    break;
                }
            }
            before = cursor;
            dir = 0;
            turn = -1;
            list_from = L;
            list_enter = true;
            arrows = L + list_in_len() + 1;
        }
    }
}

TieUp::Event TieUp::tick(int64_t L, uint16_t edges, uint16_t pressed, saveio::SaveData* save,
                          const SponsorTable* sponsors, const RivalTable* rivals) {
    if (leave_at >= 0 || battle_out >= 0 || list_back_out >= 0 || course_out >= 0 || race_out >= 0 ||
        dlg_out >= 0 || page_out >= 0) {
        return Event::kNone;
    }
    const bool ok = (edges & pad::kCross) != 0;
    const bool cancel = (edges & pad::kTriangle) != 0;
    const bool help = (pressed & pad::kR1) != 0 && cancel;

    // Battle page (state 5)
    if (state == State::kBattle) {
        if (!battle_open_at(L)) return Event::kNone;
        if (help) {
            state = State::kHelp;
            dlg_from = L;
            dlg_out = -1;
            return Event::kOk;
        }
        if (cancel) {
            list_back_out = L;
            return Event::kCancel;
        }
        if (ok) {
            if (battle_cursor == 0) {
                state = State::kAssist;
                assist = (save && save->usable() && save->u32(0x21D40) != 0) ? 1 : 0;
                dlg_from = L;
                dlg_out = -1;
                blink_from = L + lens.ask_in;
                return Event::kOk;
            }
            course_out = L;
            return Event::kOk;
        }
        const int d = (edges & pad::kRight) != 0 ? 1 : (edges & pad::kLeft) != 0 ? -1 : 0;
        if (d != 0) {
            const int next = battle_cursor + d;
            if (next < 0 || next > 1) return Event::kBlocked;
            battle_cursor = next;
            blink_from = L;
            return Event::kMove;
        }
        return Event::kNone;
    }

    // Shift assist question over battle page (state 6)
    if (state == State::kAssist) {
        if (L < dlg_from + lens.ask_in) return Event::kNone;
        if (cancel) {
            dlg_out = L;
            dlg_next = State::kBattle;
            return Event::kCancel;
        }
        if (ok) {
            race_out = L;
            return Event::kOk;
        }
        if ((edges & (pad::kUp | pad::kDown)) != 0) {
            assist = 1 - assist;
            blink_from = L;
            return Event::kMove;
        }
        return Event::kNone;
    }

    // HELP overlay over battle page (state 7)
    if (state == State::kHelp) {
        if (L < dlg_from + lens.help_in) return Event::kNone;
        if (!ok && !cancel) return Event::kNone;
        dlg_out = L;
        dlg_next = State::kBattle;
        return ok ? Event::kOk : Event::kCancel;
    }

    // Notice popups (19306)
    if (state == State::kNone || state == State::kRefused || state == State::kEnded || state == State::kReplaced) {
        if (L < dlg_from + lens.notice_in) return Event::kNone;
        if (state == State::kNone) {
            if (!ok && !cancel) return Event::kNone;
            leave_at = L;
            return ok ? Event::kOk : Event::kCancel;
        }
        if (state == State::kReplaced) {
            if (!ok) return Event::kNone;
            // End old contract, set new contract bit in sys+0xCE54, and increment sys+0xC20.
            if (save && save->usable()) {
                const int old_id = (choose_cursor >= 0 && choose_cursor < contract_count)
                                       ? static_cast<int>(contracts[static_cast<size_t>(choose_cursor)])
                                       : -1;
                if (old_id >= 0) SponsorTable::cancel_contract(*save, old_id);
                if (result_sponsor >= 0 && result_sponsor < kMaxKnown) {
                    const size_t byte = 0xCE54 + static_cast<size_t>(result_sponsor) / 8;
                    save->set_u8(byte, static_cast<uint8_t>(save->u8(byte) | (1u << (result_sponsor % 8))));
                    save->set_s32(0xC20, save->s32(0xC20) + 1);
                }
                ++written;
            }
            dlg_out = L;
            dlg_next = State::kSuccess;
            return Event::kOk;
        }
        if (!ok && !cancel) return Event::kNone;
        dlg_out = L;
        dlg_next = State::kList;
        return ok ? Event::kOk : Event::kCancel;
    }

    // YES/NO question popups (19307)
    if (state == State::kAskEnd || state == State::kAskReplace) {
        if (L < dlg_from + lens.ask_in) return Event::kNone;
        if (cancel) {
            if (ask != 1) blink_from = L;
            ask = 1;
            return Event::kCancel;
        }
        if (ok) {
            dlg_out = L;
            if (state == State::kAskEnd) dlg_next = ask == 0 ? State::kEnded : State::kList;
            else dlg_next = ask == 0 ? State::kReplaced : State::kChoose;
            return Event::kOk;
        }
        if ((edges & (pad::kUp | pad::kDown)) != 0) {
            ask = 1 - ask;
            blink_from = L;
            return Event::kMove;
        }
        return Event::kNone;
    }

    // Full-contracts choice page (state 9)
    if (state == State::kFull) {
        if (L < page_from + page_in_len(state)) return Event::kNone;
        if (cancel) {
            if (ask != 1) blink_from = L;
            ask = 1;
            return Event::kCancel;
        }
        if (ok) {
            page_out = L;
            page_next = ask == 0 ? State::kChoose : State::kNotMade;
            return Event::kOk;
        }
        if ((edges & (pad::kUp | pad::kDown)) != 0) {
            ask = 1 - ask;
            blink_from = L;
            return Event::kMove;
        }
        return Event::kNone;
    }

    // Result pages (8, 0xA, 0xE)
    if (state == State::kSuccess || state == State::kFailure || state == State::kNotMade) {
        if (L < page_from + page_in_len(state)) return Event::kNone;
        if (!ok && !cancel) return Event::kNone;
        page_out = L;
        page_next = State::kList;
        return ok ? Event::kOk : Event::kCancel;
    }

    // List pages (state 0 / state 0xB)
    if (!list_open_at(L) || turning(L, lens.names_turn + 2)) return Event::kNone;
    if (state == State::kList) {
        if (cancel) {
            leave_at = L;
            return Event::kCancel;
        }
        if (ok) {
            const int sid = sponsor_at_list(cursor);
            if (sid < 0) return Event::kNone;
            if (display_contracted(sid)) {
                state = State::kAskEnd;
                ask = 1;   // starts on NO
                dlg_from = L;
                dlg_out = -1;
                blink_from = L + lens.ask_in;
                return Event::kOk;
            }
            if (!battle_built) return Event::kBlocked;
            const int rid = sponsors ? sponsors->test_rival(sid) : -1;
            const int cid = sponsors ? sponsors->test_car(sid) : -1;
            const uint8_t* raw = rivals ? rivals->raw_row(rid) : nullptr;
            // State 2 check: sys 0xCD8 != 0 and course byte in 0xB..0x12 -> refused.
            if (save && save->usable() && save->u32(0xCD8) != 0 && raw && raw[0x48] >= 0xB && raw[0x48] <= 0x12) {
                state = State::kRefused;
                dlg_from = L;
                dlg_out = -1;
                return Event::kBlocked;
            }
            battle_sponsor = sid;
            battle_rival = rid;
            battle_car = cid;
            fill_battle_data(rivals);
            battle_out = L;
            return Event::kOk;
        }
    } else {
        // State::kChoose (0xB)
        if (cancel) {
            state = State::kFull;
            ask = 0;   // starts on YES
            page_from = L;
            page_out = -1;
            blink_from = L + page_in_len(State::kFull);
            return Event::kCancel;
        }
        if (ok) {
            if (contract_count <= 0) return Event::kNone;
            state = State::kAskReplace;
            ask = 1;   // starts on NO
            dlg_from = L;
            dlg_out = -1;
            blink_from = L + lens.ask_in;
            return Event::kOk;
        }
    }

    const int d = (edges & pad::kRight) != 0 ? 1 : (edges & pad::kLeft) != 0 ? -1 : 0;
    const int n = active_count();
    if (d == 0 || n < 2) return Event::kNone;
    int& cur = is_choose_group() ? choose_cursor : cursor;
    // Around the ends only when there are three or more.
    if (n == 2 && (cur + d < 0 || cur + d >= n)) return Event::kBlocked;
    before = cur;
    cur = (cur + d + n) % n;
    dir = d;
    turn = arrows = L;
    return Event::kMove;
}

// ------------------------------------------------------------------ TieUpArt
bool TieUpArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : {kTocBack, kTocPanel, kTocLogos, kTocBattleBg, kTocBattleIcons, kTocBattleData, kTocBattleHelp,
                        kTocSuccess, kTocFailure, kTocResLogo, kTocNotMade, kTocFull, kTocNotice, kTocAsk}) {
        if (kit.pk_.count(id) != 0) continue;
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "TIE-UP package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    if (!sponsors_.load(game, err) || !rivals_.load(game, err)) return false;
    for (size_t i = 0; i < cap_sums_.size(); ++i) {
        const uint8_t* row = rivals_.raw_row(sponsors_.test_rival(static_cast<int>(i)));
        if (!row || row[0x30] != 6) continue;
        const std::vector<int> marks = game::cap_marks(game, row[0x18]);
        cap_sums_[i] = std::accumulate(marks.begin(), marks.end(), 0);
    }
    return true;
}

void TieUpArt::fill_lengths(const home::HomeArt& kit, SeqLens& lens) {
    const auto len = [&](int seq, int64_t fallback) {
        const auto it = kit.seqs_.find(seq);
        return it != kit.seqs_.end() ? static_cast<int64_t>(it->second.length) : fallback;
    };
    lens.back_in = len(kSeqBackIn, lens.back_in);
    lens.panel_in = len(kSeqPanelIn, lens.panel_in);
    lens.panel_out = len(kSeqPanelOut, lens.panel_out);
    lens.logos_in = len(kSeqLogosIn, lens.logos_in);
    lens.logos_out = len(kSeqLogosOut, lens.logos_out);
    lens.logos_turn = len(kSeqLogosNext, lens.logos_turn);
    lens.names_turn = len(kSeqNameNext, lens.names_turn);
    lens.battle_bg_in = len(kSeqBattleBgIn, lens.battle_bg_in);
    lens.battle_bg_loop = len(kSeqBattleBgLoop, lens.battle_bg_loop);
    lens.battle_icons_in = len(kSeqBattleIconsIn, lens.battle_icons_in);
    lens.battle_icons_out = len(kSeqBattleIconsOut, lens.battle_icons_out);
    lens.battle_data_in = len(kSeqBattleDataIn, lens.battle_data_in);
    lens.battle_data_out = len(kSeqBattleDataOut, lens.battle_data_out);
    lens.help_in = len(kSeqHelpIn, lens.help_in);
    lens.help_out = len(kSeqHelpOut, lens.help_out);
    lens.logo_in = len(kSeqLogoIn, lens.logo_in);
    lens.logo_out = len(kSeqLogoOut, lens.logo_out);
    lens.success_in = len(kSeqSuccessIn, lens.success_in);
    lens.success_out = len(kSeqSuccessOut, lens.success_out);
    lens.success_loop = len(kSeqSuccessLoop, lens.success_loop);
    lens.failure_in = len(kSeqFailureIn, lens.failure_in);
    lens.failure_out = len(kSeqFailureOut, lens.failure_out);
    lens.notmade_in = len(kSeqNotMadeIn, lens.notmade_in);
    lens.notmade_out = len(kSeqNotMadeOut, lens.notmade_out);
    lens.full_in = len(kSeqFullIn, lens.full_in);
    lens.full_out = len(kSeqFullOut, lens.full_out);
    lens.notice_in = len(kSeqNoticeIn, lens.notice_in);
    lens.notice_out = len(kSeqNoticeOut, lens.notice_out);
    lens.ask_in = len(kSeqAskIn, lens.ask_in);
    lens.ask_out = len(kSeqAskOut, lens.ask_out);
}

void TieUpArt::open_battle_car(Renderer& r, const IFileSource& game, const saveio::SaveData& save, int car_id) {
    if (battle_car_ok_ && battle_car_id_ == car_id) return;
    close_battle_car(r);
    if (car_id < 0 || !save.usable()) return;
    battle_car_id_ = car_id;
    battle_car_rec_ = rivals_.record(car_id);
    battle_car_model_ = static_cast<uint32_t>(battle_car_rec_[8] | (battle_car_rec_[9] << 8));
    saveio::SaveData sv = save;
    if (sv.sys.size() < 0x3880 + battle_car_rec_.size()) return;
    std::copy(battle_car_rec_.begin(), battle_car_rec_.end(), sv.sys.begin() + 0x3880);
    sv.select_car(-1);
    std::string err;
    battle_car_ok_ = battle_g3d_.load(r, game, sv, err);
    BuildToc toc;
    if (battle_car_ok_ && (!toc.load(game, err) || !battle_g3d_.use_room(r, toc, game, garage::Garage3D::kRoomNotice, err))) log_info("tieup: room: %s", err.c_str());
    if (!battle_car_ok_) log_info("tieup: no 3D car for %d: %s", car_id, err.c_str());
}

void TieUpArt::close_battle_car(Renderer& r) {
    if (battle_car_ok_) battle_g3d_.unload(r);
    battle_car_ok_ = false;
    battle_car_id_ = -1;
}

void TieUpArt::draw_frame(const home::HomeArt& kit, GsBatch& gs, int64_t L, const TieUp& v, const GpuTexture& fb) {
    using State = TieUp::State;
    if (L < v.first) return;
    if (!v.battle_visible()) {
        std::vector<GsDraw> list;
        draw(kit, L, v, fb, list);
        for (const GsDraw& d : list) emit_draw(d, gs);
        return;
    }

    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.night = false;   // day colours
    cx.show = true;
    cx.fb = &fb;
    std::vector<GsDraw> list;
    cx.out = &list;

    const auto alpha = [&](uint32_t pk, uint32_t part, double a) { cx.ov[{pk, part}][kPropAlpha] = a; };
    const int64_t bc = std::max<int64_t>(L - v.battle_from, 0);
    const bool battle_open = v.battle_open_at(L);
    const bool on_battle = v.state == State::kBattle;

    // 1. 3D car of the test turning over backdrop 19456 (0x11A: entry 0x13E, loop 0x15A).
    const auto under = [&](const GpuTexture& target) {
        std::vector<GsDraw> bd;
        home::HomeArt::Ctx b = cx;
        b.fb = &target;
        b.out = &bd;
        kit.play_seq(b, kTocBattleBg, kSeqBattleBgIn, bc, false, true);
        kit.play_seq(b, kTocBattleBg, kSeqBattleBgLoop, bc, true, true);
        kit.walk(b, kTocBattleBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        for (const GsDraw& d : bd) emit_draw(d, gs);
    };
    if (battle_car_ok_) {
        const double yaw = modelxf::turntable_yaw_deg(static_cast<int>(L - v.battle_from + 1));
        const garage::Garage3D::View cam = partslib::preset_b_view();
        battle_g3d_.emit(gs, yaw, garage::kStageAll, [&]() { under(battle_g3d_.target()); }, true, &cam);
        const float W = static_cast<float>(Renderer::kTargetW), H = static_cast<float>(Renderer::kTargetH);
        const float cf = field_phase_odd() ? 192.0f : 64.0f;
        const auto vtx = [&](float x, float y) { return GsVertex{x * W, y * H, x, y, 128, 128, 128, 128, cf}; };
        const GsVertex c1[3] = {vtx(0, 0), vtx(1, 0), vtx(0, 1)}, c2[3] = {vtx(1, 0), vtx(0, 1), vtx(1, 1)};
        gs.add_triangle(fb, &battle_g3d_.target(), GsBlend::kNormal, c1);
        gs.add_triangle(fb, &battle_g3d_.target(), GsBlend::kNormal, c2);
    } else {
        under(fb);
    }

    // 2. 19453 (0x11C): course, direction, kind icon, target. Entry plays only when entering from list/outside.
    kit.play_seq(cx, kTocBattleData, kSeqBattleDataIn, v.battle_enter ? bc : v.lens.battle_data_in, false, true);
    cx.frame_ov[{kTocBattleData, 0u}] = static_cast<uint32_t>(battle_kind_part0_frame(v.battle_kind));
    const int p5 = battle_kind_part5_frame(v.battle_kind);
    if (p5 >= 0) cx.frame_ov[{kTocBattleData, 5u}] = static_cast<uint32_t>(p5);
    else alpha(kTocBattleData, 5u, 0.0);
    kit.walk(cx, kTocBattleData, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (battle_open || !v.battle_enter) {
        TestRunArt::Boxes boxes;
        TestRunArt::collect_boxes(kit, kTocBattleData, -1, 0.0, 0.0, boxes);
        const int course_msg = v.battle_kind == 7 ? 0x14 : v.battle_course;
        Parts::put_box(kit, cx, kTocBattleData, 7, InfoText::message(kit, RivalTable::course_name_message(course_msg) + kLatinNames), boxes);
        if (v.battle_kind == 7) {
            Parts::put_box(kit, cx, kTocBattleData, 8, InfoText::message(kit, kMsgDashes, {}, 3), boxes);
        } else {
            Parts::put_box(kit, cx, kTocBattleData, 8, InfoText::message(kit, kMsgWay + (v.battle_uphill ? 1u : 0u), {}, 3), boxes);
        }
        if (v.battle_kind == 7 || v.battle_kind == 5 || v.battle_kind == 2) {
            Parts::put_box(kit, cx, kTocBattleData, 4, time_glyphs(kit, v.battle_target_frames), boxes);
        } else if (v.battle_kind == 6) {
            const int s = v.current_sponsor();
            Parts::put_box(kit, cx, kTocBattleData, 4, InfoText::message(kit, kMsgPoints, {0, s >= 0 && s < static_cast<int>(cap_sums_.size()) ? cap_sums_[static_cast<size_t>(s)] : 0, 4}), boxes);
        } else if (v.battle_kind == 1) {
            Parts::put_box(kit, cx, kTocBattleData, 4, InfoText::message(kit, kMsgPoints, {0, v.battle_target_pts, 4}), boxes);
        }
    }

    // 3. 19452 (0x11B): GO BATTLE / COURSE DATA icons + choice highlight (choice object 0xB).
    kit.play_seq(cx, kTocBattleIcons, kSeqBattleIconsIn, v.battle_enter ? bc : v.lens.battle_icons_in, false, true);
    {
        const modesel::MotionSeq& sq = kit.seqs_.at(0);
        const double bl = sq.value(0, kPropAlpha, std::max<int64_t>(L - v.blink_from, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
        for (uint32_t i = 0; i < 2; ++i) {
            alpha(kTocBattleIcons, kBattleLight + i, (on_battle && battle_open && v.battle_cursor == static_cast<int>(i)) ? bl : 0.0);
        }
    }
    kit.walk(cx, kTocBattleIcons, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (battle_open || !v.battle_enter) {
        TestRunArt::Boxes iboxes;
        TestRunArt::collect_boxes(kit, kTocBattleIcons, -1, 0.0, 0.0, iboxes);
        Parts::put_box(kit, cx, kTocBattleIcons, 8, InfoText::message(kit, kMsgBattleIcon + static_cast<uint32_t>(std::clamp(v.battle_cursor, 0, 1))), iboxes);
    }

    // 4. Car line at the top right (FUN_00222AF0), same function as HOME / GARAGE.
    if (battle_car_ok_) {
        kit.car_block_of(cx, battle_car_model_, battle_car_rec_.data());
    }

    // 5. Day header (19301) and help bar (19241).
    kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    kit.cp_text(cx);
    kit.help_panel(cx);
    cx.ov[{kTocHelp, 0u}][kPropBank] = 2.0;   // SHORT CUT MENU greyed
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    if (on_battle) {
        const uint32_t help_msg = kMsgBattleHelp + static_cast<uint32_t>(std::clamp(v.battle_cursor, 0, 1));
        double pen = 24.0;
        for (uint32_t code : kit.msg(help_msg)) {
            kit.emit_glyph(cx, kit.cell_texture(1, code, 0), pen, 393.0, 128);
            pen += code < 130 ? 11 : 22;
        }
    }

    // 6. HELP (19457, state 7) or shift assist question (19307, state 6).
    if (v.state == State::kHelp) {
        const bool closing = v.dlg_out >= 0;
        const int64_t hc = std::max<int64_t>(L - (closing ? v.dlg_out : v.dlg_from), 0);
        kit.play_seq(cx, kTocBattleHelp, closing ? kSeqHelpOut : kSeqHelpIn, hc, false, true);
        const auto [pic, hmsg] = help_pic_and_msg(v.battle_kind);
        cx.frame_ov[{kTocBattleHelp, 0x11u}] = pic;
        kit.walk(cx, kTocBattleHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (!closing && hc >= v.lens.help_in) {
            TestRunArt::Boxes hboxes;
            TestRunArt::collect_boxes(kit, kTocBattleHelp, -1, 0.0, 0.0, hboxes);
            Parts::put_box(kit, cx, kTocBattleHelp, 0x12u, InfoText::message(kit, kMsgHelpTitle, {kit.msg(kind_name(v.battle_kind))}, 4), hboxes);
            Parts::put_box(kit, cx, kTocBattleHelp, 0x13u, InfoText::message(kit, hmsg), hboxes);
        }
    } else if (v.state == State::kAssist) {
        Parts::popup_yes_no(kit, cx, v.dlg_from, v.dlg_out, v.lens.ask_in, 1 - v.assist, v.blink_from,
                            InfoText::message(kit, kMsgAssist));
    }

    // 7. Fade overlays.
    const int64_t fade_out_at = v.list_back_out >= 0 ? v.list_back_out : v.course_out >= 0 ? v.course_out : v.race_out;
    if (fade_out_at >= 0) {
        const int64_t k = std::clamp<int64_t>(L - fade_out_at, 0, TieUp::kFadeOut);
        kit.emit_black(cx, static_cast<int>(128 * k / TieUp::kFadeOut));
    } else if (v.fade_in_from >= 0) {
        const int64_t c = L - v.fade_in_from;
        if (c >= 0 && c < TieUp::kFadeIn) {
            kit.emit_black(cx, static_cast<int>(128 * (TieUp::kFadeIn - c) / TieUp::kFadeIn));
        }
    }

    for (const GsDraw& d : list) emit_draw(d, gs);
}

void TieUpArt::draw(const home::HomeArt& kit, int64_t L, const TieUp& v, const GpuTexture& fb,
                    std::vector<GsDraw>& out) {
    using State = TieUp::State;
    if (L < v.first) return;
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.night = false;   // day colours
    cx.show = true;
    cx.fb = &fb;
    cx.out = &out;

    const auto alpha = [&](uint32_t pk, uint32_t part, double a) { cx.ov[{pk, part}][kPropAlpha] = a; };
    const bool leaving = v.leave_at >= 0 || v.battle_out >= 0;
    const bool list_vis = v.list_visible();
    const bool on_list = v.state == State::kList || v.state == State::kChoose;
    const bool list_open = v.list_open_at(L);

    // 1. Backdrop 19449: with entry on the list when entering, without entry behind result pages.
    const int64_t back_c = (list_vis && v.list_enter) ? std::max<int64_t>(L - v.list_from, 0) : v.lens.back_in;
    kit.play_seq(cx, kTocBack, kSeqBackIn, back_c, false, true);
    kit.walk(cx, kTocBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // 2. List (19450 panel + 19451 logos): stays visible behind popups 2, 3, 4, 0xC, 0xD.
    if (list_vis) {
        const int n = v.active_count();
        const int cur = v.active_cursor();
        if (n > 0) {
            const int shown = v.shown_index(L, v.lens.logos_turn);
            const bool turning = v.turning(L, v.lens.logos_turn);
            const int64_t logos_c = v.list_enter ? std::max<int64_t>(L - v.list_from, 0) : v.lens.logos_in;
            kit.play_seq(cx, kTocLogos, kSeqLogosIn, logos_c, false, true);
            if (turning) kit.play_seq(cx, kTocLogos, v.dir > 0 ? kSeqLogosNext : kSeqLogosPrev, L - v.turn, false, true);
            for (int i = 0; i < 4; ++i) {
                const int idx = i == 3 && turning && v.dir < 0 ? shown - 2 : shown + i - 1;
                const int sid = v.sponsor_at_list(idx);
                if (sid >= 0) cx.frame_ov[{kTocLogos, static_cast<uint32_t>(i)}] = static_cast<uint32_t>(sid);
            }
            if (n < 3) {
                if (shown < 1) alpha(kTocLogos, 0, 0.0);
                if (shown + 1 >= n) alpha(kTocLogos, 2, 0.0);
                alpha(kTocLogos, 3, 0.0);
            }
            kit.walk(cx, kTocLogos, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        }

        const bool turning = v.turning(L, v.lens.names_turn);
        const int64_t panel_c = v.list_enter ? std::max<int64_t>(L - v.list_from, 0) : v.lens.panel_in;
        kit.play_seq(cx, kTocPanel, kSeqPanelIn, panel_c, false, true);
        if (turning) kit.play_seq(cx, kTocPanel, v.dir > 0 ? kSeqNameNext : kSeqNamePrev, L - v.turn, false, true);

        double arrows = 0.0;
        if (list_open && on_list && !leaving && n > 0) {
            const modesel::MotionSeq& sq = kit.seqs_.at(kSeqArrows);
            arrows = sq.value(2, kPropAlpha, std::max<int64_t>(L - v.arrows, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
        }
        alpha(kTocPanel, kArrows, arrows);
        if (n < 3) {
            if (cur <= 0) alpha(kTocPanel, kArrowLeft, 0.0);
            if (cur >= n - 1) alpha(kTocPanel, kArrowRight, 0.0);
        }
        const int sid_cur = v.sponsor_at_list(cur);
        const bool is_con = v.is_choose_group() || v.display_contracted(sid_cur);
        cx.frame_ov[{kTocPanel, kStamp}] = is_con ? 0u : 1u;
        cx.frame_ov[{kTocPanel, kBadge}] = is_con ? 6u : 7u;
        kit.walk(cx, kTocPanel, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

        if (list_open) {
            TestRunArt::Boxes boxes;
            TestRunArt::collect_boxes(kit, kTocPanel, -1, 0.0, 0.0, boxes);
            Parts::put_box(kit, cx, kTocPanel, 4, InfoText::message(kit, kMsgOf, {v.contract_count, TieUp::kMaxContracts}, 3), boxes);
            Parts::put_box(kit, cx, kTocPanel, 5, InfoText::message(kit, kMsgCountLabel, {}, 1), boxes);
            Parts::put_box(kit, cx, kTocPanel, 6, InfoText::message(kit, kMsgFeeLabel, {}, 1), boxes);
            if (n > 0) {
                const int shown = v.shown_index(L, v.lens.names_turn);
                const int sid = v.sponsor_at_list(shown);
                if (sid >= 0) Parts::put_box(kit, cx, kTocPanel, 7, InfoText::money(kit, sponsors_.money(sid), 3, 4), boxes);
                const size_t from = cx.out->size();
                const auto name = [&](uint32_t part, int idx) {
                    const int nid = v.sponsor_at_list(idx);
                    if (nid < 0) return;
                    const auto it = boxes.find(part);
                    if (it == boxes.end()) return;
                    const home::HomeArt::Box b = kit.box(kTocPanel, part);
                    const auto& node = cx.ov[{kTocPanel, part}];
                    const double moved = node.count(kPropX) != 0 ? node.at(kPropX) - b.x : 0.0;
                    InfoText::put(kit, cx, kTocPanel, part, it->second.first - b.x + moved, it->second.second - b.y,
                                  InfoText::message(kit, kMsgName + static_cast<uint32_t>(nid)), InfoText::font_of(kit, kTocPanel, part));
                };
                name(2, shown);
                if (turning) name(3, shown + v.dir);
                if (const auto it2 = boxes.find(2); it2 != boxes.end()) {
                    const home::HomeArt::Box b2 = kit.box(kTocPanel, 2);
                    InfoText::cut(*cx.out, from, it2->second.first, it2->second.first + b2.w, true);
                }
            }
        }
    }

    // 3. Result pages (states 8, 9, 0xA, 0xE) + sponsor logo package 19458 (0x11D).
    const bool closing_page = v.page_out >= 0;
    const int64_t page_c = std::max<int64_t>(L - (closing_page ? v.page_out : v.page_from), 0);
    const bool page_texts = !closing_page && page_c >= v.page_in_len(v.state);

    if (v.state == State::kSuccess || v.state == State::kFailure || v.state == State::kNotMade) {
        const uint32_t pk = v.state == State::kSuccess ? kTocSuccess
                            : v.state == State::kFailure ? kTocFailure : kTocNotMade;
        const int seq_in = v.state == State::kSuccess ? kSeqSuccessIn
                           : v.state == State::kFailure ? kSeqFailureIn : kSeqNotMadeIn;
        const int seq_out = v.state == State::kSuccess ? kSeqSuccessOut
                            : v.state == State::kFailure ? kSeqFailureOut : kSeqNotMadeOut;
        kit.play_seq(cx, pk, closing_page ? seq_out : seq_in, page_c, false, true);
        if (v.state == State::kSuccess && !closing_page) {
            kit.play_seq(cx, kTocSuccess, kSeqSuccessLoop, page_c, true, true);
        }
        kit.walk(cx, pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

        // 0x11D = 19458: draw only part 0 (kSuccess), 1 (kFailure), or 2 (kNotMade).
        kit.play_seq(cx, kTocResLogo, closing_page ? kSeqLogoOut : kSeqLogoIn, page_c, false, true);
        const uint32_t show_part = v.state == State::kSuccess ? 0u : v.state == State::kFailure ? 1u : 2u;
        for (uint32_t p = 0; p < 3; ++p) {
            if (p == show_part) cx.frame_ov[{kTocResLogo, p}] = static_cast<uint32_t>(std::max(v.result_sponsor, 0));
            else alpha(kTocResLogo, p, 0.0);
        }
        kit.walk(cx, kTocResLogo, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

        if (page_texts) {
            TestRunArt::Boxes boxes;
            TestRunArt::collect_boxes(kit, pk, -1, 0.0, 0.0, boxes);
            if (v.state == State::kSuccess) {
                Parts::draw_centered_text(kit, cx, kTocSuccess, 0x17, Parts::name_msg(kit, kMsgSuccess, v.result_sponsor));
                Parts::put_box(kit, cx, kTocSuccess, 0x16, InfoText::message(kit, kMsgFeeLabel, {}, 1), boxes);
                if (v.result_sponsor >= 0 && v.result_sponsor < TieUp::kMaxKnown) {
                    Parts::put_box(kit, cx, kTocSuccess, 0x15, InfoText::money(kit, sponsors_.money(v.result_sponsor), 3, 4), boxes);
                }
            } else if (v.state == State::kFailure) {
                Parts::draw_centered_text(kit, cx, kTocFailure, 0x14, Parts::name_msg(kit, kMsgFailure, v.result_sponsor));
            } else {
                Parts::draw_centered_text(kit, cx, kTocNotMade, 0x11, Parts::name_msg(kit, kMsgNotMade, v.result_sponsor));
            }
        }
    } else if (v.state == State::kFull) {
        kit.play_seq(cx, kTocFull, closing_page ? kSeqFullOut : kSeqFullIn, page_c, false, true);
        const modesel::MotionSeq& sq = kit.seqs_.at(0);
        const double light = sq.value(0, kPropAlpha, std::max<int64_t>(L - v.blink_from, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
        for (int i = 0; i < 2; ++i) alpha(kTocFull, kFullLight + static_cast<uint32_t>(i), page_texts && v.ask == i ? light : 0.0);
        kit.walk(cx, kTocFull, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (page_texts) {
            TestRunArt::Boxes boxes;
            TestRunArt::collect_boxes(kit, kTocFull, -1, 0.0, 0.0, boxes);
            Parts::draw_centered_text(kit, cx, kTocFull, 0x21, InfoText::message(kit, kMsgFull));
            Parts::put_box(kit, cx, kTocFull, 0x22, InfoText::message(kit, kMsgYes), boxes);
            Parts::put_box(kit, cx, kTocFull, 0x23, InfoText::message(kit, kMsgNo), boxes);
        }
    }

    // 4. Day header (19301) and help bar (19241), as home_news.cpp.
    kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    kit.cp_text(cx);
    kit.help_panel(cx);
    cx.ov[{kTocHelp, 0u}][kPropBank] = 2.0;   // SHORT CUT MENU greyed
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);

    uint32_t help_msg = kMsgHelpEmpty;
    if (v.state == State::kList) {
        const int sid = v.sponsor_at_list(v.cursor);
        help_msg = v.display_contracted(sid) ? kMsgHelpCancel : kMsgHelpTry;
    } else if (v.is_choose_group()) {
        help_msg = kMsgHelpChoose;
    }
    if (help_msg != kMsgHelpEmpty) {
        double pen = 24.0;
        for (uint32_t code : kit.msg(help_msg)) {
            kit.emit_glyph(cx, kit.cell_texture(1, code, 0), pen, 393.0, 128);
            pen += code < 130 ? 11 : 22;
        }
    }

    // 5. Popups above everything (below fades).
    if (v.state == State::kNone) {
        Parts::popup_notice(kit, cx, v.dlg_from, v.dlg_out, v.lens.notice_in, InfoText::message(kit, kMsgNone));
    } else if (v.state == State::kRefused) {
        Parts::popup_notice(kit, cx, v.dlg_from, v.dlg_out, v.lens.notice_in, InfoText::message(kit, kMsgRefused));
    } else if (v.state == State::kAskEnd || v.state == State::kAskReplace) {
        const int sid = v.sponsor_at_list(v.active_cursor());
        Parts::popup_yes_no(kit, cx, v.dlg_from, v.dlg_out, v.lens.ask_in, v.ask, v.blink_from, Parts::name_msg(kit, kMsgAskEnd, sid));
    } else if (v.state == State::kEnded || v.state == State::kReplaced) {
        const int sid = v.sponsor_at_list(v.active_cursor());
        Parts::popup_notice(kit, cx, v.dlg_from, v.dlg_out, v.lens.notice_in, Parts::name_msg(kit, kMsgEnded, sid));
    }

    // 6. Fade overlays: 20 labels in on first page after open / open_result, 40 labels out before HOME / kBattle.
    if (v.leave_at >= 0) {
        const int64_t k = std::clamp<int64_t>(L - v.leave_at, 0, TieUp::kFadeOut);
        kit.emit_black(cx, static_cast<int>(128 * k / TieUp::kFadeOut));
    } else if (v.battle_out >= 0) {
        const int64_t k = std::clamp<int64_t>(L - v.battle_out, 0, TieUp::kFadeOut);
        kit.emit_black(cx, static_cast<int>(128 * k / TieUp::kFadeOut));
    } else if (v.fade_in_from >= 0) {
        const int64_t c = L - v.fade_in_from;
        if (c >= 0 && c < TieUp::kFadeIn) {
            kit.emit_black(cx, static_cast<int>(128 * (TieUp::kFadeIn - c) / TieUp::kFadeIn));
        }
    }
}

}  // namespace tieup
