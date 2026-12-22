#include "audio/spu_voice.h"

#include <algorithm>
#include <cstdint>
#include <iterator>

namespace audio {
namespace {

constexpr int16_t kGauss[512] = {
#include "audio/gauss_table.inc"
};

constexpr int32_t kFilter0[5] = {0, 60, 115, 98, 122};
constexpr int32_t kFilter1[5] = {0, 0, -52, -55, -60};

constexpr int32_t kEnvMax = 0x7FFF;
constexpr int32_t kEnvExpThreshold = 0x6000;
constexpr uint32_t kMaxPitch = 0x3FFFu;
constexpr uint32_t kFracOne = 0x1000u;

int16_t decode_nibble(uint32_t nibble, int shift, int32_t f0, int32_t f1, int32_t& h1, int32_t& h2) {
    const int16_t raw = static_cast<int16_t>(static_cast<uint16_t>(nibble << 12));
    int32_t sample = static_cast<int32_t>(raw) >> shift;
    sample += (h1 * f0 + h2 * f1 + 32) >> 6;
    sample = std::clamp<int32_t>(sample, -32768, 32767);
    h2 = h1;
    h1 = sample;
    return static_cast<int16_t>(sample);
}

}  // namespace

void adpcm_decode_block(const uint8_t* block, int32_t& h1, int32_t& h2, int16_t out[28]) {
    int shift = static_cast<int>(block[0] & 0x0Fu);
    if (shift > 12) {
        shift = 9;
    }
    int filter = static_cast<int>((block[0] >> 4) & 0x07u);
    if (filter > 4) {
        filter = 4;
    }
    const int32_t f0 = kFilter0[filter];
    const int32_t f1 = kFilter1[filter];

    for (size_t i = 0; i < 14; ++i) {
        const uint32_t byte = block[2 + i];
        out[i * 2] = decode_nibble(byte & 0x0Fu, shift, f0, f1, h1, h2);
        out[i * 2 + 1] = decode_nibble((byte >> 4) & 0x0Fu, shift, f0, f1, h1, h2);
    }
}

int32_t interpolate4(const int16_t s[4], uint32_t frac) {
    const uint32_t i = (frac >> 4) & 0xFFu;
    const int32_t sum = static_cast<int32_t>(kGauss[0xFFu - i]) * s[0]
                      + static_cast<int32_t>(kGauss[0x1FFu - i]) * s[1]
                      + static_cast<int32_t>(kGauss[0x100u + i]) * s[2]
                      + static_cast<int32_t>(kGauss[i]) * s[3];
    return sum >> 15;
}

void Adsr::key_on(uint16_t adsr1, uint16_t adsr2) {
    adsr1_ = adsr1;
    adsr2_ = adsr2;
    phase_ = Phase::kAttack;
    level_ = 0;
    counter_ = 0;
}

void Adsr::key_off() {
    if (phase_ != Phase::kOff && phase_ != Phase::kRelease) {
        phase_ = Phase::kRelease;
        counter_ = 0;
    }
}

void Adsr::step() {
    if (phase_ == Phase::kOff) {
        return;
    }

    const int32_t sustain_level = std::min<int32_t>(
        static_cast<int32_t>(((static_cast<uint32_t>(adsr1_) & 0x0Fu) + 1u) * 0x800u),
        kEnvMax);

    // Leave decay immediately if level is already at or below sustain_level (e.g. adsr1 = 0x000F).
    if (phase_ == Phase::kDecay && level_ <= sustain_level) {
        phase_ = Phase::kSustain;
        counter_ = 0;
    }

    uint32_t rate = 0;
    bool exponential = false;
    bool decrease = false;

    switch (phase_) {
    case Phase::kAttack:
        rate = (static_cast<uint32_t>(adsr1_) >> 8) & 0x7Fu;
        exponential = (adsr1_ & 0x8000u) != 0;
        decrease = false;
        break;
    case Phase::kDecay:
        rate = ((static_cast<uint32_t>(adsr1_) >> 4) & 0x0Fu) * 4u;
        exponential = true;
        decrease = true;
        break;
    case Phase::kSustain:
        rate = (static_cast<uint32_t>(adsr2_) >> 6) & 0x7Fu;
        exponential = (adsr2_ & 0x8000u) != 0;
        decrease = (adsr2_ & 0x4000u) != 0;
        break;
    case Phase::kRelease:
        rate = (static_cast<uint32_t>(adsr2_) & 0x1Fu) * 4u;
        exponential = (adsr2_ & 0x0020u) != 0;
        decrease = true;
        break;
    case Phase::kOff:
        return;
    }

    if (rate != 0x7Fu) {
        const uint32_t shift = rate >> 2;
        const int32_t low = static_cast<int32_t>(rate & 3u);
        int32_t delta = decrease ? (-8 + low) : (7 - low);
        uint32_t cycles = 1u << (shift > 11u ? (shift - 11u) : 0u);
        if (shift < 11u) {
            delta *= static_cast<int32_t>(1u << (11u - shift));
        }
        if (exponential && !decrease && level_ > kEnvExpThreshold) {
            cycles *= 4u;
        }
        if (exponential && decrease) {
            delta = (delta * level_) >> 15;
        }
        if (++counter_ >= cycles) {
            counter_ = 0;
            level_ = std::clamp<int32_t>(level_ + delta, 0, kEnvMax);
        }
    }

    switch (phase_) {
    case Phase::kAttack:
        if (level_ >= kEnvMax) {
            phase_ = Phase::kDecay;
            counter_ = 0;
        }
        break;
    case Phase::kDecay:
        if (level_ <= sustain_level) {
            phase_ = Phase::kSustain;
            counter_ = 0;
        }
        break;
    case Phase::kSustain:
        if (decrease && level_ == 0) {
            phase_ = Phase::kOff;
            counter_ = 0;
        }
        break;
    case Phase::kRelease:
        if (level_ == 0) {
            phase_ = Phase::kOff;
            counter_ = 0;
        }
        break;
    case Phase::kOff:
        break;
    }
}

void SpuVoice::key_on(const uint8_t* data, size_t size, size_t offset, uint16_t pitch, uint16_t adsr1, uint16_t adsr2) {
    data_ = data;
    size_ = size;
    pos_ = offset;
    loop_ = offset;
    flags_ = 0;
    ended_ = false;
    std::fill(std::begin(block_), std::end(block_), int16_t{0});
    idx_ = 28;
    h1_ = 0;
    h2_ = 0;
    s_[0] = 0;
    s_[1] = 0;
    s_[2] = 0;
    frac_ = 0;
    pitch_ = pitch;
    env_.key_on(adsr1, adsr2);
    s_[3] = next_sample();
}

void SpuVoice::next_block() {
    if (ended_ || data_ == nullptr || pos_ > size_ || size_ - pos_ < 16u) {
        ended_ = true;
        env_.kill();
        return;
    }
    const uint8_t* blk = data_ + pos_;
    adpcm_decode_block(blk, h1_, h2_, block_);
    flags_ = blk[1];
    if ((flags_ & 0x04u) != 0) {
        loop_ = pos_;
    }
    pos_ += 16u;
    idx_ = 0;
}

int16_t SpuVoice::next_sample() {
    if (ended_) {
        return 0;
    }
    if (idx_ >= 28) {
        if ((flags_ & 0x01u) != 0) {
            if ((flags_ & 0x02u) != 0) {
                pos_ = loop_;
            } else {
                ended_ = true;
                env_.kill();
                return 0;
            }
        }
        next_block();
        if (ended_) {
            return 0;
        }
    }
    return block_[idx_++];
}

void SpuVoice::mix(int32_t& l, int32_t& r) {
    if (!active()) {
        return;
    }
    int32_t out = interpolate4(s_, frac_);
    out = (out * env_.level()) >> 15;
    l += apply_volume(out, vol_l_);
    r += apply_volume(out, vol_r_);
    env_.step();
    frac_ += std::min<uint32_t>(pitch_, kMaxPitch);
    while (frac_ >= kFracOne) {
        s_[0] = s_[1];
        s_[1] = s_[2];
        s_[2] = s_[3];
        s_[3] = next_sample();
        frac_ -= kFracOne;
    }
}

}  // namespace audio
