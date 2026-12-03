#include "platform/audio_out.h"

#include <SDL3/SDL_init.h>

namespace {

void put_u32(std::ofstream& f, uint32_t v) {
    const char b[4] = {static_cast<char>(v & 0xff), static_cast<char>((v >> 8) & 0xff),
                       static_cast<char>((v >> 16) & 0xff), static_cast<char>((v >> 24) & 0xff)};
    f.write(b, 4);
}

void put_u16(std::ofstream& f, uint16_t v) {
    const char b[2] = {static_cast<char>(v & 0xff), static_cast<char>((v >> 8) & 0xff)};
    f.write(b, 2);
}

// 44-byte canonical WAV header with data size 0; close() patches the two size fields.
void write_wav_header(std::ofstream& f) {
    f.write("RIFF", 4);
    put_u32(f, 36);
    f.write("WAVE", 4);
    f.write("fmt ", 4);
    put_u32(f, 16);
    put_u16(f, 1);  // PCM
    put_u16(f, AudioOut::kChannels);
    put_u32(f, AudioOut::kRate);
    put_u32(f, AudioOut::kRate * AudioOut::kChannels * 2);
    put_u16(f, AudioOut::kChannels * 2);
    put_u16(f, 16);
    f.write("data", 4);
    put_u32(f, 0);
}

}  // namespace

AudioOut::~AudioOut() { close(); }

bool AudioOut::open(bool device, const std::string& dump_path, std::string& err) {
    if (device) {
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            err = std::string("SDL_InitSubSystem(audio) failed: ") + SDL_GetError();
            return false;
        }
        SDL_AudioSpec spec{};
        spec.format = SDL_AUDIO_S16;
        spec.channels = kChannels;
        spec.freq = kRate;
        stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        if (!stream_) {
            err = std::string("SDL_OpenAudioDeviceStream failed: ") + SDL_GetError();
            return false;
        }
        SDL_ResumeAudioStreamDevice(stream_);
    }
    if (!dump_path.empty()) {
        dump_.open(dump_path, std::ios::binary | std::ios::trunc);
        if (!dump_) {
            err = "cannot write " + dump_path;
            return false;
        }
        write_wav_header(dump_);
    }
    open_ = true;
    return true;
}

void AudioOut::push(const int16_t* frames, size_t frame_count) {
    if (!open_ || frame_count == 0) return;
    const size_t bytes = frame_count * kChannels * sizeof(int16_t);
    if (stream_) SDL_PutAudioStreamData(stream_, frames, static_cast<int>(bytes));
    if (dump_.is_open()) dump_.write(reinterpret_cast<const char*>(frames), static_cast<std::streamsize>(bytes));
    frames_pushed_ += frame_count;
}

void AudioOut::close() {
    if (dump_.is_open()) {
        const uint64_t data_bytes = frames_pushed_ * kChannels * sizeof(int16_t);
        dump_.seekp(4);
        put_u32(dump_, static_cast<uint32_t>(36 + data_bytes));
        dump_.seekp(40);
        put_u32(dump_, static_cast<uint32_t>(data_bytes));
        dump_.close();
    }
    if (stream_) {
        SDL_DestroyAudioStream(stream_);
        stream_ = nullptr;
    }
    open_ = false;
}
