#pragma once
// Sequenced music: a "IECSsreV" sequence file (MIDI events) played on a port of the Synth, as the game's IOP module MODMIDI does it.
// See native/docs/sound.md.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "formats/toc.h"
#include "vfs/file_source.h"

namespace audio {

class Synth;

class Sequence {
public:
    // entry: BUILD.TOC index of the sequence file.
    bool load(const IFileSource& game, const BuildToc& toc, size_t entry, std::string& err);

    void start(int port);
    void stop() { playing_ = false; }
    bool playing() const { return playing_; }
    uint32_t position() const { return now_; }  // in sequence ticks

    // One tick of the synthesizer (240 Hz), before it starts the notes.
    void step(Synth& synth);

private:
    struct Loop {
        bool used = false;
        int count = -1;       // rounds left, -1 = its end was not reached yet
        size_t pos = 0;
        uint32_t time = 0;
        uint8_t status = 0;
    };

    bool events(Synth& synth);  // everything that is due; false at the end of the song
    bool byte(uint8_t& b);
    bool length(uint32_t& v);   // variable length number
    void parameter(int cc, int value);  // CC 99, 98, 6, 38: the loop marks

    std::vector<uint8_t> data_;
    size_t begin_ = 0;
    uint32_t division_ = 480;

    int port_ = 0;
    bool playing_ = false;
    size_t pos_ = 0;
    uint32_t now_ = 0, next_ = 0;    // sequence ticks
    uint32_t acc_ = 0, period_ = 1;  // 1/128 us, per sequence tick (period_: in 1/128 us, divided by the division)
    uint8_t status_ = 0;
    int nrpn_ = -1, entry_ = -1, fine_ = -1;
    Loop loops_[8];
};

}  // namespace audio
