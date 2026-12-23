#include "scenes/movie_scene.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <limits>

#include "audio/sound_system.h"
#include "platform/log.h"
#include "scenes/load_waits.h"

namespace {

constexpr const char* kOpeningPath = "MOV/MV0/00_OP.PSS";
constexpr const char* kTitlePath = "MOV/MV0/01_TITLE.PSS";
constexpr int kPictureW = 640;
constexpr int kPictureH = 448;
constexpr int kFirstFrame = 960;         // 00_OP picture 0; frames before it belong to the boot scene
static_assert(kFirstFrame == MovieScene::kStartFrame, "MovieScene::kStartFrame must match kFirstFrame");
// Times of PCSX2_ref (opening_movie.md section 12).
constexpr int kOpeningLast = 6449;       // last 00_OP local frame (+-3): picture 3224 even rows, black odd
constexpr int kTitleLast = 1869;         // last 01_TITLE local frame: picture 934 odd rows, black even
int title_offset() { return static_cast<int>(load_waits::frames(6501, kOpeningLast + 1)); }  // 01_TITLE picture 0 relative to the cycle start
// 00_OP start to the next 00_OP start
int cycle_period() { return static_cast<int>(load_waits::frames(8403, title_offset() + kTitleLast + 1)); }
constexpr int kClipLead = 4;             // a clip is opened this many ticks before its first frame
constexpr size_t kAudioHeaderBytes = 0x28;  // SShd (0x00) and SSbd (0x20) container header
constexpr size_t kAudioBlockBytes = 1024;   // 512 bytes per channel, L then R
constexpr size_t kAudioBlockFrames = 256;   // stereo frames per block
constexpr size_t kAudioFramesPerTick = AudioOut::kRate / 60;  // 800
constexpr int kSoundOverlap = 50;                             // ticks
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

// Which pictures a frame shows: the picture for the even output rows (A) and the odd rows (B), or black.
struct FramePictures {
    bool a_black = false;
    bool b_black = false;
    int a = 0;
    int b = 0;
};

FramePictures pictures_of(int kind_is_title, int local) {
    FramePictures p;
    if (kind_is_title == 0) {
        if (local == kOpeningLast) {  // transition: the last picture on the even rows, black on the odd rows
            p.a = local / 2;
            p.b_black = true;
            return p;
        }
        const int k = local / 2;
        p.a = k;
        p.b = (local % 2 == 1) ? k + 1 : k;  // odd frames: even rows k, odd rows k + 1 (compose_title.py)
        return p;
    }
    if (local == kTitleLast) {  // transition: black on the even rows, the last picture on the odd rows
        p.a_black = true;
        p.b = (local - 1) / 2;
        return p;
    }
    p.a = local / 2;
    p.b = std::max(local - 1, 0) / 2;  // odd rows lag one field (compose_title.py)
    return p;
}

}  // namespace

MovieScene::~MovieScene() = default;

MovieScene::Slot MovieScene::slot_at(int f) {
    Slot s;
    const int d = f - kFirstFrame;
    if (d < 0) return s;
    const int c = d / cycle_period();
    const int o = d % cycle_period();
    if (o <= kOpeningLast) {
        s.visible = true;
        s.kind = Kind::kOpening;
        s.start = kFirstFrame + c * cycle_period();
        s.local = o;
    } else if (o >= title_offset() && o <= title_offset() + kTitleLast) {
        s.visible = true;
        s.kind = Kind::kTitle;
        s.start = kFirstFrame + c * cycle_period() + title_offset();
        s.local = o - title_offset();
    }
    return s;
}

bool MovieScene::is_title_frame(int f) {
    const Slot s = slot_at(f);
    if (s.visible) return s.kind == Kind::kTitle;
    const int d = f - kFirstFrame;
    if (d < 0) return false;
    return d % cycle_period() > title_offset();  // black after the title: the title is the last clip
}

int MovieScene::clip_start(size_t n) {
    const int base = kFirstFrame + static_cast<int>(n / 2) * cycle_period();
    return (n % 2 == 0) ? base : base + title_offset();
}

uint64_t MovieScene::audio_device_start(int start) {
    return static_cast<uint64_t>(start - kFirstFrame) * kAudioFramesPerTick;
}

MovieScene::Clip* MovieScene::clip_for(int start) const {
    for (const auto& c : clips_) {
        if (c->start == start) return c.get();
    }
    return nullptr;
}

bool MovieScene::load(Renderer& r, std::string& err) {
    renderer_ = &r;
    const std::vector<uint8_t> black(static_cast<size_t>(kPictureW) * kPictureH * 4, 0);
    if (!r.create_texture(kPictureW, kPictureH, black.data(), black_, err)) return false;
    log_info("movie: attract cycle %s, %s (frame %d + n * %d)", kOpeningPath, kTitlePath, kFirstFrame, cycle_period());
    return true;
}

void MovieScene::retire_clip(Clip& c) {
    demux_bytes_ += c.demux.bytes_read();
    for (Picture& p : c.pictures) renderer_->release_texture(p.tex);
    c.pictures.clear();
}

void MovieScene::unload(Renderer& r) {
    for (auto& c : clips_) retire_clip(*c);
    clips_.clear();
    r.release_texture(black_);
    renderer_ = nullptr;
}

const GpuTexture* MovieScene::find(const Clip& c, int picture) {
    for (const Picture& p : c.pictures) {
        if (p.index == picture) return &p.tex;
    }
    return nullptr;
}

void MovieScene::release_before(Clip& c, int picture) {
    while (!c.pictures.empty() && c.pictures.front().index < picture) {
        renderer_->release_texture(c.pictures.front().tex);
        c.pictures.pop_front();
    }
}

bool MovieScene::open_clip(size_t n, std::string& err) {
    auto c = std::make_unique<Clip>();
    c->kind = (n % 2 == 0) ? Kind::kOpening : Kind::kTitle;
    c->start = clip_start(n);
    const char* path = (c->kind == Kind::kOpening) ? kOpeningPath : kTitlePath;
    c->last_local = (c->kind == Kind::kOpening) ? kOpeningLast : kTitleLast;
    c->audio_start = audio_device_start(c->start);
    // Both sounds are a little longer than the time to the next film, which cuts them. Without the loading times the end of the
    // old one goes on under the new one.
    c->audio_end = audio_device_start(clip_start(n + 1)) + static_cast<uint64_t>(load_waits::frames(0, kSoundOverlap)) * kAudioFramesPerTick;
    if (!c->demux.open(*game_, path, err)) return false;
    if (!c->decoder.open(err)) return false;
    log_info("movie: clip %s opened at frame %d (audio device frame %llu)", path, c->start,
             static_cast<unsigned long long>(c->audio_start));
    clips_.push_back(std::move(c));
    return true;
}

bool MovieScene::take_pictures(Clip& c, std::string& err) {
    std::vector<uint8_t> rgba;
    while (c.decoder.pop(rgba)) {
        if (c.decoder.width() != kPictureW || c.decoder.height() != kPictureH) {
            err = "movie: unexpected picture size";
            return false;
        }
        GpuTexture tex;
        if (!renderer_->create_texture(kPictureW, kPictureH, rgba.data(), tex, err)) return false;
        c.pictures.push_back(Picture{c.decoded, tex});
        ++c.decoded;
        ++decoded_total_;
    }
    return true;
}

bool MovieScene::decode_to(Clip& c, int picture, std::string& err) {
    while (c.decoded <= picture && !c.video_eof) {
        std::vector<uint8_t> es;
        if (!c.demux.next_video(es, err)) {
            if (!err.empty()) return false;
            c.video_eof = true;
            if (!c.decoder.finish(err)) return false;
            return take_pictures(c, err);
        }
        if (!c.decoder.feed(es.data(), es.size(), err)) return false;
        if (!take_pictures(c, err)) return false;
    }
    return true;
}

bool MovieScene::audio_feed(Clip& c, const std::vector<uint8_t>& payload, std::string& err) {
    size_t i = 0;
    while (i < payload.size()) {
        if (!c.header_done) {
            const size_t take = std::min(kAudioHeaderBytes - c.hdr.size(), payload.size() - i);
            c.hdr.insert(c.hdr.end(), payload.begin() + static_cast<std::ptrdiff_t>(i),
                         payload.begin() + static_cast<std::ptrdiff_t>(i + take));
            i += take;
            if (c.hdr.size() < kAudioHeaderBytes) break;
            // native/docs/FORMATS.md section 8.3: codec 1 (16-bit PCM LE), 48 kHz, 2 channels, 512-byte interleave.
            if (std::memcmp(c.hdr.data(), "SShd", 4) != 0 || std::memcmp(c.hdr.data() + 0x20, "SSbd", 4) != 0) {
                err = "movie: audio container magic not found";
                return false;
            }
            if (le32(&c.hdr[8]) != 1 || le32(&c.hdr[12]) != AudioOut::kRate || le32(&c.hdr[16]) != 2 ||
                le32(&c.hdr[20]) != 512) {
                err = "movie: unexpected audio format (expected PCM16 48 kHz stereo, 512-byte interleave)";
                return false;
            }
            c.body_left = le32(&c.hdr[0x24]);
            c.header_done = true;
            continue;
        }
        if (c.body_left == 0) break;
        const size_t take = std::min<size_t>(c.body_left, payload.size() - i);
        for (size_t n = 0; n < take; ++n) {
            c.block.push_back(payload[i + n]);
            if (c.block.size() == kAudioBlockBytes) {
                for (size_t f = 0; f < kAudioBlockFrames; ++f) {
                    const uint8_t* l = &c.block[f * 2];
                    const uint8_t* r = &c.block[512 + f * 2];
                    c.pcm.push_back(static_cast<int16_t>(l[0] | (l[1] << 8)));
                    c.pcm.push_back(static_cast<int16_t>(r[0] | (r[1] << 8)));
                }
                c.block.clear();
            }
        }
        c.body_left -= static_cast<uint32_t>(take);
        i += take;
    }
    return true;
}

bool MovieScene::fill_pcm(Clip& c, size_t frames, std::string& err) {
    while (c.pcm.size() < frames * AudioOut::kChannels && !c.audio_eof) {
        std::vector<uint8_t> payload;
        if (!c.demux.next_audio(payload, err)) {
            if (!err.empty()) return false;
            c.audio_eof = true;
            break;
        }
        if (!audio_feed(c, payload, err)) return false;
    }
    return true;
}

bool MovieScene::push_audio(int frame, std::string& err) {
    // Device timeline: frames pushed up to this tick plus the prime, so the device never runs dry. Each device
    // frame is the sum of the clips whose audio covers it.
    const uint64_t target = static_cast<uint64_t>(frame - kFirstFrame + 1) * kAudioFramesPerTick + kAudioPrimeFrames;
    std::vector<int16_t> buf;
    while (true) {
        const uint64_t pos = audio_pushed_;
        if (pos >= target) break;
        uint64_t stop = target;
        for (const auto& c : clips_) {
            if (c->audio_start > pos) stop = std::min(stop, c->audio_start);
            else if (pos < c->audio_end) stop = std::min(stop, c->audio_end);
        }
        const size_t n = static_cast<size_t>(stop - pos);
        buf.assign(n * AudioOut::kChannels, 0);
        for (const auto& c : clips_) {
            if (pos < c->audio_start || pos >= c->audio_end) continue;
            if (!fill_pcm(*c, n, err)) return false;
            const size_t samples = std::min(n * AudioOut::kChannels, c->pcm.size());
            for (size_t i = 0; i < samples; ++i) buf[i] = static_cast<int16_t>(std::clamp(buf[i] + c->pcm[i], -32768, 32767));
            c->pcm.erase(c->pcm.begin(), c->pcm.begin() + static_cast<std::ptrdiff_t>(samples));
        }
        audio::sound().movie(buf.data(), n);
        audio_pushed_ += n;
    }
    return true;
}

void MovieScene::tick() {
    ++ticks_;
    const int f = current_frame();
    if (f < kFirstFrame || failed_ || !renderer_) return;

    std::string err;
    while (clip_start(next_clip_) - kClipLead <= f) {
        if (!open_clip(next_clip_, err)) {
            log_error("movie: %s", err.c_str());
            failed_ = true;
            return;
        }
        ++next_clip_;
    }

    const Slot s = slot_at(f);
    if (s.visible) {
        Clip* c = clip_for(s.start);
        const FramePictures p = pictures_of(s.kind == Kind::kTitle ? 1 : 0, s.local);
        int need = -1;
        int first = std::numeric_limits<int>::max();
        if (!p.a_black) { need = std::max(need, p.a); first = std::min(first, p.a); }
        if (!p.b_black) { need = std::max(need, p.b); first = std::min(first, p.b); }
        const uint64_t t0 = now_ns();
        const bool ok = c && decode_to(*c, need, err);
        const uint64_t dt = now_ns() - t0;
        decode_ns_ += dt;
        decode_max_ns_ = std::max(decode_max_ns_, dt);
        ++decode_calls_;
        if (!c || !ok) {
            log_error("movie: %s", c ? err.c_str() : "clip not open");
            failed_ = true;
            return;
        }
        release_before(*c, first);
    }

    if (!push_audio(f, err)) {
        log_error("movie: %s", err.c_str());
        failed_ = true;
        return;
    }

    // Clips whose video and audio are over are released (the device has passed their audio end).
    const uint64_t pos = audio_pushed_;
    for (size_t i = 0; i < clips_.size();) {
        Clip& c = *clips_[i];
        const bool video_over = f > c.start + c.last_local + kClipLead;
        const bool audio_over = pos >= c.audio_end || (c.audio_eof && c.pcm.empty());
        if (video_over && audio_over) {
            retire_clip(c);
            clips_.erase(clips_.begin() + static_cast<std::ptrdiff_t>(i));
        } else {
            ++i;
        }
    }
}

bool MovieScene::movie(MoviePass& out) const {
    const Slot s = slot_at(current_frame());
    if (!s.visible) return false;
    const Clip* c = clip_for(s.start);
    if (!c) return false;
    const FramePictures p = pictures_of(s.kind == Kind::kTitle ? 1 : 0, s.local);
    const GpuTexture* a = p.a_black ? &black_ : find(*c, p.a);
    const GpuTexture* b = p.b_black ? &black_ : find(*c, p.b);
    if (!a || !b) return false;
    out.active = true;
    out.a = a;
    out.b = b;
    return true;
}

void MovieScene::report() const {
    const double calls = static_cast<double>(decode_calls_);
    uint64_t demux = demux_bytes_;
    for (const auto& c : clips_) demux += c->demux.bytes_read();
    log_info("movie: %llu pictures decoded, decode %.2f ms avg / %.2f ms max per call (%llu calls), "
             "audio frames pushed %llu, demux bytes %llu",
             static_cast<unsigned long long>(decoded_total_), calls > 0 ? decode_ns_ / 1e6 / calls : 0.0,
             decode_max_ns_ / 1e6, static_cast<unsigned long long>(decode_calls_),
             static_cast<unsigned long long>(audio_pushed_), static_cast<unsigned long long>(demux));
}
