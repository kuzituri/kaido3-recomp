#pragma once
// A sound bank of the game: header ("IECSsreV", programs / splits / samples) and body (ADPCM data). See native/docs/sound.md.
#include <cstdint>
#include <string>
#include <vector>

#include "formats/toc.h"
#include "vfs/file_source.h"

namespace audio {

struct BankSample {
    uint8_t vel_low = 0, vel_high = 127;
    uint8_t base_note = 60;
    int8_t detune = 0;
    uint8_t pan = 64;
    uint8_t priority = 0;
    uint8_t volume = 128;
    uint16_t adsr1 = 0, adsr2 = 0;
    uint32_t offset = 0;   // first ADPCM block in the body
    uint32_t rate = 0;
    bool loops = false;
    bool effect_l = false, effect_r = false;   // also goes to the effect unit
};

struct BankSplit {
    uint8_t key_low = 0, key_high = 127;
    uint8_t set_vel_low = 0, set_vel_high = 127;  // range of the sample set
    uint16_t bend_down = 0, bend_up = 0;          // 1/128 semitone at full bend
    uint8_t volume = 128;
    uint8_t pan = 64;
    int8_t transpose = 0, detune = 0;
    std::vector<BankSample> samples;
};

struct BankProgram {
    uint8_t volume = 128;
    uint8_t pan = 64;
    int8_t transpose = 0, detune = 0;
    bool phase_pan = false;
    std::vector<BankSplit> splits;  // empty = no such program
};

struct SoundBank {
    std::vector<BankProgram> programs;
    std::vector<uint8_t> body;

    // header_entry / body_entry: BUILD.TOC indices.
    bool load(const IFileSource& game, const BuildToc& toc, size_t header_entry, size_t body_entry, std::string& err);
};

}  // namespace audio
