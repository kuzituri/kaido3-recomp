#pragma once
// Building blocks of the PS2 sound chip's voices: ADPCM decoding, 4-point interpolation, ADSR envelope, and one sample voice.
// Everything runs at 48 kHz. See native/docs/sound.md.
#include <cstddef>
#include <cstdint>

namespace audio {

constexpr int kRate = 48000;

// One ADPCM block (16 bytes: shift/filter, flags, 14 data bytes) to 28 samples. h1/h2 are the last two samples (h1 = newest).
void adpcm_decode_block(const uint8_t* block, int32_t& h1, int32_t& h2, int16_t out[28]);

// The chip's 4-point interpolation. s[0] is the oldest sample; frac is the 12-bit position between s[1] and s[2].
int32_t interpolate4(const int16_t s[4], uint32_t frac);

// Voice pitch (4096 = 48 kHz) of a sample rate.
constexpr uint32_t pitch_of_rate(uint32_t rate) { return static_cast<uint32_t>((static_cast<uint64_t>(rate) << 12) / kRate); }

// A volume register in fixed mode (15 bits, two's complement) times a sample.
inline int32_t apply_volume(int32_t sample, uint16_t vol) {
    return (sample * static_cast<int32_t>(static_cast<int16_t>(static_cast<uint16_t>(vol << 1)))) >> 15;
}

class Adsr {
public:
    enum class Phase : uint8_t { kOff, kAttack, kDecay, kSustain, kRelease };
    void key_on(uint16_t adsr1, uint16_t adsr2);
    void key_off();  // to the release phase; no effect when off
    void kill() { phase_ = Phase::kOff; level_ = 0; }
    // Advances one 48 kHz sample. Turns itself off when the release (or a falling sustain) reaches 0.
    void step();
    int32_t level() const { return level_; }  // 0..0x7FFF
    Phase phase() const { return phase_; }

private:
    Phase phase_ = Phase::kOff;
    uint16_t adsr1_ = 0, adsr2_ = 0;
    int32_t level_ = 0;
    uint32_t counter_ = 0;
};

// One voice playing an ADPCM sample from memory that outlives the voice.
class SpuVoice {
public:
    // data/size: the bank body; offset: first block of the sample.
    void key_on(const uint8_t* data, size_t size, size_t offset, uint16_t pitch, uint16_t adsr1, uint16_t adsr2);
    void key_off() { env_.key_off(); }
    void kill() { env_.kill(); }
    bool active() const { return env_.phase() != Adsr::Phase::kOff; }
    int32_t level() const { return env_.level(); }
    void set_pitch(uint16_t pitch) { pitch_ = pitch; }             // 0..0x3FFF
    void set_volume(uint16_t l, uint16_t r) { vol_l_ = l; vol_r_ = r; }
    void mix(int32_t& l, int32_t& r);  // adds one output sample and advances

private:
    void next_block();
    int16_t next_sample();

    const uint8_t* data_ = nullptr;
    size_t size_ = 0;
    size_t pos_ = 0;       // next block to decode
    size_t loop_ = 0;      // block with the loop-start flag (0x04) seen last; the sample's start until then
    uint8_t flags_ = 0;    // flags of the decoded block
    bool ended_ = false;   // past an end block without repeat: silence, voice off
    int16_t block_[28] = {};
    int idx_ = 28;
    int32_t h1_ = 0, h2_ = 0;
    int16_t s_[4] = {};
    uint32_t frac_ = 0;    // 12-bit
    uint16_t pitch_ = 0;
    uint16_t vol_l_ = 0, vol_r_ = 0;
    Adsr env_;
};

}  // namespace audio
