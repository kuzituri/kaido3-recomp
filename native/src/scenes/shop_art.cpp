#include "scenes/shop_art.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#include "formats/toc.h"
#include "scenes/info_text.h"
#include "scenes/test_run_art.h"

namespace shop {
namespace {

using garage::InfoText;
using garage::TestRunArt;
using garage::TextArg;

// Packages (mysterious_shop.md sections 1, 5, 6)
constexpr uint32_t kTocShopBg = 19582;   // instance 0x174: backdrop + art layers
constexpr uint32_t kTocShopUi = 19583;   // instance 0x175: title, icons, frames, texts
constexpr uint32_t kTocHeader = 19301;   // common header
constexpr uint32_t kTocHelp = 19241;     // common help bar
constexpr uint32_t kTocNotice = 19306;   // OK-only popup (instance 6)
constexpr uint32_t kTocAsk = 19307;      // YES/NO popup (instance 7)

// Sequences (mysterious_shop.md section 7)
constexpr int kSeqBlink = 0;
constexpr int kSeqBgIn = 0x212;
constexpr int kSeqBgLoop = 0x213;
constexpr int kSeqArtChange = 0x214;
constexpr int kSeqUiIn = 0x215;
constexpr int kSeqNoticeIn = 0x8;
constexpr int kSeqNoticeOut = 0x9;
constexpr int kSeqAskIn = 0xA;
constexpr int kSeqAskOut = 0xB;

// Node properties
constexpr int kPropAlpha = 15, kPropBank = 23;

// Help bar
constexpr int kHelpFont = 1, kHelpX = 24, kHelpY = 393;

// Atlas font cells for the price (same format as HomeArt::cp_text)
constexpr int kFontAtlas = 2;
constexpr uint32_t kCommaCell = 21, kCpCell = 33;
constexpr int kPriceBank = 4;
constexpr uint32_t kKindRight = 20;

// Messages (mysterious_shop.md sections 2, 5)
constexpr uint32_t kMsgDollName0 = 0xE74;   // FINE, CLOUDY, RAINY, STORMY
constexpr uint32_t kMsgDollWord = 0xE79;    // "DOLL"
constexpr uint32_t kMsgPair = 0x35F;        // "{arg} {arg}"
constexpr uint32_t kMsgBreak = 0x401;       // line break
constexpr uint32_t kMsgAsk = 0x3F4;         // buy confirmation
constexpr uint32_t kMsgBought = 0x3F5;      // bought notice
constexpr uint32_t kMsgNotEnough = 0x3F3;   // not enough CP
constexpr uint32_t kMsgYes = 0x2C7;
constexpr uint32_t kMsgNo = 0x2C8;
constexpr uint32_t kNoticeText = 17;
constexpr uint32_t kAskText = 35;

constexpr double kOwnedAlpha = 0.3;

// Art picture = 1 + k, k = 1, 0, 2, 3 for cursor 0..3 (FINE=2, CLOUDY=1, RAINY=3, STORMY=4).
uint32_t art_frame(int cursor) {
    static constexpr uint32_t kMap[kMaxDolls] = {2u, 1u, 3u, 4u};
    return kMap[std::clamp(cursor, 0, kMaxDolls - 1)];
}

InfoText::Glyphs concat(InfoText::Glyphs a, const InfoText::Glyphs& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

}  // namespace

bool ShopArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : {kTocShopBg, kTocShopUi, kTocNotice, kTocAsk}) {
        if (kit.pk_.count(id) != 0) continue;
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "SHOP package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

void ShopArt::fill_lengths(const home::HomeArt& kit, SeqLens& lens) {
    const auto seq_len = [&](int seq, int64_t fallback) {
        const auto it = kit.seqs_.find(seq);
        return it != kit.seqs_.end() ? static_cast<int64_t>(it->second.length) : fallback;
    };
    lens.bg_in = seq_len(kSeqBgIn, lens.bg_in);
    lens.bg_loop = seq_len(kSeqBgLoop, lens.bg_loop);
    lens.art_change = seq_len(kSeqArtChange, lens.art_change);
    lens.ui_in = seq_len(kSeqUiIn, lens.ui_in);
    lens.notice_in = seq_len(kSeqNoticeIn, lens.notice_in);
    lens.notice_out = seq_len(kSeqNoticeOut, lens.notice_out);
    lens.ask_in = seq_len(kSeqAskIn, lens.ask_in);
    lens.ask_out = seq_len(kSeqAskOut, lens.ask_out);
}

double ShopArt::blink(const home::HomeArt& kit, int seq, uint32_t obj, int64_t t) {
    const modesel::MotionSeq& sq = kit.seqs_.at(seq);
    return sq.value(obj, kPropAlpha, std::max<int64_t>(t, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
}

bool ShopArt::origin(const home::HomeArt& kit, uint32_t pkid, uint32_t part, int gid, double& x, double& y) {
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

void ShopArt::put_msg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid,
                      const std::vector<TextArg>& args, int bank, int alpha) {
    double x = 0.0, y = 0.0;
    origin(kit, pk, part, -1, x, y);
    InfoText::put(kit, cx, pk, part, x, y, InfoText::message(kit, mid, args, bank), InfoText::font_of(kit, pk, part), alpha);
}

void ShopArt::put_price(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, int32_t cp_k) {
    // Same thousands-separator + ",000" + CP ligature format as HomeArt::cp_text, right aligned.
    const std::string s = std::to_string(cp_k < 0 ? -cp_k : cp_k);
    std::string grouped;
    for (size_t i = 0; i < s.size(); ++i) {
        if (i > 0 && (s.size() - i) % 3 == 0) grouped += ',';
        grouped += s[i];
    }
    grouped += ",000";
    std::vector<std::pair<uint32_t, int>> cells;
    for (char ch : grouped) {
        cells.emplace_back(ch == ',' ? kCommaCell : static_cast<uint32_t>(1 + (ch - '0')), 0);
    }
    cells.emplace_back(kCpCell, kPriceBank);
    int total = 0;
    std::vector<int> advs;
    for (const auto& c : cells) {
        advs.push_back(kit.adv(c.first));
        total += advs.back();
    }
    double gx = 0.0, gy = 0.0;
    origin(kit, pk, part, -1, gx, gy);
    const home::HomeArt::Box b = kit.box(pk, part);
    const double pen0 = std::floor(gx + b.x + 0.5) + (b.kind == kKindRight ? b.w - total : 0);
    const double y = std::floor(gy + b.y + 0.5);
    double pen = pen0;
    for (size_t i = 0; i < cells.size(); ++i) {
        kit.emit_glyph(cx, kit.cell_texture(kFontAtlas, cells[i].first, cells[i].second), pen, y, 128);
        pen += advs[i];
    }
}

void ShopArt::question(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part,
                       const InfoText::Glyphs& text) {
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

void ShopArt::draw(const home::HomeArt& kit, int64_t L, const Shop& v, const SeqLens& lens,
                   const GpuTexture& fb, std::vector<GsDraw>& out) {
    if (L < v.first) return;
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.fb = &fb;
    cx.out = &out;

    const bool on_list = v.state == Shop::State::kList;
    const bool show_texts = v.entry_done(L, lens);
    const bool show_light = show_texts && on_list && v.leave_at < 0 && v.fade_out_at < 0;

    // 1. Package 19582 (backdrop + art layers p18 old, p19 new).
    const int64_t bg_c = v.replay_entry ? (L - v.entry_from) : lens.bg_in;
    kit.play_seq(cx, kTocShopBg, kSeqBgIn, bg_c, false, true);
    kit.play_seq(cx, kTocShopBg, kSeqBgLoop, L - v.entry_from, true, true);
    const bool art_moving = v.art_from >= 0 && (L - v.art_from) <= lens.art_change;
    cx.frame_ov[{kTocShopBg, 19u}] = art_frame(v.cursor);
    if (art_moving) {
        cx.frame_ov[{kTocShopBg, 18u}] = art_frame(v.prev_cursor);
        cx.ov[{kTocShopBg, 18u}][kPropAlpha] = 1.0;
        kit.play_seq(cx, kTocShopBg, kSeqArtChange, L - v.art_from, false);
    } else {
        cx.ov[{kTocShopBg, 18u}][kPropAlpha] = 0.0;
    }
    kit.walk(cx, kTocShopBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // 2. Package 19583 (title, bar, icons p2..p5, cursor highlight p6..p9, frames p10..p13, texts p14 / p17).
    const int64_t ui_c = v.replay_entry ? (L - v.entry_from) : lens.ui_in;
    kit.play_seq(cx, kTocShopUi, kSeqUiIn, ui_c, false, true);
    const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
    for (int i = 0; i < kMaxDolls; ++i) {
        const uint32_t u = static_cast<uint32_t>(i);
        if (i >= v.count) {
            cx.ov[{kTocShopUi, 2u + u}][kPropAlpha] = 0.0;
            cx.ov[{kTocShopUi, 10u + u}][kPropAlpha] = 0.0;
        } else if (v.is_owned(i)) {
            auto& node = cx.ov[{kTocShopUi, 2u + u}];
            const double cur = node.count(kPropAlpha) ? node[kPropAlpha] : kit.node_default(kTocShopUi, 2u + u, kPropAlpha);
            node[kPropAlpha] = cur * kOwnedAlpha;
        }
        cx.ov[{kTocShopUi, 6u + u}][kPropAlpha] = (show_light && i == v.cursor) ? bl : 0.0;
    }
    kit.walk(cx, kTocShopUi, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    if (show_texts) {
        const TextArg name = InfoText::message(kit, kMsgDollName0 + static_cast<uint32_t>(v.cursor));
        const TextArg word_doll = InfoText::message(kit, kMsgDollWord);
        put_msg(kit, cx, kTocShopUi, 14u, kMsgPair, {name, word_doll}, 0);
        put_price(kit, cx, kTocShopUi, 17u, Shop::price(v.cursor));
    }

    // 3. Header (19301) with current money.
    kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    kit.cp_text(cx);

    // 4. Help bar (19241).
    kit.help_panel(cx);
    cx.ov[{kTocHelp, 0}][kPropBank] = 2.0;
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    const uint32_t help = v.help_msg();
    if (help != 0 && help != 0x32Eu) {
        int pen = kHelpX;
        for (uint32_t code : kit.msg(help)) {
            kit.emit_glyph(cx, kit.cell_texture(kHelpFont, code, 0), pen, kHelpY, 128);
            pen += code < 130 ? 11 : 22;
        }
    }

    // 5. Popups drawn above everything.
    if (v.state == Shop::State::kAsk) {
        const bool closing = v.dlg_out >= 0;
        const int64_t c = L - (closing ? v.dlg_out : v.dlg_from);
        kit.play_seq(cx, kTocAsk, closing ? kSeqAskOut : kSeqAskIn, c, false);
        const bool texts = !closing && c >= lens.ask_in;
        const double ask_bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
        for (int i = 0; i < 2; ++i) {
            cx.ov[{kTocAsk, 8u + static_cast<uint32_t>(i)}][kPropAlpha] = (texts && v.ask == i) ? ask_bl : 0.0;
        }
        kit.walk(cx, kTocAsk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (texts) {
            TestRunArt::Boxes boxes;
            TestRunArt::collect_boxes(kit, kTocAsk, -1, 0.0, 0.0, boxes);
            TestRunArt::text_at(kit, cx, kTocAsk, boxes, 0, kMsgYes, 2);
            TestRunArt::text_at(kit, cx, kTocAsk, boxes, 1, kMsgNo, 2);
            const TextArg name = InfoText::message(kit, kMsgDollName0 + static_cast<uint32_t>(v.cursor));
            const TextArg word_doll = InfoText::message(kit, kMsgDollWord);
            const InfoText::Glyphs line = concat(concat(InfoText::message(kit, kMsgPair, {name, word_doll}),
                                                        InfoText::message(kit, kMsgBreak)),
                                                 InfoText::message(kit, kMsgAsk));
            question(kit, cx, kTocAsk, kAskText, line);
        }
    } else if (v.state == Shop::State::kBought || v.state == Shop::State::kNotEnough) {
        const bool closing = v.dlg_out >= 0;
        const int64_t c = L - (closing ? v.dlg_out : v.dlg_from);
        kit.play_seq(cx, kTocNotice, closing ? kSeqNoticeOut : kSeqNoticeIn, c, false);
        kit.walk(cx, kTocNotice, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (!closing && c >= lens.notice_in) {
            InfoText::Glyphs text;
            if (v.state == Shop::State::kBought) {
                const TextArg name = InfoText::message(kit, kMsgDollName0 + static_cast<uint32_t>(v.cursor));
                const TextArg word_doll = InfoText::message(kit, kMsgDollWord);
                text = concat(concat(InfoText::message(kit, kMsgPair, {name, word_doll}),
                                     InfoText::message(kit, kMsgBreak)),
                              InfoText::message(kit, kMsgBought));
            } else {
                text = InfoText::message(kit, kMsgNotEnough);
            }
            question(kit, cx, kTocNotice, kNoticeText, text);
        }
    }

    // 6. Fade overlays: 40 labels out (back to HOME or after "bought"), 20 labels in (entry and after "bought").
    if (v.leave_at >= 0) {
        const int64_t k = std::clamp<int64_t>(L - v.leave_at, 0, kFadeOut);
        kit.emit_black(cx, static_cast<int>(128 * k / kFadeOut));
    } else if (v.fade_out_at >= 0) {
        const int64_t k = std::clamp<int64_t>(L - v.fade_out_at, 0, kFadeOut);
        kit.emit_black(cx, static_cast<int>(128 * k / kFadeOut));
    } else if (v.fade_in_from >= 0) {
        const int64_t c = L - v.fade_in_from;
        if (c >= 0 && c < kFadeInLen) kit.emit_black(cx, static_cast<int>(128 * (kFadeInLen - c) / kFadeInLen));
    }
}

}  // namespace shop
