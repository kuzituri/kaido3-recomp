#pragma once
// SPONSOR INFO (screen 0x28, info_screens.md 7): the sponsors under contract, to look at. All labels as in garage_state.h.
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>

#include "vfs/file_source.h"
#include "formats/save_data.h"
#include "input/pad_state.h"

namespace garage {

class SponsorTable {
public:
    static constexpr int kCount = 40;
    bool load(const IFileSource& game, std::string& err);
    int money(int id) const { return money_[static_cast<size_t>(id)]; }   // of the contract, in units of 1,000 CP
    static bool contracted(const saveio::SaveData& s, int id) { return (s.u8(0xCE54 + static_cast<size_t>(id) / 8) >> (id % 8) & 1) != 0; }
    static int contracts(const saveio::SaveData& s) {
        int n = 0;
        for (int i = 0; i < kCount; ++i) n += contracted(s, i);
        return n;
    }
    // The n-th sponsor under contract, -1 = none.
    static int sponsor(const saveio::SaveData& s, int n) {
        for (int i = 0; i < kCount; ++i)
            if (contracted(s, i) && n-- == 0) return i;
        return -1;
    }

private:
    std::array<int, kCount> money_{};
};

struct SponsorInfo {
    enum class Event { kNone, kMove, kBlocked, kLeave };
    static constexpr int64_t kIn = 50;         // the entry animation
    static constexpr int64_t kLogos = 6, kNames = 11;   // a turn

    void open(int64_t first, int contracts) {
        *this = SponsorInfo{};
        total = contracts;
        from = first;
        arrows = first + kIn + 1;
    }
    bool open_at(int64_t L) const { return L > from + kIn; }
    bool turning(int64_t L, int64_t length) const { return turn >= 0 && L >= turn && L < turn + length; }
    int shown(int64_t L, int64_t length) const { return turning(L, length) ? before : cursor; }

    Event tick(int64_t L, uint16_t edges) {
        if (!open_at(L) || turning(L, kNames + 2)) return Event::kNone;
        if ((edges & pad::kTriangle) != 0) return Event::kLeave;
        if ((edges & pad::kCross) != 0) return Event::kBlocked;   // the original asks here whether to end the contract, which writes the save
        const int d = (edges & pad::kRight) != 0 ? 1 : (edges & pad::kLeft) != 0 ? -1 : 0;
        if (d == 0 || total < 2) return Event::kNone;
        // Around the ends only when there are three or more.
        if (total == 2 && (cursor + d < 0 || cursor + d >= total)) return Event::kBlocked;
        before = cursor;
        cursor = (cursor + d + total) % total;
        dir = d;
        turn = arrows = L;
        return Event::kMove;
    }

    int total = 0, cursor = 0, before = 0, dir = 0;
    int64_t from = 0, turn = -1, arrows = 0;
};

}  // namespace garage
