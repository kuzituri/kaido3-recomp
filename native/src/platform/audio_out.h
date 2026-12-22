#pragma once
// Audio output: 48 kHz, 16-bit, stereo. With a pull function the playback device's thread asks for the frames it needs;
// without one the frames are pushed (fixed-step runs, 800 per logic tick). The SDL3 playback stream is optional (--no-audio, or
// fixed-step runs without --audio). The WAV dump (--audio-dump) records exactly the frames that were pulled or pushed.
#include <cstdint>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

#include <SDL3/SDL_audio.h>

class AudioOut {
public:
    static constexpr int kRate = 48000;
    static constexpr int kChannels = 2;

    using Pull = std::function<void(int16_t* frames, size_t frame_count)>;  // fills interleaved stereo frames

    ~AudioOut();

    // device: open the SDL playback stream. dump_path: WAV file to write (empty = none).
    // pull: called from the device's thread for every block it plays; empty = push().
    bool open(bool device, const std::string& dump_path, Pull pull, std::string& err);
    // Queues interleaved stereo frames (L, R) to the device and to the dump.
    void push(const int16_t* frames, size_t frame_count);
    // Writes the WAV header and closes the dump and the device.
    void close();

    uint64_t frames_pushed() const { return frames_pushed_; }
    bool has_device() const { return stream_ != nullptr; }

private:
    static void SDLCALL on_need(void* self, SDL_AudioStream* stream, int additional, int total);

    Pull pull_;
    std::vector<int16_t> block_;
    SDL_AudioStream* stream_ = nullptr;
    std::ofstream dump_;
    uint64_t frames_pushed_ = 0;
    bool open_ = false;
};
