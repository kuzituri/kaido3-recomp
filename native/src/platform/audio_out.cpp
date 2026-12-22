#include "platform/audio_out.h"

#include <algorithm>
#include <utility>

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

void SDLCALL AudioOut::on_need(void* self, SDL_AudioStream* stream, int additional, int total) {
    (void)stream;
    (void)total;
    auto* a = static_cast<AudioOut*>(self);
    constexpr size_t kBlock = 480;
    size_t need = static_cast<size_t>(std::max(additional, 0)) / (kChannels * sizeof(int16_t));
    while (need > 0) {
        const size_t n = std::min(need, kBlock);
        a->block_.resize(n * kChannels);
        a->pull_(a->block_.data(), n);
        a->push(a->block_.data(), n);
        need -= n;
    }
}

bool AudioOut::open(bool device, const std::string& dump_path, Pull pull, std::string& err) {
    pull_ = std::move(pull);
    if (!dump_path.empty()) {
        dump_.open(dump_path, std::ios::binary | std::ios::trunc);
        if (!dump_) {
            err = "cannot write " + dump_path;
            return false;
        }
        write_wav_header(dump_);
    }
    open_ = true;
    if (device) {
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            err = std::string("SDL_InitSubSystem(audio) failed: ") + SDL_GetError();
            return false;
        }
        SDL_AudioSpec spec{};
        spec.format = SDL_AUDIO_S16;
        spec.channels = kChannels;
        spec.freq = kRate;
        stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, pull_ ? &AudioOut::on_need : nullptr, this);
        if (!stream_) {
            err = std::string("SDL_OpenAudioDeviceStream failed: ") + SDL_GetError();
            return false;
        }
        SDL_ResumeAudioStreamDevice(stream_);
    }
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
    if (stream_) {  // first: its thread writes the dump
        SDL_DestroyAudioStream(stream_);
        stream_ = nullptr;
    }
    if (dump_.is_open()) {
        const uint64_t data_bytes = frames_pushed_ * kChannels * sizeof(int16_t);
        dump_.seekp(4);
        put_u32(dump_, static_cast<uint32_t>(36 + data_bytes));
        dump_.seekp(40);
        put_u32(dump_, static_cast<uint32_t>(data_bytes));
        dump_.close();
    }
    open_ = false;
}
