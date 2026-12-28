#include "scenes/film_player.h"

#include <algorithm>
#include <utility>

#include "audio/sound_system.h"
#include "platform/audio_out.h"
#include "platform/log.h"
#include "scenes/load_waits.h"
#include "scenes/mode_select_scene.h"

namespace garage {
namespace {

constexpr int kFilmFade = 30;
constexpr uint64_t kSoundPerTick = 800, kSoundLead = 1600;   // stereo frames, as in TheaterScene

}  // namespace

void FilmPlayer::open(const IFileSource& game, std::vector<std::string> paths, int64_t from) {
    game_ = &game;
    paths_ = std::move(paths);
    index_ = 0;
    active_ = true;
    open_next(from);
}

bool FilmPlayer::open_next(int64_t from) {
    clip_.reset();
    from_ = from;
    skip_ = -1;
    pushed_ = 0;
    while (game_ && index_ < paths_.size()) {
        const std::string& path = paths_[index_];
        auto clip = std::make_unique<FilmClip>();
        std::string err;
        if (!clip->open(*game_, path, err)) {
            log_error("film: %s: %s", path.c_str(), err.c_str());
            ++index_;
            continue;
        }
        clip_ = std::move(clip);
        log_info("film: %s from label %lld", path.c_str(), static_cast<long long>(from));
        return true;
    }
    return false;
}

void FilmPlayer::close(Renderer& r) {
    if (clip_) {
        clip_->close(r);
        clip_.reset();
    }
    paths_.clear();
    index_ = 0;
    active_ = false;
    skip_ = -1;
    pushed_ = 0;
}

bool FilmPlayer::tick(Renderer& r, int64_t L, bool start_pressed) {
    if (!active_) return false;
    const int64_t shown = L - modesel::kDisplayLag;
    if (!clip_) {
        active_ = false;
        log_info("film: ended");
        return true;
    }
    if (skip_ < 0 && L >= from_ && start_pressed) {
        skip_ = L - std::max<int64_t>(kFilmFade - (L - from_), 0);
    }
    const int64_t local = shown - from_;
    if (local < 0) return false;
    std::string err;
    const int picture = static_cast<int>(local / 2);
    bool good = clip_->decode_to(r, picture, err);
    clip_->release_before(r, picture);
    const uint64_t target = static_cast<uint64_t>(local + 1) * kSoundPerTick + kSoundLead;
    if (good && pushed_ < target) {
        const size_t n = static_cast<size_t>(target - pushed_);
        pcm_.assign(n * AudioOut::kChannels, 0);
        good = clip_->add_sound(pcm_.data(), n, err);
        audio::sound().movie(pcm_.data(), n);
        pushed_ = target;
    }
    if (!good) log_error("film: %s", err.c_str());
    if (!good || (clip_->ended() && picture >= clip_->decoded()) ||
        (skip_ >= 0 && shown - skip_ > kFilmFade)) {
        clip_->close(r);
        clip_.reset();
        ++index_;
        if (open_next(L + load_waits::frames(24, 1))) return false;
        paths_.clear();
        index_ = 0;
        active_ = false;
        log_info("film: ended");
        return true;
    }
    return false;
}

int FilmPlayer::black(int64_t shown) const {
    const int64_t local = shown - from_;
    if (!clip_ || local < 0) return 128;
    const int64_t out = skip_ >= 0 ? shown - skip_ : 0;
    const int64_t fade = skip_ >= 0 && shown >= skip_ ? std::max<int64_t>(out, kFilmFade - local)
                                                      : kFilmFade - local;
    return modesel::skip_fade_alpha(static_cast<int>(std::min<int64_t>(fade, kFilmFade)));
}

bool FilmPlayer::movie(MoviePass& out, int64_t shown) const {
    const int64_t local = shown - from_;
    if (!clip_ || local < 0) return false;
    const GpuTexture* p = clip_->picture(static_cast<int>(local / 2));
    if (p == nullptr) return false;
    out.active = true;
    out.a = out.b = p;
    return true;
}

}  // namespace garage
