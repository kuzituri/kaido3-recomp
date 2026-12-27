#pragma once
// All sound of the native build: movie audio, music and sound effects, mixed to 48 kHz stereo (native/docs/sound.md).
// Live runs: the playback device's thread pulls the mix, so a late picture does not interrupt the sound. Fixed-step runs: tick()
// mixes exactly 800 frames per logic tick, so the WAV dump depends only on the ticks.
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "audio/bgm_stream.h"
#include "audio/car_sound.h"
#include "audio/reverb.h"
#include "audio/sequence.h"
#include "audio/sound_bank.h"
#include "audio/synth.h"
#include "platform/audio_out.h"

namespace audio {

struct SoundOptions {
    bool device = true;       // open the playback device
    bool fixed_step = false;  // mix in tick() instead of in the device's thread (also without a device)
    bool log = false;         // print the start of songs and voices
    std::string dump;         // WAV file of everything that was mixed (empty = none)
};

// Songs: 0..70 are streams (index of the table, BUILD.TOC 0xBD2), from kSongSequenced on they are sequences for the synthesizer.
enum Song : int { kSongNone = -1, kSongTitle = 0, kSongHomeDay = 1, kSongHomeNight = 2, kSongRivalWaits = 3, kSongSequenced = 0x47, kSongCourseDay = 0x47, kSongCourseNight = 0x48 };

constexpr int kRaceFadeOut = 42;   // ticks from the OK that leaves a screen to the stop of its music

// Menu sounds (program numbers of bank 0), as the game's FUN_0020CFD0 numbers them.
enum Cue : int { kCueCount = 1, kCueGo = 2, kCueWrongWay = 3, kCueBack = 4, kCueOk = 5, kCueCancel = 6, kCueMove = 7, kCueBlocked = 8, kCuePause = 9,
                 kCueCapGood = 10, kCueCapRise = 11, kCueCapLost = 13, kCueCapIn = 14 };

// What a race needs to know once.
struct RaceSetup {
    CarSoundSetup car;
    int course = 7;
    bool night = false;
    int mark = 0;       // mark of the rival (record +0x17D): some have a song of their own
    unsigned pick = 0;  // the game draws one of three songs at random; the caller gives the number
};

// The chase camera as the course draws it (race_camera_model.md): origin and rows F, U, R of the car body, filtered camera quaternion.
Listener chase_listener(const float origin[3], const float rot[9], const float cam_q[4], double follow_back, double follow_up, double hub_drop);

class SoundSystem {
public:
    static constexpr int kFramesPerTick = 800;

    bool open(const IFileSource& game, const SoundOptions& options, std::string& err);
    void close();
    bool is_open() const { return open_; }

    void tick();  // once per logic tick, after the scene

    // Movie audio, queued ahead of the mixer.
    void movie(const int16_t* frames, size_t count);

    // The music that should play: nothing happens if it is the wanted one already, otherwise the old one stops after `stop_in`
    // ticks and the new one starts after `start_in` ticks (kSongNone: only the stop).
    void music(int song, int stop_in = 0, int start_in = 0);

    // Reads the start of a stream that will be asked for soon, or a whole sequence (then before it is asked for).
    void prepare_music(int song);

    // Back to the last stream, from its beginning.
    void music_again(int stop_in, int start_in) { music(last_song_, stop_in, start_in); }

    // The save's volume options, 0..15.
    void set_levels(int music15, int effects15);

    // One-shot of bank 0.
    void cue(int program);
    // S.E. TEST of KAIDO THEATER: another program of bank 0, until it ends or is stopped (with every other one-shot).
    void effect(int program, int note);
    void loop_cue(int program, bool on);   // a cue that sounds until it is turned off
    bool effect_playing();
    void effects_stop();
    // Thunder of a storm (FUN_001D7510): like a cue, with its own volume 0..0x60. The view from the car would take program 0x11.
    void thunder(int volume);

    // A race was asked for: the menu music stops after the fade-out; the songs of the race and the banks of the car are read.
    void race_begin(const RaceSetup& setup);
    // One tick of the race, n = ticks since its first frame: countdown, music and the sounds of the car.
    void race_tick(int64_t n, const game::CarPhysicsState& st, const game::CarSpec& spec, const Listener& cam);
    // One tick of a course with tunnels: the effect unit comes up inside and goes down outside (FUN_001CD720).
    void tunnel(bool inside);
    // The menu of the START button: the music waits, the car is silent and the course has its ambience for this time.
    void race_pause(bool on);
    // The race is left: everything that belongs to it stops.
    void race_end();

private:
    void mix(int16_t* out, size_t frames);  // from the device's thread or from tick()

    int race_song(const RaceSetup& s) const;
    int race_ambience(const RaceSetup& s, bool paused) const;
    void set_ports(uint16_t volume);
    void stop_music();
    void start_music();

    bool open_ = false;
    const IFileSource* game_ = nullptr;
    bool fixed_step_ = false;
    bool log_ = false;
    AudioOut out_;
    BuildToc toc_;
    BgmStream bgm_;
    BgmStream ambience_;       // wind, rain, insects of a course
    CarSound car_;
    bool car_ready_ = false;
    bool seat_ = false;   // view from the driver's seat
    int race_song_ = kSongNone, race_ambience_ = kSongNone, pause_ambience_ = kSongNone;
    bool race_ports_ = false;  // since the first race the port volumes hold the effects option
    SoundBank bank0_;
    int wanted_ = kSongNone;
    int last_song_ = kSongNone;   // the last wanted_ that was a stream
    int stop_in_ = -1;         // ticks until the song before wanted_ stops, -1 = nothing to do
    int start_in_ = -1;        // ticks until wanted_ starts, -1 = nothing to do
    int music15_ = 15, effects15_ = 15;

    std::mutex mu_;            // synth_, sequence_, movie_ and what belongs to them
    Synth synth_;
    Sequence sequence_;
    SoundBank sequence_bank_;
    int sequence_song_ = kSongNone;   // the song in sequence_
    Reverb reverb_;            // heard while a sequence plays and in tunnels
    std::vector<int32_t> effect_;
    int tunnel_ = -1;          // effect volume of the race, -1 = no tunnel on the course
    std::vector<int16_t> movie_;
    size_t movie_read_ = 0;    // samples of movie_ already mixed
    size_t movie_low_ = SIZE_MAX;  // least number of samples left in movie_ since the last check
    size_t movie_mixed_ = 0;       // samples mixed since then
    std::vector<int32_t> acc_;
};

// The one sound system of the program. Every call is allowed before open() and after close(), and does nothing then.
SoundSystem& sound();

}  // namespace audio
