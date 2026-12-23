#include "audio/sequence.h"

#include <cstring>

#include "audio/synth.h"

namespace audio {
namespace {

constexpr uint32_t kStepUs = 4167;       // the interval the game gives the module
constexpr uint32_t kFirstTempo = 500000; // us per quarter note until the song sets its own
constexpr uint32_t kNone = 0xFFFFFFFFu;

uint32_t le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

}  // namespace

bool Sequence::load(const IFileSource& game, const BuildToc& toc, size_t entry, std::string& err) {
    playing_ = false;
    std::vector<uint8_t> d;
    if (!toc.read_entry(game, entry, d, err)) return false;
    const auto fits = [&](uint64_t at, uint64_t n) { return at + n <= d.size(); };
    // "Vers" block, "Sequ" block at 0x10 with the offset of the "Midi" block at +0x14, song 0 at +0x10 of that.
    if (!fits(0, 0x28) || std::memcmp(d.data(), "IECSsreV", 8) != 0 || std::memcmp(d.data() + 0x10, "IECSuqeS", 8) != 0) {
        err = "sequence: invalid header";
        return false;
    }
    const uint32_t midi = le32(&d[0x24]);
    if (midi == kNone || !fits(midi, 0x14) || std::memcmp(d.data() + midi, "IECSidiM", 8) != 0) {
        err = "sequence: no Midi block";
        return false;
    }
    const uint32_t rel = le32(&d[midi + 0x10]);
    const uint64_t song = static_cast<uint64_t>(midi) + rel;
    if (rel == kNone || !fits(song, 6)) {
        err = "sequence: no song";
        return false;
    }
    const uint64_t first = song + le32(&d[static_cast<size_t>(song)]);
    const uint32_t division = static_cast<uint32_t>(d[static_cast<size_t>(song) + 4] | (d[static_cast<size_t>(song) + 5] << 8));
    if (!fits(first, 1) || division == 0) {
        err = "sequence: truncated song";
        return false;
    }
    data_ = std::move(d);
    begin_ = static_cast<size_t>(first);
    division_ = division;
    return true;
}

void Sequence::start(int port) {
    playing_ = false;
    if (data_.empty()) return;
    port_ = port;
    pos_ = begin_;
    now_ = next_ = acc_ = 0;
    period_ = (kFirstTempo << 7) / division_;
    status_ = 0;
    nrpn_ = entry_ = fine_ = -1;
    for (Loop& l : loops_) l = Loop{};
    playing_ = length(next_);
}

bool Sequence::byte(uint8_t& b) {
    if (pos_ >= data_.size()) return false;
    b = data_[pos_++];
    return true;
}

bool Sequence::length(uint32_t& v) {
    v = 0;
    uint8_t b = 0;
    do {
        if (!byte(b)) return false;
        v = (v << 7) | (b & 0x7Fu);
    } while (b & 0x80u);
    return true;
}

void Sequence::step(Synth& synth) {
    if (!playing_) return;
    acc_ += kStepUs << 7;
    for (;;) {
        if (!events(synth)) {
            playing_ = false;
            return;
        }
        if (acc_ < period_) return;
        acc_ -= period_;
        ++now_;
    }
}

void Sequence::parameter(int cc, int value) {
    if (cc == 38) {
        fine_ = value;
    } else if (cc == 6) {
        entry_ = value;
    } else {
        if (cc == 99) nrpn_ = value;
        entry_ = fine_ = -1;
    }
    if (nrpn_ == 0 && entry_ >= 0) {   // start of loop entry_
        Loop& l = loops_[entry_ & 7];
        l = Loop{true, -1, pos_, next_, status_};
    } else if (nrpn_ == 1 && entry_ >= 0 && fine_ >= 0) {   // its end; fine_ = rounds, 0 = for ever
        Loop& l = loops_[entry_ & 7];
        if (l.used) {
            if (l.count < 0) l.count = fine_;
            if (fine_ == 0 || l.count != 0) {
                pos_ = l.pos;
                now_ = next_ = l.time;
                status_ = l.status;
                if (fine_ != 0) --l.count;
            } else {
                l.count = -1;
            }
        }
    } else {
        return;
    }
    nrpn_ = entry_ = fine_ = -1;
}

bool Sequence::events(Synth& synth) {
    while (next_ <= now_) {
        uint8_t a = 0, b = 0;
        uint8_t st = status_;
        if (!byte(a)) return false;
        if (a & 0x80u) {
            st = a;
            if (!byte(a)) return false;
        }
        bool together = false;   // the next event has no time in front of it
        if (st == 0xFF) {
            uint32_t n = 0;
            if (a == 0x2F || !length(n) || n > data_.size() - pos_) return false;
            if (a == 0x51 && n == 3) {
                const uint32_t tempo = (static_cast<uint32_t>(data_[pos_]) << 16) | (static_cast<uint32_t>(data_[pos_ + 1]) << 8) | data_[pos_ + 2];
                period_ = (tempo << 7) / division_;
                if (period_ == 0) return false;
            }
            pos_ += n;
        } else {
            const int kind = st & 0xF0, ch = st & 0x0F, d1 = a & 0x7F;
            status_ = st;
            if (kind == 0x90 || kind == 0xB0 || kind == 0xE0) {
                if (!byte(b)) return false;
            } else if (kind != 0x80 && kind != 0xC0 && kind != 0xD0) {
                return false;   // not in the songs of the game
            }
            together = ((a | b) & 0x80u) != 0;
            const int d2 = b & 0x7F;
            switch (kind) {
                case 0x80: synth.note_off(port_, ch, d1); break;
                case 0x90: synth.note_on(port_, ch, d1, d2); break;
                case 0xB0:
                    if (d1 == 6 || d1 == 38 || d1 == 98 || d1 == 99) parameter(d1, d2);
                    else synth.control(port_, ch, d1, d2);
                    break;
                case 0xC0: synth.program(port_, ch, d1); break;
                case 0xE0: synth.bend(port_, ch, d1 | (d2 << 7)); break;
                default: break;
            }
        }
        uint32_t wait = 0;
        if (!together && !length(wait)) return false;
        next_ += wait;
    }
    return true;
}

}  // namespace audio
