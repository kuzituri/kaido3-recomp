#include "scenes/film_clip.h"

#include <algorithm>
#include <cstring>

#include "platform/audio_out.h"  // rate and channels

namespace {

constexpr size_t kAudioHeaderBytes = 0x28;  // SShd (0x00) and SSbd (0x20) container header
constexpr size_t kAudioBlockBytes = 1024;   // 512 bytes per channel, L then R
constexpr size_t kAudioBlockFrames = 256;   // stereo frames per block

uint32_t le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

}  // namespace

bool FilmClip::open(const IFileSource& game, const std::string& path, std::string& err) {
    return demux_.open(game, path, err) && decoder_.open(err);
}

void FilmClip::close(Renderer& r) {
    for (Picture& p : pictures_) r.release_texture(p.tex);
    pictures_.clear();
}

const GpuTexture* FilmClip::picture(int index) const {
    for (const Picture& p : pictures_) {
        if (p.index == index) return &p.tex;
    }
    return nullptr;
}

void FilmClip::release_before(Renderer& r, int index) {
    while (!pictures_.empty() && pictures_.front().index < index) {
        r.release_texture(pictures_.front().tex);
        pictures_.pop_front();
    }
}

bool FilmClip::take_pictures(Renderer& r, std::string& err) {
    std::vector<uint8_t> rgba;
    while (decoder_.pop(rgba)) {
        if (decoder_.width() != kWidth || decoder_.height() != kHeight) {
            err = "movie: unexpected picture size";
            return false;
        }
        GpuTexture tex;
        if (!r.create_texture(kWidth, kHeight, rgba.data(), tex, err)) return false;
        pictures_.push_back(Picture{decoded_, tex});
        ++decoded_;
    }
    return true;
}

bool FilmClip::decode_to(Renderer& r, int index, std::string& err) {
    while (decoded_ <= index && !video_eof_) {
        std::vector<uint8_t> es;
        if (!demux_.next_video(es, err)) {
            if (!err.empty()) return false;
            video_eof_ = true;
            if (!decoder_.finish(err)) return false;
            return take_pictures(r, err);
        }
        if (!decoder_.feed(es.data(), es.size(), err)) return false;
        if (!take_pictures(r, err)) return false;
    }
    return true;
}

bool FilmClip::audio_feed(const std::vector<uint8_t>& payload, std::string& err) {
    size_t i = 0;
    while (i < payload.size()) {
        if (!header_done_) {
            const size_t take = std::min(kAudioHeaderBytes - hdr_.size(), payload.size() - i);
            hdr_.insert(hdr_.end(), payload.begin() + static_cast<std::ptrdiff_t>(i),
                         payload.begin() + static_cast<std::ptrdiff_t>(i + take));
            i += take;
            if (hdr_.size() < kAudioHeaderBytes) break;
            // native/docs/FORMATS.md section 8.3: codec 1 (16-bit PCM LE), 48 kHz, 2 channels, 512-byte interleave.
            if (std::memcmp(hdr_.data(), "SShd", 4) != 0 || std::memcmp(hdr_.data() + 0x20, "SSbd", 4) != 0) {
                err = "movie: audio container magic not found";
                return false;
            }
            if (le32(&hdr_[8]) != 1 || le32(&hdr_[12]) != AudioOut::kRate || le32(&hdr_[16]) != 2 ||
                le32(&hdr_[20]) != 512) {
                err = "movie: unexpected audio format (expected PCM16 48 kHz stereo, 512-byte interleave)";
                return false;
            }
            body_left_ = le32(&hdr_[0x24]);
            header_done_ = true;
            continue;
        }
        if (body_left_ == 0) break;
        const size_t take = std::min<size_t>(body_left_, payload.size() - i);
        for (size_t n = 0; n < take; ++n) {
            block_.push_back(payload[i + n]);
            if (block_.size() == kAudioBlockBytes) {
                for (size_t f = 0; f < kAudioBlockFrames; ++f) {
                    const uint8_t* l = &block_[f * 2];
                    const uint8_t* right = &block_[512 + f * 2];
                    pcm_.push_back(static_cast<int16_t>(l[0] | (l[1] << 8)));
                    pcm_.push_back(static_cast<int16_t>(right[0] | (right[1] << 8)));
                }
                block_.clear();
            }
        }
        body_left_ -= static_cast<uint32_t>(take);
        i += take;
    }
    return true;
}

bool FilmClip::fill_pcm(size_t frames, std::string& err) {
    while (pcm_.size() < frames * AudioOut::kChannels && !audio_eof_) {
        std::vector<uint8_t> payload;
        if (!demux_.next_audio(payload, err)) {
            if (!err.empty()) return false;
            audio_eof_ = true;
            break;
        }
        if (!audio_feed(payload, err)) return false;
    }
    return true;
}

bool FilmClip::add_sound(int16_t* out, size_t frames, std::string& err) {
    if (!fill_pcm(frames, err)) return false;
    const size_t samples = std::min(frames * AudioOut::kChannels, pcm_.size());
    for (size_t i = 0; i < samples; ++i) out[i] = static_cast<int16_t>(std::clamp(out[i] + pcm_[i], -32768, 32767));
    pcm_.erase(pcm_.begin(), pcm_.begin() + static_cast<std::ptrdiff_t>(samples));
    return true;
}
