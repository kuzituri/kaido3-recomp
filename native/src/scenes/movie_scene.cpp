#include "scenes/movie_scene.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "platform/log.h"

namespace {

constexpr const char* kMoviePath = "MOV/MV0/00_OP.PSS";
constexpr int kPictureW = 640;
constexpr int kPictureH = 448;
constexpr size_t kAudioHeaderBytes = 0x28;  // SShd (0x00) and SSbd (0x20) container header
constexpr size_t kAudioBlockBytes = 1024;   // 512 bytes per channel, L then R
constexpr size_t kAudioBlockFrames = 256;   // stereo frames per block
constexpr size_t kAudioFramesPerTick = AudioOut::kRate / 60;  // 800
constexpr size_t kAudioPrimeFrames = 1600;                    // queued ahead of the first tick

uint32_t le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

uint64_t now_ns() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

}  // namespace

MovieScene::~MovieScene() = default;

bool MovieScene::load(Renderer& r, std::string& err) {
    renderer_ = &r;
    if (!demux_.open(*game_, kMoviePath, err)) return false;
    if (!decoder_.open(err)) return false;
    if (!audio_.open(options_.audio_device, options_.audio_dump, err)) return false;
    const std::vector<uint8_t> black(static_cast<size_t>(kPictureW) * kPictureH * 4, 0);
    if (!r.create_texture(kPictureW, kPictureH, black.data(), black_, err)) return false;
    log_info("movie: %s, decoder mpeg2video, audio device %s%s%s", kMoviePath,
             options_.audio_device ? "on" : "off", options_.audio_dump.empty() ? "" : ", dump ",
             options_.audio_dump.c_str());
    return true;
}

void MovieScene::unload(Renderer& r) {
    audio_.close();
    decoder_.close();
    r.release_texture(black_);
    for (Picture& p : pictures_) r.release_texture(p.tex);
    pictures_.clear();
    renderer_ = nullptr;
}

const GpuTexture* MovieScene::find(int picture) const {
    for (const Picture& p : pictures_) {
        if (p.index == picture) return &p.tex;
    }
    return nullptr;
}

void MovieScene::release_before(int picture) {
    while (!pictures_.empty() && pictures_.front().index < picture) {
        renderer_->release_texture(pictures_.front().tex);
        pictures_.pop_front();
    }
}

bool MovieScene::take_pictures(std::string& err) {
    std::vector<uint8_t> rgba;
    while (decoder_.pop(rgba)) {
        if (decoder_.width() != kPictureW || decoder_.height() != kPictureH) {
            err = "movie: unexpected picture size";
            return false;
        }
        GpuTexture tex;
        if (!renderer_->create_texture(kPictureW, kPictureH, rgba.data(), tex, err)) return false;
        pictures_.push_back(Picture{decoded_, tex});
        ++decoded_;
    }
    return true;
}

bool MovieScene::decode_to(int picture, std::string& err) {
    while (decoded_ <= picture && !video_eof_) {
        std::vector<uint8_t> es;
        if (!demux_.next_video(es, err)) {
            if (!err.empty()) return false;
            video_eof_ = true;
            if (!decoder_.finish(err)) return false;
            return take_pictures(err);
        }
        if (!decoder_.feed(es.data(), es.size(), err)) return false;
        if (!take_pictures(err)) return false;
    }
    return true;
}

bool MovieScene::audio_feed(const std::vector<uint8_t>& payload, std::string& err) {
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
                    const uint8_t* r = &block_[512 + f * 2];
                    pcm_.push_back(static_cast<int16_t>(l[0] | (l[1] << 8)));
                    pcm_.push_back(static_cast<int16_t>(r[0] | (r[1] << 8)));
                }
                block_.clear();
            }
        }
        body_left_ -= static_cast<uint32_t>(take);
        i += take;
    }
    return true;
}

bool MovieScene::fill_pcm(size_t frames, std::string& err) {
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

bool MovieScene::push_audio(int frame, std::string& err) {
    // Frames queued after this tick: the tick's 800 frames plus the prime, so the device never runs dry.
    const size_t target = static_cast<size_t>(frame - kMovieFirstFrame + 1) * kAudioFramesPerTick + kAudioPrimeFrames;
    const size_t pushed = static_cast<size_t>(audio_.frames_pushed());
    if (target <= pushed) return true;
    const size_t want = target - pushed;
    if (!fill_pcm(want, err)) return false;
    const size_t avail = std::min(want, pcm_.size() / AudioOut::kChannels);
    if (avail == 0) return true;
    std::vector<int16_t> buf(avail * AudioOut::kChannels);
    std::copy(pcm_.begin(), pcm_.begin() + static_cast<std::ptrdiff_t>(buf.size()), buf.begin());
    pcm_.erase(pcm_.begin(), pcm_.begin() + static_cast<std::ptrdiff_t>(buf.size()));
    audio_.push(buf.data(), avail);
    return true;
}

void MovieScene::tick() {
    ++ticks_;
    const int f = current_frame();
    if (f < kMovieFirstFrame || failed_ || !renderer_) return;

    std::string err;
    if (f <= kMovieTransitionFrame) {
        const int k = (f - kMovieFirstFrame) / 2;
        const int need = (f % 2 == 1) ? k + 1 : k;
        const uint64_t t0 = now_ns();
        const bool ok = decode_to(need, err);
        const uint64_t dt = now_ns() - t0;
        decode_ns_ += dt;
        decode_max_ns_ = std::max(decode_max_ns_, dt);
        ++decode_calls_;
        if (!ok) {
            log_error("movie: %s", err.c_str());
            failed_ = true;
            return;
        }
        release_before(k);
    }
    if (!push_audio(f, err)) {
        log_error("movie: %s", err.c_str());
        failed_ = true;
    }
}

bool MovieScene::movie(MoviePass& out) const {
    const int f = current_frame();
    if (f == kMovieTransitionFrame) {
        const GpuTexture* a = find(kMovieTransitionPicture);
        if (!a) return false;
        out.active = true;
        out.a = a;
        out.b = &black_;
        out.weave = true;
        return true;
    }
    if (f < kMovieFirstFrame || f > kMovieLastFrame) return false;
    const int k = (f - kMovieFirstFrame) / 2;
    const GpuTexture* a = find(k);
    if (!a) return false;
    const bool weave = (f % 2) == 1;  // odd vsync: row weave of k and k+1 (compose_movie.py)
    const GpuTexture* b = weave ? find(k + 1) : nullptr;
    out.active = true;
    out.a = a;
    out.b = b ? b : a;
    out.weave = weave && b != nullptr;
    return true;
}

void MovieScene::report() const {
    const double calls = static_cast<double>(decode_calls_);
    log_info("movie: %d pictures decoded, decode %.2f ms avg / %.2f ms max per call (%llu calls), "
             "audio frames pushed %llu, demux bytes %llu",
             decoded_, calls > 0 ? decode_ns_ / 1e6 / calls : 0.0, decode_max_ns_ / 1e6,
             static_cast<unsigned long long>(decode_calls_),
             static_cast<unsigned long long>(audio_.frames_pushed()),
             static_cast<unsigned long long>(demux_.bytes_read()));
}
