#pragma once
// The game's sound-effect synthesizer: ports with 16 channels, driven by MIDI-like messages, playing SoundBank programs on
// voices of the PS2 sound chip. Rules: native/docs/sound.md. Not thread-safe; the caller locks.
#include <array>
#include <cstdint>
#include <list>

#include "audio/sound_bank.h"
#include "audio/spu_voice.h"

namespace audio {

class Sequence;

class Synth {
public:
    static constexpr int kPorts = 16;
    static constexpr int kChannels = 16;
    static constexpr int kTickFrames = 200;  // 240 Hz: register updates and note starts
    static constexpr uint8_t kAnyId = 0xFF;

    void set_log(bool on) { log_ = on; }                // prints every voice start
    void set_bank(int port, const SoundBank* bank);     // kills the port's voices first; nullptr = none
    void set_port(int port, uint16_t volume, int max_voices);  // volume 0x100 = unity

    void program(int port, int ch, int prog);
    void note_on(int port, int ch, int note, int vel, uint8_t id = kAnyId);  // vel 0 = note_off
    void note_off(int port, int ch, int note, uint8_t id = kAnyId);
    void bend(int port, int ch, int value14);           // 0..0x3FFF, 0x2000 = centre
    void control(int port, int ch, int cc, int value);  // 7 volume, 10 pan, 11 expression, 120 all sound off, 123 all notes off

    // Per-voice messages for the voices of (channel, note, id); id 0x7F = any id.
    void voice_expression(int port, int ch, int note, uint8_t id, int value);
    void voice_pan(int port, int ch, int note, uint8_t id, int value);       // 64 = centre
    void voice_bend(int port, int ch, int note, uint8_t id, int value14);

    void all_off(int port);                             // immediately
    int active(int port) const;
    // Adds interleaved stereo frames; effect (nullptr = not wanted) gets those of the voices that go to the effect unit.
    // A sequence that plays is stepped before every synth tick.
    void mix(int32_t* out, int32_t* effect, size_t frames, Sequence* sequence);

private:
    struct Channel {
        int volume = 128, expression = 128, pan = 0, bend = 0, prog = -1;
    };
    struct Port {
        const SoundBank* bank = nullptr;
        uint16_t volume = 0x100;
        int max_voices = 48;
        std::array<Channel, kChannels> ch{};
    };
    struct Voice {
        int port = 0, ch = 0, note = 0, vel = 0;
        uint8_t id = kAnyId;
        const BankProgram* prog = nullptr;
        const BankSplit* split = nullptr;
        const BankSample* sample = nullptr;
        int expression = 128, pan = 0, bend = 0;
        bool pending = true;    // starts at the next synth tick
        bool released = false;
        bool dirty = true;      // volume / pitch to recompute at the next tick
        uint64_t order = 0;     // age
        SpuVoice spu;
    };

    void tick(Sequence* sequence);
    void update(Voice& v);
    uint16_t pitch_of(const Voice& v) const;
    void volume_of(const Voice& v, uint16_t& l, uint16_t& r) const;

    std::array<Port, kPorts> ports_{};
    std::list<Voice> voices_;
    uint64_t order_ = 0;
    bool log_ = false;
    int until_tick_ = 0;        // frames until the next synth tick
};

}  // namespace audio
