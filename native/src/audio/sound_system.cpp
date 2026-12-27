#include "audio/sound_system.h"

#include <algorithm>
#include <utility>

#include "formats/car_db.h"
#include "platform/log.h"

namespace audio {
namespace {

constexpr size_t kBank0Header = 0xB38, kBank0Body = 0xB7F;  // menu sounds and one-shots of the race
constexpr int kCuePort = 0;
constexpr int kCueVelocity = 0x60;
constexpr int kCueNote = 0x3C;
constexpr int kMaxPortVoices = 8;
// Sequenced songs (table 0x3BEA80): bank header, bank body and sequence of song kSongSequenced; four of each.
constexpr size_t kSequenceHeader = 0xBC6, kSequenceBody = 0xBCA, kSequenceNotes = 0xBCE;
constexpr int kSequencePort = 10;
constexpr int kSequenceVoices = 24;
constexpr int kSequenceVolume = 0x100;        // times the music option
constexpr int32_t kEffectVolume = 0xFFF;      // set for the time of a sequence (FUN_001D5D30)
constexpr int kTunnelVolume = 0x3FFF, kTunnelStep = 511;   // a tick
constexpr uint16_t kMenuPortVolume = 0x100;   // of every port until the first race
constexpr int kFullPortVolume = 384;          // in a race, times the volume option
constexpr int kRaceMusicStart = 20;           // PCSX2_ref: asked for on the first frame of a race, heard 16 .. 21 frames later
constexpr int64_t kRaceAmbienceTick = 30;     // the same for the ambience
constexpr int kFullMusicVolume = 0x3998;
constexpr uint16_t kMasterVolume = 0x3FFF;
constexpr size_t kMovieLead = 1600 * AudioOut::kChannels;   // kAudioPrimeFrames of the movie scene
constexpr size_t kMovieSlack = 3840 * AudioOut::kChannels;  // 80 ms: less is not worth a cut in the sound

}  // namespace

Listener chase_listener(const float origin[3], const float rot[9], const float cam_q[4], double follow_back, double follow_up, double hub_drop) {
    constexpr double kBodyAboveMeanHub = 0.3118759;   // follow_up counts from here (race_course.cpp)
    constexpr double kPivot[3] = {0.75, 1.8, 0.0};
    const double x = cam_q[0], y = cam_q[1], z = cam_q[2], w = cam_q[3];
    const double rf[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)},
                             {2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)},
                             {2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)}};
    const double d[3] = {-follow_back - kPivot[0], follow_up + kBodyAboveMeanHub - kPivot[1], 0.0};
    Listener out;
    for (int i = 0; i < 3; ++i) {
        const double hub = origin[i] - hub_drop * rot[3 + i];
        out.target[i] = static_cast<float>(hub + 1.3 * rot[3 + i]);
        out.eye[i] = static_cast<float>(hub + kPivot[0] * rot[i] + kPivot[1] * rot[3 + i] + rf[i][0] * d[0] + rf[i][1] * d[1]);
    }
    return out;   // up stays the world's: the camera does not roll
}

SoundSystem& sound() {
    static SoundSystem s;
    return s;
}

bool SoundSystem::open(const IFileSource& game, const SoundOptions& options, std::string& err) {
    if (!options.device && options.dump.empty()) return true;  // nobody listens: every call does nothing
    if (!toc_.load(game, err)) return false;
    if (!bgm_.open(game, toc_, !options.fixed_step, err)) return false;
    if (!ambience_.open(game, toc_, !options.fixed_step, err)) return false;
    if (!bank0_.load(game, toc_, kBank0Header, kBank0Body, err)) return false;
    synth_.set_bank(kCuePort, &bank0_);
    synth_.set_log(options.log);
    log_ = options.log;
    fixed_step_ = options.fixed_step || !options.device;
    game_ = &game;
    set_ports(kMenuPortVolume);
    set_levels(15, 15);
    AudioOut::Pull pull;
    if (!fixed_step_) pull = [this](int16_t* out, size_t frames) { mix(out, frames); };
    if (!out_.open(options.device, options.dump, std::move(pull), err)) {
        out_.close();
        bgm_.close();
        ambience_.close();
        return false;
    }
    open_ = true;
    log_info("sound: %zu songs, device %s%s%s", bgm_.songs(), options.device ? "on" : "off", options.dump.empty() ? "" : ", dump ", options.dump.c_str());
    return true;
}

void SoundSystem::close() {
    if (!open_) return;
    out_.close();  // first: the device's thread uses the rest
    bgm_.close();
    ambience_.close();
    open_ = false;
}

void SoundSystem::tick() {
    if (!open_) return;
    if (stop_in_ >= 0 && stop_in_-- == 0) stop_music();
    if (start_in_ >= 0 && start_in_-- == 0) {
        start_music();
        if (log_) log_info("sound: song %d starts", wanted_);
    }
    if (!fixed_step_) return;
    int16_t buf[kFramesPerTick * AudioOut::kChannels];
    mix(buf, kFramesPerTick);
    out_.push(buf, kFramesPerTick);
}

void SoundSystem::movie(const int16_t* frames, size_t count) {
    if (!open_) return;
    std::lock_guard<std::mutex> lock(mu_);
    if (movie_read_ > 0) {
        movie_.erase(movie_.begin(), movie_.begin() + static_cast<std::ptrdiff_t>(movie_read_));
        movie_read_ = 0;
    }
    movie_.insert(movie_.end(), frames, frames + count * AudioOut::kChannels);
}

void SoundSystem::music(int song, int stop_in, int start_in) {
    if (!open_ || song == wanted_) return;
    wanted_ = song;
    stop_in_ = std::max(stop_in, 0);
    start_in_ = song == kSongNone ? -1 : std::max(start_in, stop_in_);
    if (song == kSongNone || song >= kSongSequenced) return;
    last_song_ = song;
    bgm_.prepare(song, true);
}

void SoundSystem::prepare_music(int song) {
    if (!open_ || song == kSongNone) return;
    if (song < kSongSequenced) {
        bgm_.prepare(song, true);
        return;
    }
    const size_t n = static_cast<size_t>(song - kSongSequenced);
    if (n >= kSequenceBody - kSequenceHeader || song == sequence_song_) return;
    SoundBank bank;
    Sequence notes;
    std::string err;
    if (!bank.load(*game_, toc_, kSequenceHeader + n, kSequenceBody + n, err) || !notes.load(*game_, toc_, kSequenceNotes + n, err)) {
        log_error("sound: song %d: %s", song, err.c_str());
        return;
    }
    std::lock_guard<std::mutex> lock(mu_);
    synth_.set_bank(kSequencePort, nullptr);
    sequence_bank_ = std::move(bank);
    sequence_ = std::move(notes);
    sequence_song_ = song;
}

void SoundSystem::start_music() {
    if (wanted_ < kSongSequenced) {
        bgm_.play(wanted_, true);
        return;
    }
    prepare_music(wanted_);
    if (wanted_ != sequence_song_) return;
    std::lock_guard<std::mutex> lock(mu_);
    synth_.set_bank(kSequencePort, &sequence_bank_);   // also sets the channels back
    synth_.set_port(kSequencePort, static_cast<uint16_t>(kSequenceVolume * (kFullMusicVolume * music15_ / 15) / kFullMusicVolume), kSequenceVoices);
    reverb_.clear();
    sequence_.start(kSequencePort);
}

// A sequence ends at once: its voices are cut and the effect volume goes to 0.
void SoundSystem::stop_music() {
    bgm_.stop();
    std::lock_guard<std::mutex> lock(mu_);
    sequence_.stop();
    synth_.all_off(kSequencePort);
}

void SoundSystem::set_levels(int music15, int effects15) {
    const int m = std::clamp(music15, 0, 15);
    music15_ = m;
    bgm_.set_volume(static_cast<uint16_t>(kFullMusicVolume * m / 15));
    // FUN_001E0930: 0.4 x a factor of the exhaust part (0.9 .. 1), cut to a whole step of the option; 0.95 stands for all of them.
    ambience_.set_volume(static_cast<uint16_t>(kFullMusicVolume * static_cast<int>(static_cast<float>(m) * 0.4f * 0.95f) / 15));
    effects15_ = std::clamp(effects15, 0, 15);
    if (race_ports_) set_ports(static_cast<uint16_t>(kFullPortVolume * effects15_ / 15));
}

void SoundSystem::set_ports(uint16_t volume) {
    std::lock_guard<std::mutex> lock(mu_);
    for (int p = 0; p < Synth::kPorts; ++p) {
        if (p != kSequencePort) synth_.set_port(p, volume, kMaxPortVoices);
    }
}

// FUN_001E0D50: special rivals have their own song; rain and the second bad weather have their own song, otherwise one of three; day and night differ.
int SoundSystem::race_song(const RaceSetup& s) const {
    switch (s.mark) {
    case 3: return 0x10;
    case 9: return 0x11;
    case 10:
    case 11:
    case 12: return 0x15;
    case 13: return 0x14;
    case 14: return 0x13;
    case 15: return 0x12;
    default: break;
    }
    const uint32_t night = s.night ? 1u : 0u;
    uint32_t va = 0x3D5738u + 3u * night + s.pick % 3u;
    if (s.car.weather == 1 || s.car.weather == 4) va = 0x3D5740u + night;
    if (s.car.weather == 2 || s.car.weather == 5) va = 0x3D5748u + night;
    uint8_t b = 0xFF;
    std::string err;
    if (!cardb::elf_read(*game_, va, &b, 1, err)) return kSongNone;
    return b == 0xFF ? kSongNone : b;
}

// FUN_001E0C40: table of 0x40 bytes per course, 0x20 per time of day, 8 per kind of weather. The first word of an entry is heard
// while driving, the second one while the menu of the START button is open (FUN_001E06B0).
int SoundSystem::race_ambience(const RaceSetup& s, bool paused) const {
    static constexpr int kWeather[6] = {0, 1, 1, 2, 3, 3};
    const int c = s.course == 7 || s.course == 8 ? 12 : s.course <= 6 ? std::max(s.course, 0) : std::min(s.course - 2, 11);   // 12: silent
    const uint32_t va = 0x3D5760u + static_cast<uint32_t>(0x40 * c + (s.night ? 0x20 : 0) + 8 * kWeather[std::clamp(s.car.weather, 0, 5)] + (paused ? 4 : 0));
    uint8_t b = 0xFF;
    std::string err;
    if (!cardb::elf_read(*game_, va, &b, 1, err)) return kSongNone;
    return b == 0xFF ? kSongNone : b;
}

void SoundSystem::race_begin(const RaceSetup& setup) {
    if (!open_) return;
    music(kSongNone, kRaceFadeOut);
    ambience_.stop();
    race_song_ = race_song(setup);
    race_ambience_ = race_ambience(setup, false);
    pause_ambience_ = race_ambience(setup, true);
    bgm_.prepare(race_song_, true);
    ambience_.prepare(race_ambience_, true);
    {
        std::lock_guard<std::mutex> lock(mu_);
        car_.detach(synth_);
        car_ready_ = false;
    }
    CarSound next;
    std::string err;
    if (!next.load(*game_, toc_, setup.car, err)) {
        log_error("sound: car: %s", err.c_str());
        return;
    }
    std::lock_guard<std::mutex> lock(mu_);
    car_ = std::move(next);
    car_.attach(synth_);
    car_ready_ = true;
}

void SoundSystem::race_tick(int64_t n, const game::CarPhysicsState& st, const game::CarSpec& spec, const Listener& cam) {
    if (!open_) return;
    if (n == 0) {
        race_ports_ = true;
        set_ports(static_cast<uint16_t>(kFullPortVolume * effects15_ / 15));
    }
    if (n == 32 || n == 92 || n == 152) cue(kCueCount);   // 3, 2, 1 (FUN_001F8800)
    if (n == 210) cue(kCueGo);
    if (n == 0) music(race_song_, 0, kRaceMusicStart);
    if (n == kRaceAmbienceTick) {
        if (race_ambience_ != kSongNone) ambience_.play(race_ambience_, true);
        if (log_) log_info("sound: ambience %d", race_ambience_);
    }
    if (!car_ready_) return;
    std::lock_guard<std::mutex> lock(mu_);
    seat_ = cam.seat;
    car_.step(synth_, st, spec, cam);
}

void SoundSystem::tunnel(bool inside) {
    if (!open_) return;
    std::lock_guard<std::mutex> lock(mu_);
    if (tunnel_ < 0) {
        reverb_.clear();
        tunnel_ = 0;
    }
    const int before = tunnel_;
    tunnel_ = std::clamp(tunnel_ + (inside ? kTunnelStep : -kTunnelStep), 0, kTunnelVolume);
    if (log_ && (before == 0) != (tunnel_ == 0)) log_info("sound: tunnel %s", tunnel_ == 0 ? "left" : "entered");
}

void SoundSystem::race_pause(bool on) {
    if (!open_) return;
    bgm_.set_paused(on);
    const int song = on ? pause_ambience_ : race_ambience_;
    if (song != kSongNone) ambience_.play(song, true);
    else ambience_.stop();
    if (log_) log_info("sound: race %s, ambience %d", on ? "stands still" : "goes on", song);
    if (!car_ready_) return;
    std::lock_guard<std::mutex> lock(mu_);
    if (on) car_.detach(synth_);
    else car_.attach(synth_);   // from silence
}

void SoundSystem::race_end() {
    if (!open_) return;
    music(kSongNone);
    stop_in_ = -1;
    stop_music();
    ambience_.stop();
    std::lock_guard<std::mutex> lock(mu_);
    car_.detach(synth_);
    car_ready_ = false;
    tunnel_ = -1;
}

void SoundSystem::cue(int program) { effect(program, kCueNote); }

void SoundSystem::effect(int program, int note) {
    if (!open_) return;
    std::lock_guard<std::mutex> lock(mu_);
    synth_.program(kCuePort, 0, program);
    synth_.note_on(kCuePort, 0, note, race_ports_ ? kCueVelocity : kCueVelocity * effects15_ / 15);
}

void SoundSystem::loop_cue(int program, bool on) {
    if (!open_) return;
    constexpr int kChannel = 1;   // beside the short cues
    std::lock_guard<std::mutex> lock(mu_);
    if (!on) {
        synth_.note_off(kCuePort, kChannel, kCueNote);
        return;
    }
    synth_.program(kCuePort, kChannel, program);
    synth_.note_on(kCuePort, kChannel, kCueNote, race_ports_ ? kCueVelocity : kCueVelocity * effects15_ / 15);
}

bool SoundSystem::effect_playing() {
    std::lock_guard<std::mutex> lock(mu_);
    return open_ && synth_.active(kCuePort) > 0;
}

void SoundSystem::effects_stop() {
    std::lock_guard<std::mutex> lock(mu_);
    synth_.all_off(kCuePort);
}

void SoundSystem::thunder(int volume) {
    if (!open_) return;
    std::lock_guard<std::mutex> lock(mu_);
    synth_.program(kCuePort, 0, seat_ ? 0x11 : 0x10);
    synth_.note_on(kCuePort, 0, kCueNote, volume * effects15_ / 15);
    if (log_) log_info("sound: thunder %d", volume);
}

void SoundSystem::mix(int16_t* out, size_t frames) {
    acc_.assign(frames * AudioOut::kChannels, 0);
    bgm_.mix(acc_.data(), frames);
    ambience_.mix(acc_.data(), frames);
    std::lock_guard<std::mutex> lock(mu_);
    // The unit runs all the time on a course with tunnels, so that its echoes are there at the first step of the volume.
    const bool effect = sequence_.playing() || tunnel_ >= 0;
    const int volume = sequence_.playing() ? kEffectVolume : std::max(tunnel_, 0);
    if (effect) effect_.assign(frames * AudioOut::kChannels, 0);
    synth_.mix(acc_.data(), effect ? effect_.data() : nullptr, frames, &sequence_);
    if (effect) {
        for (size_t i = 0; i < effect_.size(); i += 2) {
            int32_t l = 0, r = 0;
            reverb_.step(effect_[i], effect_[i + 1], l, r);
            acc_[i] += (l * volume) >> 15;
            acc_[i + 1] += (r * volume) >> 15;
        }
    }
    const size_t n = std::min(acc_.size(), movie_.size() - movie_read_);
    for (size_t i = 0; i < acc_.size(); ++i) {
        // The movie's PCM does not pass the voices' volumes: it is added as it is.
        const int32_t v = apply_volume(std::clamp(acc_[i], -32768, 32767), kMasterVolume);
        out[i] = static_cast<int16_t>(std::clamp(v + (i < n ? movie_[movie_read_ + i] : 0), -32768, 32767));
    }
    movie_read_ += n;
    if (fixed_step_) return;
    // After a stall (a slow disk) the device has played silence and the ticks are caught up: the movie's sound would stay behind its
    // picture from then on. What the queue never needed during a second is dropped, but for the lead the movie scene keeps.
    movie_low_ = std::min(movie_low_, movie_.size() - movie_read_);
    movie_mixed_ += acc_.size();
    if (movie_mixed_ < static_cast<size_t>(AudioOut::kRate) * AudioOut::kChannels) return;
    if (movie_low_ > kMovieLead + kMovieSlack) {
        const size_t drop = (movie_low_ - kMovieLead) / AudioOut::kChannels * AudioOut::kChannels;
        movie_read_ += drop;
        if (log_) log_info("sound: movie %.0f ms behind, caught up", static_cast<double>(drop) / AudioOut::kChannels * 1000.0 / AudioOut::kRate);
    }
    movie_low_ = SIZE_MAX;
    movie_mixed_ = 0;
}

}  // namespace audio
