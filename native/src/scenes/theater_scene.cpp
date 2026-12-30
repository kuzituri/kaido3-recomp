#include "scenes/theater_scene.h"

#include <algorithm>

#include "audio/sound_system.h"
#include "formats/car_db.h"
#include "input/pad_state.h"
#include "platform/log.h"
#include "scenes/mode_select_scene.h"
#include "scenes/theater_art.h"
#include "ui/gs_draw.h"

namespace theater {
namespace {

constexpr uint32_t kFileTable = 0x3B1B84;   // 8 bytes a file: its name first

// "\\MOV\\MV0\\00_OP.PSS;1" as the path of a file source.
bool film_path(const IFileSource& game, int file, std::string& path, std::string& err) {
    uint8_t p[4], name[32] = {};
    if (!cardb::elf_read(game, kFileTable + 8u * static_cast<uint32_t>(file), p, sizeof p, err)) return false;
    const uint32_t va = p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24;
    if (!cardb::elf_read(game, va, name, sizeof name, err)) return false;
    path.clear();
    for (size_t i = name[0] == '\\' ? 1 : 0; i < sizeof name && name[i] != 0 && name[i] != ';'; ++i) path += name[i] == '\\' ? '/' : static_cast<char>(name[i]);
    return true;
}

constexpr uint64_t kSoundPerTick = 800, kSoundLead = 1600;   // stereo frames, as in MovieScene

}  // namespace

bool TheaterScene::load(Renderer& r, std::string& err) {
    if (!TheaterArt::load(*kit_, *game_, err)) return false;
    if (!r.create_render_target(Renderer::kTargetW, Renderer::kTargetH, fb_, err)) return false;
    out_ = r.output_target();
    renderer_ = &r;
    return true;
}

void TheaterScene::unload(Renderer& r) {
    if (film_) film_->close(r);
    film_.reset();
    r.release_texture(fb_);
    renderer_ = nullptr;
}

void TheaterScene::start(int64_t first_label) {
    now_.open(first_label);
    log_of_ = {};
    log_of_.keep(first_label - 1, now_);
}

void TheaterScene::back_from_battle(int64_t first_label) {
    now_.back_from_battle(first_label);
    log_of_ = {};
    log_of_.keep(first_label - 1, now_);
}

int64_t TheaterScene::shown() const { return static_cast<int64_t>(clock_) - modesel::kDisplayLag + modesel::kLabelOfTick; }

void TheaterScene::open_film() {
    std::string err;
    film_ = std::make_unique<FilmClip>();
    film_from_ = now_.leave + kFadeOut + film_delay();
    film_skip_ = -1;
    film_pushed_ = 0;
    std::string path;
    if (!film_path(*game_, film_file(now_.films.cursor), path, err) || !film_->open(*game_, path.c_str(), err)) {
        log_error("theater: %s: %s", path.c_str(), err.c_str());
        film_.reset();
        return;
    }
    if (log_) log_info("theater: film %s from label %lld", path.c_str(), static_cast<long long>(film_from_));
}

void TheaterScene::close_film(int64_t L) {
    if (film_) film_->close(*renderer_);
    film_.reset();
    now_.back_to_films(L + film_back_delay());
    if (log_) log_info("theater: end of the film at label %lld", static_cast<long long>(L));
}

void TheaterScene::film_tick(int64_t L) {
    if (!film_) {   // it could not be read
        if (L >= now_.leave + kFadeOut) close_film(L);
        return;
    }
    if (film_skip_ < 0 && L >= film_from_ && (pad().triggered & pad::kStart) != 0)
        film_skip_ = L - std::max<int64_t>(kFilmFade - (L - film_from_), 0);   // in the fade-in it turns back from where it is
    const int64_t local = shown() - film_from_;
    if (local < 0) return;
    std::string err;
    const int picture = static_cast<int>(local / 2);
    bool good = film_->decode_to(*renderer_, picture, err);
    film_->release_before(*renderer_, picture);
    const uint64_t target = static_cast<uint64_t>(local + 1) * kSoundPerTick + kSoundLead;
    if (good && film_pushed_ < target) {
        const size_t n = static_cast<size_t>(target - film_pushed_);
        pcm_.assign(n * AudioOut::kChannels, 0);
        good = film_->add_sound(pcm_.data(), n, err);
        audio::sound().movie(pcm_.data(), n);
        film_pushed_ = target;
    }
    if (!good) log_error("theater: %s", err.c_str());
    if (!good || (film_->ended() && picture >= film_->decoded()) || (film_skip_ >= 0 && shown() - film_skip_ > kFilmFade)) close_film(L);
}

void TheaterScene::tick() {
    using Event = Theater::Event;
    const int64_t L = static_cast<int64_t>(clock_) + modesel::kLabelOfTick;
    audio::SoundSystem& s = audio::sound();
    now_.update(L);
    if (now_.leave >= 0) {
        if (now_.to_film) film_tick(L);
        log_of_.keep(L, now_);
        return;
    }
    if (now_.page == Theater::Page::kEffects && now_.playing >= 0 && !s.effect_playing()) now_.playing = -1;
    const Event e = now_.tick(L, pad().triggered);
    log_of_.keep(L, now_);
    if (e == Event::kNone) return;
    if (log_) log_info("theater: press at label %lld: event %d, page %d, item %d", static_cast<long long>(L), static_cast<int>(e), static_cast<int>(now_.page),
                       now_.page == Theater::Page::kMenu ? now_.item : now_.list().cursor);
    switch (e) {
    case Event::kNone: break;
    case Event::kMove: s.cue(audio::kCueMove); break;
    case Event::kBlocked: s.cue(audio::kCueBlocked); break;
    case Event::kOk: s.cue(audio::kCueOk); break;
    case Event::kLeave: s.cue(now_.item == Theater::kExit && (pad().triggered & (pad::kCross | pad::kCircle)) != 0 ? audio::kCueOk : audio::kCueCancel); break;
    case Event::kCancel:
        if (now_.page == Theater::Page::kEffects) s.effects_stop();
        now_.playing = -1;
        s.cue(audio::kCueCancel);
        break;
    case Event::kFilm:
        s.cue(audio::kCueOk);
        open_film();
        break;
    case Event::kPlaySong:   // also the one that plays, from its start
        s.music(audio::kSongNone);
        s.music(song_of(now_.playing));
        break;
    case Event::kStopSong: s.music(audio::kSongNone); break;
    case Event::kPlayEffect: {
        int program = 0, note = 0;
        effect_of(now_.playing, program, note);
        s.effects_stop();
        s.effect(program, note);
        break;
    }
    case Event::kEffectMove:
    case Event::kEffectBlocked:
        s.effects_stop();
        s.cue(e == Event::kEffectMove ? audio::kCueMove : audio::kCueBlocked);
        break;
    }
}

void TheaterScene::draw_gs(GsBatch& gs, uint64_t frame) {
    std::vector<GsDraw> list;
    GsDraw clear;
    clear.clear = true;
    clear.target = &fb_;
    list.push_back(clear);
    const int64_t L = static_cast<int64_t>(frame) - modesel::kDisplayLag + modesel::kLabelOfTick;
    TheaterArt::draw(*kit_, L, log_of_.at(L), fb_, list);
    for (const GsDraw& d : list) emit_draw(d, gs);
    const float W = static_cast<float>(Renderer::kTargetW), H = static_cast<float>(Renderer::kTargetH);   // as HomeScene
    const GsVertex t1[3] = {{0, 0, 0, 0, 128, 128, 128, 128, 32}, {W, 0, 1, 0, 128, 128, 128, 128, 32}, {0, H, 0, 1, 128, 128, 128, 128, 32}};
    const GsVertex t2[3] = {{W, 0, 1, 0, 128, 128, 128, 128, 32}, {0, H, 0, 1, 128, 128, 128, 128, 32}, {W, H, 1, 1, 128, 128, 128, 128, 32}};
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t1);
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t2);
}

bool TheaterScene::movie(MoviePass& out) const {
    const int64_t local = shown() - film_from_;
    if (!film_ || local < 0) return false;
    const GpuTexture* p = film_->picture(static_cast<int>(local / 2));
    if (p == nullptr) return false;
    out.active = true;
    out.a = out.b = p;
    return true;
}

int TheaterScene::film_black() const {
    const int64_t local = shown() - film_from_;
    if (!film_ || local < 0) return 0;
    const int64_t out = film_skip_ >= 0 ? shown() - film_skip_ : 0;
    return modesel::skip_fade_alpha(static_cast<int>(std::min<int64_t>(film_skip_ >= 0 && shown() >= film_skip_ ? std::max<int64_t>(out, kFilmFade - local) : kFilmFade - local, kFilmFade)));
}

}  // namespace theater
