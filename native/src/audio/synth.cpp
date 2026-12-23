#include "audio/synth.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <list>
#include <utility>

#include "audio/sequence.h"
#include "platform/log.h"

namespace {

constexpr uint8_t kAnyVoiceId = 0x7Fu;

bool valid_port(int port) {
    return port >= 0 && port < audio::Synth::kPorts;
}

bool valid_port_ch(int port, int ch) {
    return valid_port(port) && ch >= 0 && ch < audio::Synth::kChannels;
}

struct PitchTables {
    std::array<uint32_t, 12> ta{};
    std::array<uint32_t, 128> tb{};

    PitchTables() {
        for (size_t i = 0; i < ta.size(); ++i) {
            ta[i] = static_cast<uint32_t>(32768.0 * std::pow(2.0, static_cast<double>(i) / 12.0));
        }
        for (size_t j = 0; j < tb.size(); ++j) {
            tb[j] = static_cast<uint32_t>(32768.0 * std::pow(2.0, static_cast<double>(j) / 1536.0));
        }
    }
};

const PitchTables& pitch_tables() {
    static const PitchTables tables;
    return tables;
}

}  // namespace

namespace audio {

void Synth::set_bank(int port, const SoundBank* bank) {
    if (!valid_port(port)) return;
    all_off(port);
    Port& p = ports_[static_cast<size_t>(port)];
    p.ch = {};
    p.bank = bank;
}

void Synth::set_port(int port, uint16_t volume, int max_voices) {
    if (!valid_port(port)) return;
    Port& p = ports_[static_cast<size_t>(port)];
    p.volume = volume;
    p.max_voices = max_voices;
    for (Voice& v : voices_) {
        if (v.port == port) {
            v.dirty = true;
        }
    }
}

void Synth::program(int port, int ch, int prog) {
    if (!valid_port_ch(port, ch)) return;
    Port& p = ports_[static_cast<size_t>(port)];
    Channel& c = p.ch[static_cast<size_t>(ch)];
    if (p.bank != nullptr && prog >= 0 && static_cast<size_t>(prog) < p.bank->programs.size() &&
        !p.bank->programs[static_cast<size_t>(prog)].splits.empty()) {
        c.prog = prog;
    } else {
        c.prog = -1;
    }
}

void Synth::note_on(int port, int ch, int note, int vel, uint8_t id) {
    if (!valid_port_ch(port, ch)) return;
    if (vel <= 0) {
        if (vel == 0) note_off(port, ch, note, id);
        return;
    }

    const Port& p = ports_[static_cast<size_t>(port)];
    if (p.bank == nullptr || p.max_voices <= 0) return;

    const Channel& c = p.ch[static_cast<size_t>(ch)];
    if (c.prog < 0 || static_cast<size_t>(c.prog) >= p.bank->programs.size()) return;

    const BankProgram& prog = p.bank->programs[static_cast<size_t>(c.prog)];
    for (const BankSplit& split : prog.splits) {
        if (note < static_cast<int>(split.key_low) || note > static_cast<int>(split.key_high)) continue;
        if (vel < static_cast<int>(split.set_vel_low) || vel > static_cast<int>(split.set_vel_high)) continue;

        for (const BankSample& sample : split.samples) {
            if (vel < static_cast<int>(sample.vel_low) || vel > static_cast<int>(sample.vel_high)) continue;

            if (active(port) >= p.max_voices) {
                auto oldest_released = voices_.end();
                auto oldest_held = voices_.end();
                for (auto it = voices_.begin(); it != voices_.end(); ++it) {
                    if (it->port != port) continue;
                    if (it->released) {
                        if (oldest_released == voices_.end() || it->order < oldest_released->order) {
                            oldest_released = it;
                        }
                    } else {
                        if (oldest_held == voices_.end() || it->order < oldest_held->order) {
                            oldest_held = it;
                        }
                    }
                }
                auto victim = (oldest_released != voices_.end()) ? oldest_released : oldest_held;
                if (victim != voices_.end()) {
                    voices_.erase(victim);
                }
            }

            Voice v;
            v.port = port;
            v.ch = ch;
            v.note = note;
            v.vel = vel;
            v.id = id;
            v.prog = &prog;
            v.split = &split;
            v.sample = &sample;
            v.expression = c.expression;
            v.pan = c.pan;
            v.bend = c.bend;
            v.pending = true;
            v.released = false;
            v.dirty = true;
            v.order = ++order_;
            voices_.push_back(std::move(v));
        }
    }
}

void Synth::note_off(int port, int ch, int note, uint8_t id) {
    if (!valid_port_ch(port, ch)) return;
    for (auto it = voices_.begin(); it != voices_.end(); ) {
        if (it->port == port && it->ch == ch && it->note == note && !it->released &&
            (id == kAnyId || it->id == id)) {
            if (it->pending) {
                it = voices_.erase(it);
                continue;
            }
            it->released = true;
            it->spu.key_off();
        }
        ++it;
    }
}

void Synth::bend(int port, int ch, int value14) {
    if (!valid_port_ch(port, ch)) return;
    Channel& c = ports_[static_cast<size_t>(port)].ch[static_cast<size_t>(ch)];
    const int value = value14 - 0x2000;
    if (value == c.bend) return;
    c.bend = value;
    for (Voice& v : voices_) {
        if (v.port == port && v.ch == ch) {
            v.bend = value;
            v.dirty = true;
        }
    }
}

void Synth::control(int port, int ch, int cc, int value) {
    if (!valid_port_ch(port, ch)) return;
    Channel& c = ports_[static_cast<size_t>(port)].ch[static_cast<size_t>(ch)];
    switch (cc) {
        case 7:
            c.volume = (value * 128) / 127;
            for (Voice& v : voices_) {
                if (v.port == port && v.ch == ch) {
                    v.dirty = true;
                }
            }
            break;
        case 10:
            c.pan = std::max(value - 64, -63);
            for (Voice& v : voices_) {
                if (v.port == port && v.ch == ch) {
                    v.pan = c.pan;
                    v.dirty = true;
                }
            }
            break;
        case 11:
            c.expression = (value * 128) / 127;
            for (Voice& v : voices_) {
                if (v.port == port && v.ch == ch) {
                    v.expression = c.expression;
                    v.dirty = true;
                }
            }
            break;
        case 120:
            std::erase_if(voices_, [port, ch](const Voice& v) {
                return v.port == port && v.ch == ch;
            });
            break;
        case 123:
            for (auto it = voices_.begin(); it != voices_.end(); ) {
                if (it->port == port && it->ch == ch && !it->released) {
                    if (it->pending) {
                        it = voices_.erase(it);
                        continue;
                    }
                    it->released = true;
                    it->spu.key_off();
                }
                ++it;
            }
            break;
        default:
            break;
    }
}

void Synth::voice_expression(int port, int ch, int note, uint8_t id, int value) {
    if (!valid_port_ch(port, ch)) return;
    const int expr = (value * 128) / 127;
    for (Voice& v : voices_) {
        if (v.port == port && v.ch == ch && v.note == note &&
            (id == kAnyVoiceId || v.id == id)) {
            v.expression = expr;
            v.dirty = true;
        }
    }
}

void Synth::voice_pan(int port, int ch, int note, uint8_t id, int value) {
    if (!valid_port_ch(port, ch)) return;
    const int pan = std::max(value - 64, -63);
    for (Voice& v : voices_) {
        if (v.port == port && v.ch == ch && v.note == note &&
            (id == kAnyVoiceId || v.id == id)) {
            v.pan = pan;
            v.dirty = true;
        }
    }
}

void Synth::voice_bend(int port, int ch, int note, uint8_t id, int value14) {
    if (!valid_port_ch(port, ch)) return;
    const int bend_val = value14 - 0x2000;
    for (Voice& v : voices_) {
        if (v.port == port && v.ch == ch && v.note == note &&
            (id == kAnyVoiceId || v.id == id)) {
            v.bend = bend_val;
            v.dirty = true;
        }
    }
}

void Synth::all_off(int port) {
    if (!valid_port(port)) return;
    std::erase_if(voices_, [port](const Voice& v) { return v.port == port; });
}

int Synth::active(int port) const {
    if (!valid_port(port)) return 0;
    int count = 0;
    for (const Voice& v : voices_) {
        if (v.port == port) ++count;
    }
    return count;
}

void Synth::mix(int32_t* out, int32_t* effect, size_t frames, Sequence* sequence) {
    size_t pos = 0;
    while (pos < frames) {
        if (until_tick_ == 0) {
            tick(sequence);
            until_tick_ = kTickFrames;
        }
        const size_t chunk = std::min(frames - pos, static_cast<size_t>(until_tick_));
        for (Voice& v : voices_) {
            if (v.pending) continue;
            for (size_t i = 0; i < chunk; ++i) {
                const size_t idx = (pos + i) * 2u;
                int32_t l = 0, r = 0;
                v.spu.mix(l, r);
                out[idx] += l;
                out[idx + 1u] += r;
                if (effect) {
                    if (v.sample->effect_l) effect[idx] += l;
                    if (v.sample->effect_r) effect[idx + 1u] += r;
                }
            }
        }
        pos += chunk;
        until_tick_ -= static_cast<int>(chunk);
    }
}

void Synth::tick(Sequence* sequence) {
    if (sequence) sequence->step(*this);
    for (auto it = voices_.begin(); it != voices_.end(); ) {
        Voice& v = *it;
        if (v.pending) {
            if (v.released) {
                it = voices_.erase(it);
                continue;
            }
            const SoundBank* bank = ports_[static_cast<size_t>(v.port)].bank;
            if (bank == nullptr) {
                it = voices_.erase(it);
                continue;
            }
            uint16_t l = 0;
            uint16_t r = 0;
            volume_of(v, l, r);
            const uint16_t pitch = pitch_of(v);
            v.spu.key_on(bank->body.data(), bank->body.size(), v.sample->offset, pitch,
                         v.sample->adsr1, v.sample->adsr2);
            v.spu.set_volume(l, r);
            v.pending = false;
            v.dirty = false;
            if (log_) {
                log_info("sound: voice port %d ch %d prog %d note %d: offset 0x%X pitch %u vol %04X %04X adsr %04X %04X at %u (%zu)", v.port, v.ch,
                         static_cast<int>(v.prog - bank->programs.data()), v.note, v.sample->offset, pitch, l, r, v.sample->adsr1, v.sample->adsr2,
                         sequence && sequence->playing() ? sequence->position() : 0u, voices_.size());
            }
        } else if (v.dirty) {
            update(v);
        }

        if (!v.spu.active()) {
            it = voices_.erase(it);
            continue;
        }
        ++it;
    }
}

void Synth::update(Voice& v) {
    uint16_t l = 0;
    uint16_t r = 0;
    volume_of(v, l, r);
    v.spu.set_volume(l, r);
    v.spu.set_pitch(pitch_of(v));
    v.dirty = false;
}

uint16_t Synth::pitch_of(const Voice& v) const {
    const int32_t range = static_cast<int32_t>(v.bend < 0 ? v.split->bend_down : v.split->bend_up);
    const int32_t bend_ofs = static_cast<int32_t>(
        (static_cast<int64_t>(range) * static_cast<int64_t>(v.bend)) / 8192);
    const int32_t fine = bend_ofs + static_cast<int32_t>(v.prog->detune) +
                         static_cast<int32_t>(v.sample->detune) + static_cast<int32_t>(v.split->detune);
    int32_t n = v.note + static_cast<int32_t>(v.prog->transpose) + static_cast<int32_t>(v.split->transpose);
    n += fine >> 7;
    const int32_t f = fine & 127;

    const int32_t d = n - static_cast<int32_t>(v.sample->base_note);
    const int32_t oct = d / 12;
    int32_t r = d - oct * 12;
    int32_t sh = oct - 2;
    if (r < 0) {
        r += 12;
        sh = oct - 3;
    }

    const PitchTables& tables = pitch_tables();
    uint32_t p = (tables.ta[static_cast<size_t>(r)] * tables.tb[static_cast<size_t>(f)]) >> 16;
    if (sh < 0) {
        if (sh < -31) {
            p = 0u;
        } else {
            const uint32_t rshift = static_cast<uint32_t>(-sh);
            p = (p + (1u << (rshift - 1u))) >> rshift;
        }
    }

    const uint32_t srf = static_cast<uint32_t>(
        (static_cast<uint64_t>(v.sample->rate) << 16) / static_cast<uint64_t>(kRate));
    const uint64_t raw_pitch = (static_cast<uint64_t>(p) * static_cast<uint64_t>(srf)) >> 16;
    return static_cast<uint16_t>(std::min<uint64_t>(raw_pitch, 0x3FFFu));
}

void Synth::volume_of(const Voice& v, uint16_t& l, uint16_t& r) const {
    const Port& port = ports_[static_cast<size_t>(v.port)];
    const Channel& ch = port.ch[static_cast<size_t>(v.ch)];

    const int64_t v0 = (static_cast<int64_t>(v.prog->volume) *
                        static_cast<int64_t>(v.split->volume) *
                        static_cast<int64_t>(v.sample->volume) *
                        static_cast<int64_t>(v.vel)) >> 14;
    const int64_t v18 = (static_cast<int64_t>(ch.volume) *
                         static_cast<int64_t>(v.expression) * v0) >> 14;
    const int64_t vol = (static_cast<int64_t>(port.volume) * v18) / 256;

    const int32_t m = v.pan;
    int32_t s = 0;
    bool neg = false;
    if (!v.prog->phase_pan) {
        const int32_t vp = std::clamp(
            static_cast<int32_t>(v.prog->pan) +
            static_cast<int32_t>(v.split->pan) +
            static_cast<int32_t>(v.sample->pan) - 128,
            0, 127);
        s = vp + m;
        neg = false;
    } else {
        int32_t vp = static_cast<int32_t>(static_cast<int8_t>(v.prog->pan)) +
                     static_cast<int32_t>(static_cast<int8_t>(v.split->pan)) +
                     static_cast<int32_t>(static_cast<int8_t>(v.sample->pan)) - 128;
        while (vp > 127) vp -= 255;
        while (vp < -128) vp += 255;
        bool pos = vp >= 0;
        s = (vp < 0 ? -vp : vp) + m;
        if (s < 0) {
            s = -s;
            pos = !pos;
        } else if (s > 127) {
            s = 256 - s;
            pos = !pos;
        }
        neg = !pos;
    }

    const int32_t i = s - 64;
    int32_t pan_l = 128;
    int32_t pan_r = 128;
    if (i > 0) {
        pan_l = (i < 63) ? (((63 - i) * 128) / 63) : 0;
    }
    if (i < 0) {
        pan_r = (i < -62) ? 0 : (((s - 1) * 128) / 63);
    }

    int64_t out_l = std::min<int64_t>((static_cast<int64_t>(pan_l) * vol) >> 7, 0x3FFF);
    int64_t out_r = std::min<int64_t>((static_cast<int64_t>(pan_r) * vol) >> 7, 0x3FFF);
    if (neg) {
        out_l = (-out_l) & 0x7FFF;
        out_r = (-out_r) & 0x7FFF;
    }
    l = static_cast<uint16_t>(out_l);
    r = static_cast<uint16_t>(out_r);
}

}  // namespace audio
