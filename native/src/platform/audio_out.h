#pragma once
// Movie audio output: 48 kHz, 16-bit, stereo. Frames are pushed in step with the 60 Hz logic tick.
// The SDL3 playback stream is optional (--no-audio, or fixed-step runs without --audio). The WAV dump
// (--audio-dump) records exactly the frames that were pushed, whether or not a device is open.
#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

#include <SDL3/SDL_audio.h>

class AudioOut {
public:
    static constexpr int kRate = 48000;
    static constexpr int kChannels = 2;

    ~AudioOut();

    // device: open the SDL playback stream. dump_path: WAV file to write (empty = none).
    bool open(bool device, const std::string& dump_path, std::string& err);
    // Queues interleaved stereo frames (L, R) to the device and to the dump.
    void push(const int16_t* frames, size_t frame_count);
    // Writes the WAV header and closes the dump and the device.
    void close();

    uint64_t frames_pushed() const { return frames_pushed_; }
    bool has_device() const { return stream_ != nullptr; }

private:
    SDL_AudioStream* stream_ = nullptr;
    std::ofstream dump_;
    uint64_t frames_pushed_ = 0;
    bool open_ = false;
};
