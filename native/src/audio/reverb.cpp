#include "audio/reverb.h"

#include <algorithm>

namespace audio {
namespace {

// Low-pass of the unit, 39 taps, sum 0x8000.
constexpr int32_t kFir[39] = {-1, 0, 2, 0, -10, 0, 35, 0, -103, 0, 266, 0, -616, 0, 1332, 0, -2960, 0, 10246, 16384,
                              10246, 0, -2960, 0, 1332, 0, -616, 0, 266, 0, -103, 0, 35, 0, -10, 0, 2, 0, -1};

// "Studio large": volumes (1.15 fixed) and distances in samples (the register values x 4).
constexpr int32_t kInput = -0x8000, kIir = 0x6F60, kWall = 0xA680 - 0x10000, kApf1 = 0x5680, kApf2 = 0x52C0;
constexpr int32_t kComb[4] = {0x4FA8, 0xBCE0 - 0x10000, 0x4510, 0xBEF0 - 0x10000};
constexpr int kApf1Size = 0x00E3 * 4, kApf2Size = 0x00A9 * 4;
struct Side {
    int same_dst, same_src, diff_dst, diff_src, comb[4], apf1, apf2;
};
constexpr Side kSide[2] = {
    {0x0DFB * 4, 0x0B59 * 4, 0x08D9 * 4, 0x031D * 4, {0x0D09 * 4, 0x0BD9 * 4, 0x07EC * 4, 0x06EF * 4}, 0x031C * 4, 0x0154 * 4},
    {0x0B58 * 4, 0x08DA * 4, 0x05E9 * 4, 0x05EA * 4, {0x0A3C * 4, 0x0973 * 4, 0x04B0 * 4, 0x03D2 * 4}, 0x0238 * 4, 0x00AA * 4}};

int32_t mul(int32_t a, int32_t b) { return static_cast<int32_t>((static_cast<int64_t>(a) * b) >> 15); }
int16_t sat(int32_t v) { return static_cast<int16_t>(std::clamp(v, -32768, 32767)); }

}  // namespace

void Reverb::clear() {
    std::fill(mem_.begin(), mem_.end(), int16_t{0});
    std::fill_n(&down_[0][0], 2 * kTaps, int16_t{0});
    std::fill_n(&up_[0][0], 2 * kTaps, int16_t{0});
}

void Reverb::put(int ofs, int32_t v) { mem_[static_cast<size_t>((pos_ + ofs + kSize) % kSize)] = sat(v); }

void Reverb::step(int32_t in_l, int32_t in_r, int32_t& out_l, int32_t& out_r) {
    down_[0][hist_] = sat(in_l);
    down_[1][hist_] = sat(in_r);
    const auto fir = [&](const int16_t* h) {
        int64_t s = 0;
        for (int i = 0; i < kTaps; ++i) s += static_cast<int64_t>(kFir[i]) * h[(hist_ + 1 + i) % kTaps];
        return s;
    };

    const int c = right_ ? 1 : 0;
    const Side& s = kSide[c];
    const int32_t in = mul(kInput, static_cast<int32_t>(fir(down_[c]) >> 15));
    const int32_t same_prev = at(s.same_dst - 1), diff_prev = at(s.diff_dst - 1);
    const int32_t same = mul(kIir, in + mul(kWall, at(s.same_src)) - same_prev) + same_prev;
    const int32_t diff = mul(kIir, in + mul(kWall, at(s.diff_src)) - diff_prev) + diff_prev;
    int32_t out = 0;
    for (int i = 0; i < 4; ++i) out += mul(kComb[i], at(s.comb[i]));
    const int32_t old1 = at(s.apf1 - kApf1Size), old2 = at(s.apf2 - kApf2Size);
    const int32_t new1 = out - mul(kApf1, old1);
    out = old1 + mul(kApf1, new1);
    const int32_t new2 = out - mul(kApf2, old2);
    out = old2 + mul(kApf2, new2);
    put(s.same_dst, same);
    put(s.diff_dst, diff);
    put(s.apf1, new1);
    put(s.apf2, new2);
    if (right_) pos_ = (pos_ + 1) % kSize;
    right_ = !right_;

    up_[c][hist_] = sat(out);
    up_[1 - c][hist_] = 0;
    out_l = sat(static_cast<int32_t>(fir(up_[0]) >> 14));
    out_r = sat(static_cast<int32_t>(fir(up_[1]) >> 14));
    hist_ = (hist_ + 1) % kTaps;
}

}  // namespace audio
