#include "scenes/event_popup.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "formats/toc.h"
#include "input/pad_state.h"
#include "scenes/info_text.h"

namespace evpopup {
namespace {

using garage::InfoText;
using garage::TextArg;

constexpr uint32_t kTocPopup = 19633;   // instance 0x57
constexpr int kSeqOpen = 0x2C2;
constexpr int kSeqClose = 0x2C3;
constexpr uint32_t kPartText = 18;      // 0x12: big font, centred lines
constexpr int kLineHeight = 22;

struct Entry {
    uint32_t base_msg;
    int pages;
};

// Table 0x3D8600 (base message id) and 0x3D8710 (page count) from day_night.md 4.6.
constexpr Entry kTable[12] = {
    {0xA02, 3},  // 0: welcome, buy a first car
    {0xA05, 4},  // 1: first car bought
    {0xA09, 3},  // 2: first night, PA rivals
    {0xA0C, 2},  // 3: night ends = 1 day, BBS/MAIL
    {0xA0E, 3},  // 4: course unlocked (page 1 arg: course name)
    {0xA11, 1},  // 5: SLASHER challenge (param 8/9/10 -> 0xA1A..0xA1C)
    {0xA12, 3},  // 6: SLASHER beaten, next licence
    {0xA15, 1},  // 7: stage clear bonus
    {0xA16, 1},  // 8: licence issued
    {0xA17, 1},  // 9: mysterious rival mail
    {0xA18, 1},  // 10: battle mail
    {0xA19, 1},  // 11: sponsor money received (arg: income)
};

int page_count(int index) {
    if (index < 0 || index >= 12) return 1;
    return kTable[index].pages;
}

uint32_t message_id(int index, int page, int param) {
    if (index < 0 || index >= 12) return 0xA02;
    if (index == 5 && param >= 8 && param <= 10) return static_cast<uint32_t>(0xA1A + (param - 8));
    return kTable[index].base_msg + static_cast<uint32_t>(page);
}

}  // namespace

bool EventPopupArt::origin(const home::HomeArt& kit, uint32_t pkid, uint32_t part, int gid, double& x, double& y) {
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

void EventPopupArt::draw_centred_big(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part,
                      const InfoText::Glyphs& text) {
    double x = 0.0, y = 0.0;
    origin(kit, pk, part, -1, x, y);
    const home::HomeArt::Box b = kit.box(pk, part);
    std::vector<InfoText::Glyphs> lines(1);
    for (uint32_t c : text) {
        if (c == InfoText::kBreak) lines.emplace_back();
        else lines.back().push_back(c);
    }
    y += (b.h - kLineHeight * static_cast<int>(lines.size())) / 2;
    for (const InfoText::Glyphs& line : lines) {
        InfoText::put(kit, cx, pk, part, x + std::floor((b.w - InfoText::width(kit, line, InfoText::kBig)) / 2.0), y,
                      line, InfoText::kBig);
        y += kLineHeight;
    }
}

void EventPopup::clear() {
    *this = EventPopup{};
}

void EventPopup::enqueue(int index, int param) {
    queue.push_back(PopupItem{index, param});
}

bool EventPopup::start(int64_t L) {
    if (showing || queue.empty()) return false;
    current = queue.front();
    queue.pop_front();
    page = 0;
    showing = true;
    open_from = L;
    close_from = -1;
    return true;
}

bool EventPopup::update(int64_t L, const SeqLens& lens) {
    if (!showing || close_from < 0 || L <= close_from + lens.out) return false;
    close_from = -1;
    if (page + 1 < page_count(current.index)) {
        ++page;
        open_from = L;
        return false;
    }
    if (!queue.empty()) {
        current = queue.front();
        queue.pop_front();
        page = 0;
        open_from = L;
        return false;
    }
    showing = false;
    open_from = -1;
    return true;
}

EventPopup::Event EventPopup::tick(int64_t L, uint16_t edges, const SeqLens& lens) {
    if (!texts_ready(L, lens)) return Event::kNone;
    if ((edges & (pad::kCross | pad::kCircle)) != 0) {
        close_from = L;
        return Event::kOk;
    }
    // CANCEL does nothing on event popups.
    return Event::kNone;
}

bool EventPopupArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    if (kit.pk_.count(kTocPopup) != 0) return true;
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    std::vector<uint8_t> data;
    if (!toc.read_entry(game, kTocPopup, data, err) || !kit.pk_[kTocPopup].parse(std::move(data), err)) {
        err = "EVENT POPUP package " + std::to_string(kTocPopup) + ": " + err;
        return false;
    }
    return true;
}

void EventPopupArt::fill_lengths(const home::HomeArt& kit, SeqLens& lens) {
    const auto seq_len = [&](int seq, int64_t fallback) {
        const auto it = kit.seqs_.find(seq);
        return it != kit.seqs_.end() ? static_cast<int64_t>(it->second.length) : fallback;
    };
    lens.in = seq_len(kSeqOpen, lens.in);
    lens.out = seq_len(kSeqClose, lens.out);
}

void EventPopupArt::draw(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const EventPopup& v,
                         const SeqLens& lens) {
    if (!v.showing) return;
    const bool closing = v.close_from >= 0;
    const int64_t c = std::max<int64_t>(L - (closing ? v.close_from : v.open_from), 0);
    kit.play_seq(cx, kTocPopup, closing ? kSeqClose : kSeqOpen, c, false);
    kit.walk(cx, kTocPopup, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (v.texts_ready(L, lens)) {
        const uint32_t mid = message_id(v.current.index, v.page, v.current.param);
        std::vector<TextArg> args;
        if (v.current.index == 11) {
            args.emplace_back(v.current.param);
        }
        draw_centred_big(kit, cx, kTocPopup, kPartText, InfoText::message(kit, mid, args));
    }
}

}  // namespace evpopup
