#include "scenes/name_entry.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "audio/sound_system.h"
#include "formats/toc.h"
#include "input/pad_state.h"
#include "platform/log.h"
#include "scenes/info_text.h"
#include "scenes/mode_select_scene.h"
#include "scenes/mode_select_submenu.h"
#include "scenes/test_run_art.h"
#include "ui/gs_draw.h"

namespace nameentry {
namespace {

using garage::InfoText;
using garage::TestRunArt;

// Packages (new_game.md section 2).
constexpr uint32_t kTocBg = 19376;        // background
constexpr uint32_t kTocKb = 19377;        // keyboard
constexpr uint32_t kTocQuestion = 19378;  // confirm question

// Sequences.
constexpr int kSeqBlink = 0;
constexpr int kSeqBgIn = 0x5F;
constexpr int kSeqKbIn = 0x60;
constexpr int kSeqQToKb = 0x61;
constexpr int kSeqKbToQ = 0x62;
constexpr int kSeqUnderlineBlink = 0x63;
constexpr int kSeqQOpen = 0x64;
constexpr int kSeqQClose = 0x65;

// Node properties.
constexpr int kPropX = 2, kPropAlpha = 15;

// Keyboard parts (package 19377).
constexpr uint32_t kPartBlurLetters = 104;
constexpr uint32_t kPartSharpLetters = 105;
constexpr uint32_t kPartUnderlines = 106;
constexpr uint32_t kPartKbHighlight = 109;

// Question parts (package 19378).
constexpr uint32_t kPartQYesText = 4;
constexpr uint32_t kPartQNoText = 5;
constexpr uint32_t kPartQMsgText = 6;
constexpr uint32_t kPartQHighlight = 7;

// Messages (new_game.md 2.2).
constexpr uint32_t kMsgYes = 0x2C7;
constexpr uint32_t kMsgNo = 0x2C8;
constexpr uint32_t kMsgQuestion = 0xA26;

// Default name "K_taro" cells: K=(0,10), _=(4,11), t=(3,6), a=(2,0), r=(3,4), o=(3,1).
constexpr game::NameCell kDefaultName[6] = {{0, 10}, {4, 11}, {3, 6}, {2, 0}, {3, 4}, {3, 1}};

int child_part(const UiPackage& pk, uint32_t parent_part, int child_index) {
    int type = 0;
    uint32_t idx = 0;
    pk.part(parent_part, type, idx);
    if (type != 1) return -1;
    const UiComp* row = pk.comp_of(static_cast<int>(pk.groups[idx].id));
    if (!row || child_index < 0 || static_cast<uint32_t>(child_index) >= row->n) return -1;
    return static_cast<int>(row->first + static_cast<uint32_t>(child_index));
}

}  // namespace

double NameEntryArt::blink_alpha(const home::HomeArt& kit, int seq_id, int64_t t) {
    const auto it = kit.seqs_.find(seq_id);
    if (it == kit.seqs_.end()) return 1.0;
    const modesel::MotionSeq& sq = it->second;
    const int64_t k = std::max<int64_t>(t, 0) % (static_cast<int64_t>(sq.length) + 1);
    return sq.value(0, kPropAlpha, k, 1.0);
}

void NameEntryArt::draw_question_text(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part,
                        const TestRunArt::Boxes& boxes, uint32_t mid) {
    const home::HomeArt::Box b = kit.box(pk, part);   // InfoText::put adds the place of the box
    const auto it = boxes.find(part);
    const double gx = it != boxes.end() ? it->second.first - b.x : 0.0;
    const double gy = it != boxes.end() ? it->second.second - b.y : 0.0;
    const InfoText::Glyphs g = InfoText::message(kit, mid);
    const InfoText::Font font = InfoText::font_of(kit, pk, part);
    const int line_h = font == InfoText::kBig ? 22 : 16;
    std::vector<InfoText::Glyphs> lines(1);
    for (uint32_t c : g) {
        if (c == InfoText::kBreak) lines.emplace_back();
        else lines.back().push_back(c);
    }
    double y = gy + (b.h - line_h * static_cast<int>(lines.size())) / 2;
    for (const InfoText::Glyphs& line : lines) {
        InfoText::put(kit, cx, pk, part, gx, y, line, font);   // the box centres its line
        y += line_h;
    }
}

void NameEntryState::open(int64_t from, bool advance_mode) {
    *this = NameEntryState{};
    first = from;
    advance = advance_mode;
    phase = Phase::kOpening;
    phase_from = from;
    blink_from = from;
    for (auto& c : name) c = game::NameCell{4, 12};
}

void NameEntryState::update(int64_t L, const SeqLens& lens) {
    const int64_t c = L - phase_from;
    switch (phase) {
    case Phase::kOpening:
        if (c >= std::max(lens.bg_in, lens.kb_in)) {
            phase = Phase::kKeyboard;
            phase_from = L;
            blink_from = L;
        }
        break;
    case Phase::kToQuestionKb:
        if (c >= lens.kb_to_q) {
            phase = Phase::kToQuestionAsk;
            phase_from = L;
        }
        break;
    case Phase::kToQuestionAsk:
        if (c >= lens.q_open) {
            phase = Phase::kQuestion;
            phase_from = L;
            blink_from = L;
        }
        break;
    case Phase::kToKeyboardAsk:
        if (c >= lens.q_close) {
            phase = Phase::kToKeyboardKb;
            phase_from = L;
        }
        break;
    case Phase::kToKeyboardKb:
        if (c >= lens.q_to_kb) {
            phase = Phase::kKeyboard;
            phase_from = L;
            blink_from = L;
        }
        break;
    default:
        break;
    }
}

NameEntryState::Event NameEntryState::tick(int64_t L, uint16_t edges) {
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    if (phase == Phase::kKeyboard) {
        if (pressed(pad::kStart)) {
            if (row != 5) blink_from = L;
            row = 5;
            col = 0;
            return Event::kNone;
        }
        if (pressed(pad::kLeft)) {
            if (row == 5) return Event::kBlocked;
            col = (col + 12) % 13;
            kept_col = col;
            blink_from = L;
            return Event::kMove;
        }
        if (pressed(pad::kRight)) {
            if (row == 5) return Event::kBlocked;
            col = (col + 1) % 13;
            kept_col = col;
            blink_from = L;
            return Event::kMove;
        }
        if (pressed(pad::kUp)) {
            if (row == 0) {
                row = 5;
                col = 0;
            } else if (row == 5) {
                row = 4;
                col = kept_col;
            } else {
                row = (row + 5) % 6;
                col = kept_col;
            }
            blink_from = L;
            return Event::kMove;
        }
        if (pressed(pad::kDown)) {
            if (row == 5) {
                row = 0;
                col = kept_col;
            } else if (row == 4) {
                row = 5;
                col = 0;
            } else {
                row = (row + 1) % 6;
                col = kept_col;
            }
            blink_from = L;
            return Event::kMove;
        }
        if (pressed(pad::kCross) || pressed(pad::kCircle)) {
            if (row == 5) {
                if (length == 0) {
                    for (int i = 0; i < 6; ++i) name[static_cast<size_t>(i)] = kDefaultName[i];
                    length = 6;
                }
                phase = Phase::kToQuestionKb;
                phase_from = L;
            } else if (row == 4 && col == 12) {
                if (length > 0) {
                    --length;
                    name[static_cast<size_t>(length)] = game::NameCell{4, 12};
                }
            } else if (length < kMaxLen) {
                name[static_cast<size_t>(length)] = game::NameCell{row, col};
                ++length;
            }
            return Event::kOk;
        }
        if (pressed(pad::kTriangle) || pressed(pad::kSquare)) {
            if (length > 0) {
                --length;
                name[static_cast<size_t>(length)] = game::NameCell{4, 12};
            } else {
                phase = Phase::kFadeCancel;
                leave_at = L;
            }
            return Event::kCancel;
        }
        return Event::kNone;
    }
    if (phase == Phase::kQuestion) {
        if (pressed(pad::kLeft) || pressed(pad::kRight)) {
            q_cursor ^= 1;
            blink_from = L;
            return Event::kMove;
        }
        if (pressed(pad::kTriangle) || pressed(pad::kSquare)) {
            if (q_cursor != 1) blink_from = L;
            q_cursor = 1;
            return Event::kCancel;
        }
        if (pressed(pad::kCross) || pressed(pad::kCircle)) {
            if (q_cursor == 0) {
                phase = Phase::kFadeYes;
                leave_at = L;
            } else {
                phase = Phase::kToKeyboardAsk;
                phase_from = L;
            }
            return Event::kOk;
        }
        return Event::kNone;
    }
    return Event::kNone;
}

bool NameEntryArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : {kTocBg, kTocKb, kTocQuestion}) {
        if (kit.pk_.count(id) != 0) continue;
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "NAME ENTRY package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

void NameEntryArt::fill_lengths(const home::HomeArt& kit, SeqLens& lens) {
    const auto seq_len = [&](int seq, int64_t fallback) {
        const auto it = kit.seqs_.find(seq);
        return it != kit.seqs_.end() ? static_cast<int64_t>(it->second.length) : fallback;
    };
    lens.bg_in = seq_len(kSeqBgIn, lens.bg_in);
    lens.kb_in = seq_len(kSeqKbIn, lens.kb_in);
    lens.kb_to_q = seq_len(kSeqKbToQ, lens.kb_to_q);
    lens.q_to_kb = seq_len(kSeqQToKb, lens.q_to_kb);
    lens.q_open = seq_len(kSeqQOpen, lens.q_open);
    lens.q_close = seq_len(kSeqQClose, lens.q_close);
}

void NameEntryArt::draw(const home::HomeArt& kit, int64_t L, const NameEntryState& v, const SeqLens& lens,
                        const GpuTexture& fb, std::vector<GsDraw>& out) {
    if (L < v.first) return;
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.fb = &fb;
    cx.out = &out;

    // 1. Background (19376): seq 0x5F.
    const int64_t entry_c = std::max<int64_t>(L - v.first, 0);
    kit.play_seq(cx, kTocBg, kSeqBgIn, entry_c, false);
    kit.walk(cx, kTocBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // 2. Keyboard (19377): seq 0x60 on entry, then 0x62 / 0x61 transitions.
    kit.play_seq(cx, kTocKb, kSeqKbIn, entry_c, false);
    if (v.phase == NameEntryState::Phase::kToQuestionKb) {
        kit.play_seq(cx, kTocKb, kSeqKbToQ, std::max<int64_t>(L - v.phase_from, 0), false);
    } else if (v.phase == NameEntryState::Phase::kToQuestionAsk || v.phase == NameEntryState::Phase::kQuestion ||
               v.phase == NameEntryState::Phase::kToKeyboardAsk || v.phase == NameEntryState::Phase::kFadeYes) {
        kit.play_seq(cx, kTocKb, kSeqKbToQ, lens.kb_to_q, false);  // question rest: 104 alpha 1, 105 alpha 0
    } else if (v.phase == NameEntryState::Phase::kToKeyboardKb) {
        kit.play_seq(cx, kTocKb, kSeqQToKb, std::max<int64_t>(L - v.phase_from, 0), false);
    }

    // Center the letters horizontally (40 apart, centered at x=320: shift right by 200 - 20 * length from default x=120).
    const double letter_x_shift = static_cast<double>(200 - 20 * v.length);
    cx.ov[{kTocKb, kPartBlurLetters}][kPropX] = kit.node_default(kTocKb, kPartBlurLetters, kPropX) + letter_x_shift;
    cx.ov[{kTocKb, kPartSharpLetters}][kPropX] = kit.node_default(kTocKb, kPartSharpLetters, kPropX) + letter_x_shift;

    const UiPackage& kb_pk = kit.pkg(kTocKb);
    for (int i = 0; i < kMaxLen; ++i) {
        const int sharp = child_part(kb_pk, kPartSharpLetters, i);
        const int blur = child_part(kb_pk, kPartBlurLetters, i);
        if (i < v.length) {
            const game::NameCell& cell = v.name[static_cast<size_t>(i)];
            const uint32_t frame = static_cast<uint32_t>(cell.row * 13 + cell.col);
            if (sharp >= 0) cx.frame_ov[{kTocKb, static_cast<uint32_t>(sharp)}] = frame;
            if (blur >= 0) cx.frame_ov[{kTocKb, static_cast<uint32_t>(blur)}] = frame + 0x40u;
        } else {
            if (sharp >= 0) cx.ov[{kTocKb, static_cast<uint32_t>(sharp)}][kPropAlpha] = 0.0;
            if (blur >= 0) cx.ov[{kTocKb, static_cast<uint32_t>(blur)}][kPropAlpha] = 0.0;
        }
    }

    // Underlines (part 106): loop seq 0x63, only child length-1 visible (none if 0 or 10, hidden in transitions / question).
    if (v.kb_hl_visible()) {
        kit.play_seq(cx, kTocKb, kSeqUnderlineBlink, std::max<int64_t>(L - v.phase_from, 0), true);
    } else {
        cx.ov[{kTocKb, kPartUnderlines}][kPropAlpha] = 0.0;
    }
    for (int i = 0; i < kMaxLen; ++i) {
        const int u = child_part(kb_pk, kPartUnderlines, i);
        if (u < 0) continue;
        const bool show_u = v.kb_hl_visible() && v.length > 0 && v.length < kMaxLen && i == v.length - 1;
        if (!show_u) cx.ov[{kTocKb, static_cast<uint32_t>(u)}][kPropAlpha] = 0.0;
    }

    // Highlight (part 109): children 0..65, blink seq 4.
    const double kb_bl = v.kb_hl_visible() ? blink_alpha(kit, kSeqBlink, L - v.blink_from) : 0.0;
    const int active_cell = v.cursor_index();
    for (int i = 0; i < 66; ++i) {
        const int h = child_part(kb_pk, kPartKbHighlight, i);
        if (h < 0) continue;
        cx.ov[{kTocKb, static_cast<uint32_t>(h)}][kPropAlpha] = (v.kb_hl_visible() && i == active_cell) ? kb_bl : 0.0;
    }

    kit.walk(cx, kTocKb, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // 3. Question (19378): drawn only in state 1 (and hidden at once on YES).
    if (v.draw_question()) {
        const bool closing = v.phase == NameEntryState::Phase::kToKeyboardAsk;
        const int64_t qc = std::max<int64_t>(L - v.phase_from, 0);
        kit.play_seq(cx, kTocQuestion, closing ? kSeqQClose : kSeqQOpen, v.phase == NameEntryState::Phase::kQuestion ? lens.q_open : qc, false);
        const UiPackage& q_pk = kit.pkg(kTocQuestion);
        const bool show_q_text = v.q_texts_visible();
        const double q_bl = show_q_text ? blink_alpha(kit, kSeqBlink, L - v.blink_from) : 0.0;
        for (int i = 0; i < 2; ++i) {
            const int qh = child_part(q_pk, kPartQHighlight, i);
            if (qh >= 0) {
                cx.ov[{kTocQuestion, static_cast<uint32_t>(qh)}][kPropAlpha] = (show_q_text && v.q_cursor == i) ? q_bl : 0.0;
            }
        }
        kit.walk(cx, kTocQuestion, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (show_q_text) {
            TestRunArt::Boxes boxes;
            TestRunArt::collect_boxes(kit, kTocQuestion, -1, 0.0, 0.0, boxes);
            draw_question_text(kit, cx, kTocQuestion, kPartQMsgText, boxes, kMsgQuestion);
            TestRunArt::text_at(kit, cx, kTocQuestion, boxes, kPartQYesText, kMsgYes, 2);
            TestRunArt::text_at(kit, cx, kTocQuestion, boxes, kPartQNoText, kMsgNo, 2);
        }
    }

    // Fade-in (20 labels on entry) or fade-out (40 labels on cancel / YES).
    if (v.leave_at >= 0 && L >= v.leave_at) {
        kit.emit_black(cx, modesel::sub_fade_alpha(L - v.leave_at));
    } else if (entry_c >= 0 && entry_c < kFadeInLen) {
        kit.emit_black(cx, static_cast<int>(128 * (kFadeInLen - entry_c) / kFadeInLen));
    }
}

bool NameEntryScene::load(Renderer& r, std::string& err) {
    if (!NameEntryArt::load(*kit_, *game_, err)) return false;
    NameEntryArt::fill_lengths(*kit_, lens_);
    if (!r.create_render_target(Renderer::kTargetW, Renderer::kTargetH, fb_, err)) return false;
    out_ = r.output_target();
    return true;
}

void NameEntryScene::unload(Renderer& r) {
    r.release_texture(fb_);
}

void NameEntryScene::start(int64_t first_label, bool advance_mode) {
    now_.open(first_label, advance_mode);
    log_of_ = {};
    log_of_.keep(first_label - 1, now_);
    if (log_) {
        log_info("name-entry: start (%s), first draw label %lld",
                 advance_mode ? "ADVANCE" : "NEW GAME", static_cast<long long>(first_label));
    }
}

void NameEntryScene::tick() {
    const int64_t L = static_cast<int64_t>(clock_) + modesel::kLabelOfTick;
    now_.update(L, lens_);
    const NameEntryState::Event e = now_.tick(L, pad().triggered);
    log_of_.keep(L, now_);
    if (e == NameEntryState::Event::kMove) audio::sound().cue(audio::kCueMove);
    else if (e == NameEntryState::Event::kBlocked) audio::sound().cue(audio::kCueBlocked);
    else if (e == NameEntryState::Event::kOk) audio::sound().cue(audio::kCueOk);
    else if (e == NameEntryState::Event::kCancel) audio::sound().cue(audio::kCueCancel);
}

void NameEntryScene::draw_gs(GsBatch& gs, uint64_t frame) {
    std::vector<GsDraw> list;
    GsDraw clear;
    clear.clear = true;
    clear.target = &fb_;
    list.push_back(clear);
    const int64_t L = static_cast<int64_t>(frame) - modesel::kDisplayLag + modesel::kLabelOfTick;
    NameEntryArt::draw(*kit_, L, log_of_.at(L), lens_, fb_, list);
    for (const GsDraw& d : list) emit_draw(d, gs);

    const float W = static_cast<float>(Renderer::kTargetW), H = static_cast<float>(Renderer::kTargetH);
    const GsVertex t1[3] = {{0, 0, 0, 0, 128, 128, 128, 128, 32}, {W, 0, 1, 0, 128, 128, 128, 128, 32},
                            {0, H, 0, 1, 128, 128, 128, 128, 32}};
    const GsVertex t2[3] = {{W, 0, 1, 0, 128, 128, 128, 128, 32}, {0, H, 0, 1, 128, 128, 128, 128, 32},
                            {W, H, 1, 1, 128, 128, 128, 128, 32}};
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t1);
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t2);
}

}  // namespace nameentry
