#include "scenes/theater_art.h"

#include <algorithm>

#include "formats/toc.h"
#include "scenes/info_text.h"

namespace theater {
namespace {

using garage::InfoText;

constexpr uint32_t kTocHelp = 19241, kTocBack = 19694, kTocMenu = 19695, kTocFilms = 19696, kTocSongs = 19697, kTocEffects = 19698;
constexpr int kSeqBlink = 0, kSeqArrows = 0x2B;
constexpr int kSeqBackIn = 0x340, kSeqBack = 0x341, kSeqMenuIn = 0x342, kSeqMenuTitle = 0x343, kSeqMenuOut = 0x344;
constexpr int kSeqFilmsIn = 0x345, kSeqFilmsTitle = 0x346, kSeqFilmsNext = 0x347, kSeqFilmsBack = 0x348, kSeqFilmsOut = 0x38B;
constexpr int kSeqListIn = 0x349, kSeqListOut = 0x34A, kSeqDown = 0x34B, kSeqUp = 0x34C, kSeqMark = 0x39D;
constexpr int kPropY = 3, kPropSy = 13, kPropAlpha = 15, kPropBank = 23;
constexpr int64_t kOver = 1000;   // the animation is over

// Parts of 19695 and 19696.
constexpr uint32_t kMenuHighlights = 7, kMenuLabel = 18;
constexpr uint32_t kFilmHighlights = 4, kFilmPictures = 10, kFilmLabel = 25, kFilmArrows = 27, kFilmFirstFrame = 2;
constexpr uint32_t kStripParts[] = {28, 29, 30};   // highlights, pictures, plates
constexpr double kStripX = 56.0, kStripY = 184.0, kStripRight = 584.0;
// Parts of 19697 and 19698.
constexpr uint32_t kArrowUp = 9, kArrowDown = 10, kThumb = 11, kNames = 16, kRowTexts = 34, kHighlights = 67;
constexpr uint32_t kMarks = 111, kArrows = 115, kTexts = 117, kLights = 118, kPlates = 119;
constexpr double kTextsX = 66.0, kTop = 96.0, kBottom = 344.0;
constexpr double kTrackY = 32.0, kTrackLen = 216.0, kThumbLen = 16.0;

constexpr uint32_t kMsgItem = 0xF3B, kMsgHelp = 0xF40, kMsgFilm = 0xF47, kMsgSong = 0xF70, kMsgEffect = 0xF6F, kMsgNumber = 0x3F1;
constexpr int kBlue = 4;
constexpr int kHelpX = 24, kHelpY = 393, kHelpFont = 1;

}  // namespace

bool TheaterArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : {kTocBack, kTocMenu, kTocFilms, kTocSongs, kTocEffects}) {
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "KAIDO THEATER package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

double TheaterArt::blink(const home::HomeArt& kit, int seq, uint32_t obj, int64_t t) {
    const modesel::MotionSeq& sq = kit.seqs_.at(seq);
    return sq.value(obj, kPropAlpha, std::max<int64_t>(t, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
}

void TheaterArt::draw(const home::HomeArt& kit, int64_t L, const Theater& v, const GpuTexture& fb, std::vector<GsDraw>& out) {
    const int64_t gone = v.leave >= 0 ? std::max<int64_t>(L - v.leave, 0) : 0;
    if (L < v.first || gone >= kFadeOut) return;
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.show = true;
    cx.fb = &fb;
    cx.out = &out;
    if (v.back_in) kit.play_seq(cx, kTocBack, kSeqBackIn, L - v.back_from + 1, false, true);
    kit.play_seq(cx, kTocBack, kSeqBack, L - v.back_from, true, true);
    kit.walk(cx, kTocBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (v.page == Theater::Page::kMenu) menu(kit, cx, v);
    else if (v.page == Theater::Page::kFilms) films(kit, cx, v);
    else list(kit, cx, v);
    cx.ov[{kTocHelp, 0}][kPropBank] = 2.0;   // SELECT / SHORT CUT MENU is off, as in GARAGE
    if (v.page == Theater::Page::kMenu) {
        kit.help_panel(cx);
        kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
        int pen = kHelpX;
        for (uint32_t code : kit.msg(kMsgHelp + static_cast<uint32_t>(v.item))) {
            kit.emit_glyph(cx, kit.cell_texture(kHelpFont, code, 0), pen, kHelpY, 128);
            pen += code < 130 ? 11 : 22;
        }
    } else {
        kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    }
    const int64_t c = L - v.first + 1;
    if (c < kFadeInLen - 1) kit.emit_black(cx, static_cast<int>(128 * (kFadeInLen - c) / kFadeInLen));
    if (gone > 0) kit.emit_black(cx, static_cast<int>(128 * gone / kFadeOut));
}

void TheaterArt::menu(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Theater& v) {
    const int64_t L = cx.L, in = L - v.page_from + 1;
    kit.play_seq(cx, kTocMenu, kSeqMenuIn, in, false, true);
    kit.play_seq(cx, kTocMenu, kSeqMenuTitle, in, false, true);
    if (v.page_out >= 0 && L > v.page_out) kit.play_seq(cx, kTocMenu, kSeqMenuOut, L - v.page_out - 1, false, true);
    const bool open = v.steady(L), marked = open && (v.leave < 0 || L <= v.leave);
    for (uint32_t i = 0; i < Theater::kItems; ++i)
        cx.ov[{kTocMenu, kMenuHighlights + i}][kPropAlpha] = marked && static_cast<int>(i) == v.item ? blink(kit, kSeqBlink, 0, L - v.item_blink) : 0.0;
    kit.walk(cx, kTocMenu, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (open) InfoText::put(kit, cx, kTocMenu, kMenuLabel, 0.0, 0.0, InfoText::message(kit, kMsgItem + static_cast<uint32_t>(v.item)), InfoText::font_of(kit, kTocMenu, kMenuLabel));
}

void TheaterArt::films(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Theater& v) {
    const int64_t L = cx.L, in = L - v.page_from + 1;
    const garage::ListView& l = v.films;
    const auto alpha = [&](uint32_t part, double a) { cx.ov[{kTocFilms, part}][kPropAlpha] = a; };
    kit.play_seq(cx, kTocFilms, kSeqFilmsIn, in, false, true);
    kit.play_seq(cx, kTocFilms, kSeqFilmsTitle, in, false, true);
    const int moving = l.scrolled(L);
    if (moving >= 0) kit.play_seq(cx, kTocFilms, l.dir > 0 ? kSeqFilmsNext : kSeqFilmsBack, moving, false, true);
    const int64_t out = v.page_out >= 0 ? v.page_out : v.leave;
    if (out >= 0 && L > out) kit.play_seq(cx, kTocFilms, kSeqFilmsOut, L - out - 1, false, true);
    const bool open = v.steady(L) && (out < 0 || L <= out);
    alpha(kFilmArrows, open ? blink(kit, kSeqArrows, 2, L - l.arrows) : 0.0);
    for (int i = 0; i < Theater::kFilmCells; ++i) alpha(kFilmHighlights + static_cast<uint32_t>(i), open && i == l.line ? blink(kit, kSeqBlink, 0, L - l.blink) : 0.0);
    for (int i = 0; i <= Theater::kFilmCells; ++i)
        cx.frame_ov[{kTocFilms, kFilmPictures + static_cast<uint32_t>(i)}] = static_cast<uint32_t>((l.entry(i, L) + Theater::kFilms) % Theater::kFilms) + kFilmFirstFrame;
    // The strip is seen through a window.
    for (size_t k = std::size(kStripParts); k-- > 0;) {
        const uint32_t part = kStripParts[k];
        const size_t from = cx.out->size();
        const auto value = [&](int prop) {
            const auto& node = cx.ov[{kTocFilms, part}];
            return node.count(prop) != 0 ? node.at(prop) : kit.node_default(kTocFilms, part, prop);
        };
        kit.walk(cx, kTocFilms, static_cast<int>(k) + 2, value(2), kStripY, 1.0, 1.0, value(kPropAlpha), true);
        if (part != kStripParts[0]) InfoText::cut(*cx.out, from, kStripX, kStripRight, true);
        alpha(part, 0.0);
    }
    kit.walk(cx, kTocFilms, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (open) InfoText::put(kit, cx, kTocFilms, kFilmLabel, 0.0, 0.0, InfoText::message(kit, kMsgFilm + static_cast<uint32_t>(l.cursor)), InfoText::font_of(kit, kTocFilms, kFilmLabel));
}

// SOUND TEST and S.E. TEST.
void TheaterArt::list(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Theater& v) {
    const int64_t L = cx.L;
    const bool songs = v.page == Theater::Page::kSongs;
    const uint32_t pk = songs ? kTocSongs : kTocEffects;
    const garage::ListView& l = v.list();
    const auto alpha = [&](uint32_t part, double a) { cx.ov[{pk, part}][kPropAlpha] = a; };
    const auto value = [&](uint32_t part, int prop) {
        const auto& node = cx.ov[{pk, part}];
        return node.count(prop) != 0 ? node.at(prop) : kit.node_default(pk, part, prop);
    };
    kit.play_seq(cx, pk, kSeqListIn, L - v.page_from + 1, false, true);
    if (v.page_out >= 0 && L > v.page_out) kit.play_seq(cx, pk, kSeqListOut, L - v.page_out - 1, false, true);
    const int moving = l.scrolled(L);
    if (moving >= 0) kit.play_seq(cx, pk, l.dir > 0 ? kSeqDown : kSeqUp, moving, false, true);
    const bool open = v.steady(L);
    const int top = l.first() - (moving >= 0 ? l.dir : 0);   // the marks follow when the list stands
    if (top <= 0) alpha(kArrowUp, 0.0);
    if (top + l.lines >= l.total) alpha(kArrowDown, 0.0);
    alpha(kArrows, open ? blink(kit, kSeqArrows, 2, L - l.arrows) : 0.0);
    for (int i = 0; i < l.lines; ++i) alpha(kHighlights + static_cast<uint32_t>(i), !open || i != l.line ? 0.0 : moving >= 0 ? 1.0 : blink(kit, kSeqBlink, 0, L - l.blink));
    for (uint32_t k = 0; k < 2; ++k) {
        cx.ov[{pk, kThumb + k}][kPropSy] = kTrackLen / kThumbLen * l.lines / l.total;
        cx.ov[{pk, kThumb + k}][kPropY] = kTrackY + kTrackLen / l.total * l.bar(L);
        if (L <= v.steady_from()) alpha(kThumb + k, 0.0);
    }
    for (int i = 0; i <= l.lines; ++i)
        if (v.playing < 0 || l.entry(i, L) != v.playing) alpha(static_cast<uint32_t>(i), 0.0);
    const auto group = [&](uint32_t part, int gid) {
        kit.walk(cx, pk, gid, value(part, 2), value(part, kPropY), 1.0, 1.0, value(part, kPropAlpha), true);
        alpha(part, 0.0);
    };
    const size_t from = cx.out->size();
    group(kPlates, 31);
    group(kLights, 21);
    if (open) {
        for (int i = 0; i <= l.lines; ++i) {
            const int n = l.entry(i, L);
            if (n < 0 || n >= l.total) continue;
            const uint32_t u = static_cast<uint32_t>(i), name = kNames + 2 * u;
            const double y = value(kTexts, kPropY) + value(kRowTexts + u, kPropY);
            const InfoText::Glyphs text = songs ? InfoText::message(kit, kMsgSong + static_cast<uint32_t>(n)) : InfoText::message(kit, kMsgEffect, {n + 1});
            InfoText::put(kit, cx, pk, name, kTextsX, y, text, InfoText::font_of(kit, pk, name));
            InfoText::put(kit, cx, pk, name + 1, kTextsX, y, InfoText::message(kit, kMsgNumber, {n + 1}, kBlue), InfoText::font_of(kit, pk, name + 1));
        }
    }
    InfoText::cut(*cx.out, from, kTop, kBottom);
    const double marks_y = value(kMarks, kPropY);
    alpha(kMarks, 0.0);
    kit.walk(cx, pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (open) kit.walk(cx, pk, 0, value(kMarks, 2), marks_y, 1.0, 1.0, blink(kit, kSeqMark, kMarks, L - v.mark_from), true);
}

}  // namespace theater
