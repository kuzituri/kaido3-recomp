#include "scenes/plate_art.h"

#include <algorithm>
#include <cmath>

#include "formats/toc.h"
#include "scenes/info_text.h"

namespace plateedit {
namespace {

using garage::InfoText;

// Shared packages
constexpr uint32_t kTocHeader = 19301;
constexpr uint32_t kTocHelp = 19241;

// NUMBER PLATE packages (number_plate.md 1 & 5)
constexpr uint32_t kTocBg = 19518;       // 0x125 background
constexpr uint32_t kTocPlates = 19519;   // 0x126 plates + arrows
constexpr uint32_t kTocBar = 19520;      // 0x127 state 0/1 bar
constexpr uint32_t kTocKb = 19521;       // 0x128 keyboard
constexpr uint32_t kTocFlash = 19522;    // 0x129 flash choice
constexpr uint32_t kTocPopup = 19523;    // 0x12A YES/NO confirm popup

// Sequences
constexpr int kSeqBlink = 0;
constexpr int kSeqBgIn = 0x1A0, kSeqBgOut = 0x1A1, kSeqBgUp = 0x1A2, kSeqBgLoop = 0x1A5, kSeqBgDown = 0x1A3;
constexpr int kSeqPlIn = 0x1A6, kSeqPlOut = 0x1A8, kSeqPlS1In = 0x1A7, kSeqPlS1Out = 0x2AC;
constexpr int kSeqPlNext = 0x1A9, kSeqPlPrev = 0x1AA, kSeqPl0to2 = 0x2AA, kSeqPl2to0 = 0x2AB, kSeqPl2to1 = 0x2AD, kSeqPl1to2 = 0x2AE;
constexpr int kSeqPlBlink = 0x2B;
constexpr int kSeqS0In = 0x1AB, kSeqS0Out = 0x1AC;
constexpr int kSeqKb1to2 = 0x1AD, kSeqKb2to1 = 0x1AE, kSeqKbIn = 0x1AF, kSeqKbOut = 0x1B0, kSeqKb0to2 = 0x2C9, kSeqKb2to0 = 0x2CA;
constexpr int kSeqFlIn = 0x1B1, kSeqFlOut = 0x1B2;
constexpr int kSeqPopIn = 0x2A8, kSeqPopOut = 0x2A9;
constexpr int kSeqCaret = 0x377;

// Node properties
constexpr int kPropAlpha = 15, kPropBank = 23;

// Help bar
// The plate row is cut to these columns.
constexpr double kRowLeft = 48.0, kRowRight = 604.0;

// Help bar
constexpr int kHelpFont = 1, kHelpX = 24, kHelpY = 393;

// Messages
constexpr uint32_t kMsgFlash = 0xDDB, kMsgNoFlash = 0xDDC;
constexpr uint32_t kMsgQuestion = 0xDD8, kMsgYes = 0x2C7, kMsgNo = 0x2C8;

// FUN_00349150 (table 0x3DE6B0): plate picture index for type 0..17.
uint32_t plate_pic(int type) {
    static constexpr uint32_t kLow[7] = {0, 5, 4, 6, 7, 6, 7};
    if (type >= 1 && type <= 6) return kLow[type];
    if (type >= 7 && type <= 17) return static_cast<uint32_t>(type + 1);
    return 0;
}

// FUN_003490C0 (table 0x3DE660): CLUT bank for type 0..17.
int plate_bank(int type) {
    static constexpr int kBank[18] = {0, 3, 0, 1, 2, 1, 2, 2, 2, 0, 0, 0, 2, 2, 2, 0, 0, 2};
    return (type >= 0 && type < 18) ? kBank[type] : 0;
}

// FUN_00347E70: sprite picture index for a glyph code.
uint32_t glyph_pic(uint8_t g) {
    if (g < 10) return g;
    if (g >= 12 && g <= 37) return static_cast<uint32_t>(g - 2);
    if (g >= 48) return static_cast<uint32_t>(g - 12);
    return 48u;
}

// Cuts the upright quads added since `from` to the columns of the plate row (the arrows lie outside of it and stay).
void cut_columns(std::vector<GsDraw>& out, size_t from) {
    constexpr double lo = kRowLeft * 16.0, hi = kRowRight * 16.0;
    constexpr int32_t kRowBottom = 240 * 16;
    for (size_t i = from; i < out.size();) {
        GsDraw& d = out[i];
        const size_t n = d.verts.size();
        if (n == 0) { ++i; continue; }
        size_t a = 0, b = 0, top = 0;
        for (size_t k = 1; k < n; ++k) {
            if (d.verts[k].x < d.verts[a].x) a = k;
            if (d.verts[k].x > d.verts[b].x) b = k;
            if (d.verts[k].y < d.verts[top].y) top = k;
        }
        const double x0 = d.verts[a].x - d.ofx, x1 = d.verts[b].x - d.ofx, u0 = d.verts[a].u, u1 = d.verts[b].u;
        if (d.verts[top].y - d.ofy >= kRowBottom || (x0 >= lo && x1 <= hi)) { ++i; continue; }
        if (x1 <= lo || x0 >= hi) { out.erase(out.begin() + static_cast<std::ptrdiff_t>(i)); continue; }
        for (GsVtx& v : d.verts) {
            const double x = v.x - d.ofx, c = std::clamp(x, lo, hi);
            if (c == x) continue;
            v.x = static_cast<int32_t>(c) + d.ofx;
            v.u = static_cast<int32_t>(std::lround(u0 + (u1 - u0) * (c - x0) / (x1 - x0)));
        }
        ++i;
    }
}

}  // namespace

bool PlateArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : {kTocBg, kTocPlates, kTocBar, kTocKb, kTocFlash, kTocPopup}) {
        if (kit.pk_.count(id) != 0) continue;
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "NUMBER PLATE package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

void PlateArt::fill_lengths(const home::HomeArt& kit, SeqLens& l) {
    const auto sl = [&](int seq, int64_t fb) {
        const auto it = kit.seqs_.find(seq);
        return it != kit.seqs_.end() ? static_cast<int64_t>(it->second.length) : fb;
    };
    l.bg_in = sl(kSeqBgIn, l.bg_in);
    l.bg_out = sl(kSeqBgOut, l.bg_out);
    l.bg_up = sl(kSeqBgUp, l.bg_up);
    l.bg_loop = sl(kSeqBgLoop, l.bg_loop);
    l.bg_down = sl(kSeqBgDown, l.bg_down);
    l.pl_in = sl(kSeqPlIn, l.pl_in);
    l.pl_out = sl(kSeqPlOut, l.pl_out);
    l.pl_s1_in = sl(kSeqPlS1In, l.pl_s1_in);
    l.pl_s1_out = sl(kSeqPlS1Out, l.pl_s1_out);
    l.pl_prev = sl(kSeqPlPrev, l.pl_prev);
    l.pl_next = sl(kSeqPlNext, l.pl_next);
    l.pl_0to2 = sl(kSeqPl0to2, l.pl_0to2);
    l.pl_2to0 = sl(kSeqPl2to0, l.pl_2to0);
    l.pl_2to1 = sl(kSeqPl2to1, l.pl_2to1);
    l.pl_1to2 = sl(kSeqPl1to2, l.pl_1to2);
    l.pl_blink = sl(kSeqPlBlink, l.pl_blink);
    l.s0_in = sl(kSeqS0In, l.s0_in);
    l.s0_out = sl(kSeqS0Out, l.s0_out);
    l.kb_1to2 = sl(kSeqKb1to2, l.kb_1to2);
    l.kb_2to1 = sl(kSeqKb2to1, l.kb_2to1);
    l.kb_in = sl(kSeqKbIn, l.kb_in);
    l.kb_out = sl(kSeqKbOut, l.kb_out);
    l.kb_0to2 = sl(kSeqKb0to2, l.kb_0to2);
    l.kb_2to0 = sl(kSeqKb2to0, l.kb_2to0);
    l.fl_in = sl(kSeqFlIn, l.fl_in);
    l.fl_out = sl(kSeqFlOut, l.fl_out);
    l.pop_in = sl(kSeqPopIn, l.pop_in);
    l.pop_out = sl(kSeqPopOut, l.pop_out);
    l.caret = sl(kSeqCaret, l.caret);
}

double PlateArt::blink(const home::HomeArt& kit, int seq, uint32_t obj, int64_t t) {
    const modesel::MotionSeq& sq = kit.seqs_.at(seq);
    return sq.value(obj, kPropAlpha, std::max<int64_t>(t, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
}

bool PlateArt::origin(const home::HomeArt& kit, uint32_t pkid, uint32_t part, int gid, double& x, double& y) {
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

const UiComp* PlateArt::children(const home::HomeArt& kit, uint32_t pkid, uint32_t part_no) {
    const UiPackage& pk = kit.pkg(pkid);
    int type = 0;
    uint32_t idx = 0;
    pk.part(part_no, type, idx);
    return type == 1 ? pk.comp_of(static_cast<int>(pk.groups[idx].id)) : nullptr;
}

void PlateArt::light_children(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, uint32_t part_no, int active_idx, double a) {
    const UiComp* row = children(kit, pkid, part_no);
    if (row == nullptr) return;
    for (uint32_t i = 0; i < row->n; ++i) {
        cx.ov[{pkid, row->first + i}][kPropAlpha] = static_cast<int>(i) == active_idx ? a : 0.0;
    }
}

void PlateArt::put_msg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid, int bank, int alpha) {
    double x = 0.0, y = 0.0;
    origin(kit, pk, part, -1, x, y);
    InfoText::put(kit, cx, pk, part, x, y, InfoText::message(kit, mid, {}, bank), InfoText::font_of(kit, pk, part), alpha);
}

void PlateArt::question(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid) {
    constexpr int kLine = 22;
    double x = 0.0, y = 0.0;
    origin(kit, pk, part, -1, x, y);
    const home::HomeArt::Box b = kit.box(pk, part);
    std::vector<InfoText::Glyphs> lines(1);
    for (uint32_t c : InfoText::message(kit, mid)) {
        if (c == InfoText::kBreak) lines.emplace_back();
        else lines.back().push_back(c);
    }
    y += (b.h - kLine * static_cast<int>(lines.size())) / 2;
    for (const InfoText::Glyphs& line : lines) {
        InfoText::put(kit, cx, pk, part, x + std::floor((b.w - InfoText::width(kit, line, InfoText::kBig)) / 2.0), y, line, InfoText::kBig);
        y += kLine;
    }
}

void PlateArt::draw(const home::HomeArt& kit, int64_t L, const PlateEdit& v, const SeqLens& lens,
                    const GpuTexture& fb, std::vector<GsDraw>& out) {
    const int64_t gone = v.leave >= 0 ? std::max<int64_t>(L - v.leave, 0) : 0;
    if (L < v.first || gone >= kFadeOut) return;

    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.fb = &fb;
    cx.out = &out;

    const bool exiting_st = v.out_from >= 0;
    const int64_t bt = L - v.first;
    const int64_t in_t = exiting_st ? 10000 : (L - v.in_from);
    const int64_t out_t = exiting_st ? (L - v.out_from) : 0;
    const bool is_steady = v.steady(L, lens);
    const bool is_first = v.prev_state < 0;

    // 1. 19518 background
    kit.play_seq(cx, kTocBg, kSeqBgIn, bt, false, true);
    kit.play_seq(cx, kTocBg, kSeqBgLoop, bt, true, true);
    if (v.state == 2 || v.state == 3) {
        kit.play_seq(cx, kTocBg, kSeqBgUp, lens.bg_up, false, true);
    } else if (v.prev_state == 2) {
        kit.play_seq(cx, kTocBg, kSeqBgUp, v.state == 0 ? in_t : lens.bg_up, false, true);
    } else if (v.prev_state == 1 && v.state == 0) {
        kit.play_seq(cx, kTocBg, kSeqBgUp, in_t, false, true);
    }
    kit.walk(cx, kTocBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // 2. 19519 plates + arrows
    if (v.state == 0) {
        kit.play_seq(cx, kTocPlates, kSeqPlIn, in_t, false, true);
        if (exiting_st && (v.next_state == 1 || v.next_state == 2)) kit.play_seq(cx, kTocPlates, kSeqPlOut, out_t, false, true);
    } else if (v.state == 1) {
        if (is_first || v.prev_state == 0) kit.play_seq(cx, kTocPlates, kSeqPlS1In, in_t, false, true);
        else kit.play_seq(cx, kTocPlates, kSeqPl2to1, in_t, false, true);
        if (exiting_st && v.next_state == 0) kit.play_seq(cx, kTocPlates, kSeqPlS1Out, out_t, false, true);
        if (exiting_st && v.next_state == 2) kit.play_seq(cx, kTocPlates, kSeqPl1to2, out_t, false, true);
    } else {
        if (v.state == 2 && v.prev_state == 1) kit.play_seq(cx, kTocPlates, kSeqPl1to2, lens.pl_1to2, false, true);
        else if (v.state == 2 && v.prev_state != 3) kit.play_seq(cx, kTocPlates, kSeqPl0to2, in_t, false, true);
        else kit.play_seq(cx, kTocPlates, kSeqPl0to2, lens.pl_0to2, false, true);
        if (exiting_st && v.next_state == 0) kit.play_seq(cx, kTocPlates, kSeqPl2to0, out_t, false, true);
    }

    const bool moving = v.state == 0 && v.carousel_moving(L, lens);
    if (moving) {
        kit.play_seq(cx, kTocPlates, v.move_dir > 0 ? kSeqPlNext : kSeqPlPrev, L - v.move_from, false, true);
    }

    // Set plate pictures (3,5,7,9) and overlays (2,4,6,8).
    const auto set_slot = [&](uint32_t pl_obj, uint32_t ov_obj, int type, bool show_overlay, bool visible = true) {
        if (!visible) {
            cx.ov[{kTocPlates, pl_obj}][kPropAlpha] = 0.0;
            cx.ov[{kTocPlates, ov_obj}][kPropAlpha] = 0.0;
            return;
        }
        cx.frame_ov[{kTocPlates, pl_obj}] = plate_pic(type);
        cx.frame_ov[{kTocPlates, ov_obj}] = 1u;
        cx.ov[{kTocPlates, ov_obj}][kPropBank] = static_cast<double>(plate_bank(type));
        if (!show_overlay) cx.ov[{kTocPlates, ov_obj}][kPropAlpha] = 0.0;
    };

    if (v.state == 0) {
        const int base = moving ? v.move_from_type : v.type_cursor;
        set_slot(3u, 2u, v.step_type(base, -1), true, v.allowed_count() > 1);
        set_slot(5u, 4u, base, true, true);
        set_slot(7u, 6u, v.step_type(base, +1), true, v.allowed_count() > 1);
        if (moving) set_slot(9u, 8u, v.step_type(base, v.move_dir > 0 ? 2 : -2), true, true);
        else set_slot(9u, 8u, base, false, false);
    } else {
        set_slot(3u, 2u, v.type_cursor, false, false);
        set_slot(5u, 4u, v.type_cursor, v.state == 1, true);
        set_slot(7u, 6u, v.type_cursor, false, false);
        set_slot(9u, 8u, v.type_cursor, false, false);
    }

    // Arrows blink (object 0xE) in state 0 once it is entered (also while the plates move) when more than 1 type is selectable.
    const bool show_arrows = v.state == 0 && !exiting_st && v.leave < 0 && (is_first || in_t >= v.in_len(v.prev_state, v.state, false, lens)) && v.allowed_count() > 1;
    if (show_arrows) {
        // The keys of the sequence name object 2; the game plays them on the arrows.
        cx.ov[{kTocPlates, 0xEu}][kPropAlpha] = blink(kit, kSeqPlBlink, 2u, L - v.arrow_from);
    } else {
        cx.ov[{kTocPlates, 0xEu}][kPropAlpha] = 0.0;
    }
    const size_t row_from = out.size();
    kit.walk(cx, kTocPlates, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    cut_columns(out, row_from);

    // 3. State-specific package: 19520 (bar), 19522 (flash), 19521 (keyboard)
    if (v.state == 0 || v.state == 1) {
        kit.play_seq(cx, kTocBar, kSeqS0In, (v.state == 1 && v.prev_state == 0) ? lens.s0_in : in_t, false, true);
        if (exiting_st && v.next_state == 2) kit.play_seq(cx, kTocBar, kSeqS0Out, out_t, false, true);
        kit.walk(cx, kTocBar, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    }

    if (v.state == 1) {
        kit.play_seq(cx, kTocFlash, kSeqFlIn, in_t, false, true);
        if (exiting_st) kit.play_seq(cx, kTocFlash, kSeqFlOut, out_t, false, true);
        const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
        light_children(kit, cx, kTocFlash, 6u, (is_steady && !exiting_st) ? v.flash_choice : -1, bl);
        kit.walk(cx, kTocFlash, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (is_steady && !exiting_st) {
            put_msg(kit, cx, kTocFlash, 5u, kMsgFlash);
            put_msg(kit, cx, kTocFlash, 4u, kMsgNoFlash);
        }
    }

    if (v.state == 2 || v.state == 3) {
        if (v.state == 2 && v.prev_state != 3) {
            if (is_first || v.prev_state == 0) kit.play_seq(cx, kTocKb, kSeqKb0to2, in_t, false, true);
            else kit.play_seq(cx, kTocKb, kSeqKb1to2, in_t, false, true);
            kit.play_seq(cx, kTocKb, kSeqKbIn, in_t, false, true);
        } else {
            kit.play_seq(cx, kTocKb, kSeqKbIn, lens.kb_in, false, true);
        }
        if (exiting_st && v.next_state == 0) {
            kit.play_seq(cx, kTocKb, kSeqKb2to0, out_t, false, true);
            kit.play_seq(cx, kTocKb, kSeqKbOut, out_t, false, true);
        } else if (exiting_st && v.next_state == 1) {
            kit.play_seq(cx, kTocKb, kSeqKb2to1, out_t, false, true);
            kit.play_seq(cx, kTocKb, kSeqKbOut, out_t, false, true);
        }

        // Character sprites (object 0x4A, children)
        const UiComp* ch = children(kit, kTocKb, 74u);
        const int bank = plate_bank(v.type_cursor);
        if (ch != nullptr) {
            for (int i = 0; i < kChars && static_cast<uint32_t>(i) < ch->n; ++i) {
                const uint32_t part = ch->first + static_cast<uint32_t>(i);
                cx.frame_ov[{kTocKb, part}] = glyph_pic(v.glyphs[static_cast<size_t>(i)]);
                cx.ov[{kTocKb, part}][kPropBank] = static_cast<double>(bank);
            }
        }

        // Caret (object 0x49) and key light (object 0x47): hidden in state 3
        const bool show_kb_ui = v.state == 2 && is_steady && !exiting_st;
        const UiComp* carets = children(kit, kTocKb, 73u);
        if (carets != nullptr) {
            const double cbl = blink(kit, kSeqCaret, 58u, L - v.caret_from);
            for (uint32_t i = 0; i < carets->n; ++i) {
                cx.ov[{kTocKb, carets->first + i}][kPropAlpha] = (show_kb_ui && static_cast<int>(i) == v.pos) ? cbl : 0.0;
            }
        }
        const int key_idx = v.kb_row == 4 ? 0x32 : (v.kb_col + 13 * v.kb_row);
        light_children(kit, cx, kTocKb, 0x47u, show_kb_ui ? key_idx : -1, blink(kit, kSeqBlink, 0, L - v.blink_from));

        kit.walk(cx, kTocKb, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    }

    // 4. Popup 19523 (on top of all except header and help bar)
    if (v.state == 3) {
        const bool closing = exiting_st;
        const int64_t c = closing ? out_t : in_t;
        kit.play_seq(cx, kTocPopup, closing ? kSeqPopOut : kSeqPopIn, c, false, true);
        const bool texts = !closing && in_t >= lens.pop_in;   // they stay while the screen fades
        const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
        for (int i = 0; i < 2; ++i) {
            cx.ov[{kTocPopup, 6u + static_cast<uint32_t>(i)}][kPropAlpha] = (is_steady && v.ask == i) ? bl : 0.0;
        }
        kit.walk(cx, kTocPopup, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (texts) {
            question(kit, cx, kTocPopup, 33u, kMsgQuestion);
            put_msg(kit, cx, kTocPopup, 34u, kMsgYes);
            put_msg(kit, cx, kTocPopup, 35u, kMsgNo);
        }
    }

    // 5. Header (19301) and help bar (19241)
    kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    kit.cp_text(cx);
    cx.ov[{kTocHelp, 0}][kPropBank] = 2.0;
    if (v.from_dealer && v.state == 0) cx.ov[{kTocHelp, 2}][kPropBank] = 2.0;  // a dealer has no way back: CANCEL greyed
    kit.help_panel(cx);
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);

    const uint32_t help = v.help_msg();
    if (help != 0) {
        int pen = kHelpX;
        for (uint32_t code : kit.msg(help)) {
            kit.emit_glyph(cx, kit.cell_texture(kHelpFont, code, 0), pen, kHelpY, 128);
            pen += code < 130 ? 11 : 22;
        }
    }

    // 6. Screen fades (20 in, 40 out)
    if (L - v.first < kFadeInLen) kit.emit_black(cx, static_cast<int>(128 * (kFadeInLen - (L - v.first)) / kFadeInLen));
    if (gone > 0) kit.emit_black(cx, static_cast<int>(128 * gone / kFadeOut));
}

}  // namespace plateedit
