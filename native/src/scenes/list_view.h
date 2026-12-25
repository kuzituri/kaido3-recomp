#pragma once
// The scrolling list of the information screens (FUN_00220730 / 00220E50 / 00220910, info_screens.md 4): the cursor moves in the
// window, and the list scrolls by one line when it stands on the first or the last line of it. All times are labels.
#include <algorithm>
#include <cstdint>

namespace garage {

struct ListView {
    int scroll_len = 6;             // labels
    bool cyclic = false;            // the last entry is followed by the first; entry() may then be outside of the list
    int total = 0, lines = 0;
    int cursor = 0, line = 0;       // the entry, and its line in the window
    int64_t blink = 0;              // start of the blinking of the highlight
    int64_t arrows = 0;             // start of the blinking of the arrows
    int64_t scroll = -1;            // start of the last scroll
    int dir = 0;                    // +1 = down

    void open(int n, int window, int64_t L) {
        total = n;
        lines = window;
        blink = arrows = L;
        scroll = -1;
        // The window as it was left, with the cursor in it.
        if (cyclic) return;
        const int last_top = std::max(total - lines, 0);   // a list shorter than the window stands at its top
        if (last_top < cursor - line) line = cursor - last_top;
        else if (cursor < line) line = cursor;
    }
    int first() const { return cursor - line; }
    // Up or down by one entry. false = at the end of the list.
    bool step(int d, int64_t L) {
        if (!cyclic && (cursor + d < 0 || cursor + d >= total)) return false;
        arrows = L;
        cursor = (cursor + d + total) % total;
        if (total > lines && line == (d > 0 ? lines - 1 : 0)) {
            scroll = L;
            dir = d;
        } else {
            line += d;
            blink = L;
        }
        return true;
    }
    // A page up or down. false = nowhere to go.
    bool page(int d, int64_t L) {
        const int from = cursor, top = first(), bottom = top + lines - 1;
        if (d > 0) {
            if (top + lines >= total) {
                cursor = total - 1;
                line = std::min(lines, total) - 1;
            } else {
                cursor = bottom + lines < total ? cursor + lines : total - lines + line;
            }
        } else {
            if (bottom - lines < 0) cursor = line = 0;
            else cursor = top - lines < 0 ? line : cursor - lines;
        }
        blink = L;
        scroll = -1;
        if (cursor != from) arrows = L;
        return cursor != from;
    }
    // Ticks since the start of the scroll, -1 = the list stands.
    int scrolled(int64_t L) const { return scroll >= 0 && L >= scroll && L < scroll + scroll_len ? static_cast<int>(L - scroll) : -1; }
    // The entry of line `i` at label L; one line more than the window while the list moves.
    int entry(int i, int64_t L) const {
        const int t = scrolled(L);
        if (t < 0) return first() + i;
        return dir > 0 ? first() - 1 + i : i == lines ? first() : first() + 1 + i;
    }
    // First entry as the scroll bar shows it.
    double bar(int64_t L) const {
        const int t = scrolled(L);
        return t < 0 ? first() : first() - dir * (1.0 - static_cast<double>(t) / scroll_len);
    }
};

}  // namespace garage
