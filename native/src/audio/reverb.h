#pragma once
// The effect unit of the PS2 sound chip with its "studio large" setting, which the game uses. It runs at 24 kHz, one side per
// 48 kHz sample, behind a low-pass filter on the way in and out. See native/docs/sound.md.
#include <cstddef>
#include <cstdint>
#include <vector>

namespace audio {

class Reverb {
public:
    Reverb() : mem_(kSize) {}
    void clear();
    // Takes one stereo sample of the voices' effect output, returns that of the unit (before the effect volume).
    void step(int32_t in_l, int32_t in_r, int32_t& out_l, int32_t& out_r);

private:
    static constexpr int kSize = 0x37F0;   // work area in samples
    static constexpr int kTaps = 39;

    int32_t at(int ofs) const { return mem_[static_cast<size_t>((pos_ + ofs + kSize) % kSize)]; }
    void put(int ofs, int32_t v);

    std::vector<int16_t> mem_;
    int pos_ = 0;
    bool right_ = false;
    int hist_ = 0;
    int16_t down_[2][kTaps] = {};
    int16_t up_[2][kTaps] = {};
};

}  // namespace audio
