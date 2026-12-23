#pragma once
// Preview film of the course lists and option pages of TEST RUN (tune_up.md 9.4): MOV\MV2\<course>_D.PSS by day, _N.PSS by
// night, 288 x 400 at 30 pictures per second, repeated without end. It lies between the base (part 15) and the plates of the
// backdrop 19603, whose entry sequence uncovers it. The films have no sound (the audio stream is not read).
#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "formats/mpeg2_decoder.h"
#include "formats/pss.h"
#include "platform/log.h"
#include "render/renderer.h"
#include "scenes/test_run_state.h"
#include "ui/gs_draw.h"

namespace garage {

class CoursePreview {
public:
    // Called for every drawn label: opens the film of the shown course and decodes up to the picture of label L.
    void update(Renderer& r, const IFileSource& game, const TestRunView& v, int64_t L) {
        const int under = v.screen == kScreenPopup ? v.base : v.screen;
        if (v.mode == TestMode::kBlack) return;   // the fades keep the film
        if (v.mode != TestMode::kTest || (under != kScreenList && under != kScreenOption)) {
            close(r);
            return;
        }
        // The list always shows the day; the option page follows its TIME row.
        const int key = v.list * 2 + (under == kScreenOption && v.list < kListLong ? v.night : 0);
        if (key != key_) {
            const bool first = key_ < 0;
            close(r);
            key_ = key;
            // FIT: disc and decoder start-up of PCSX2_ref (it varies by a few labels). Picture 0 stands still until then.
            start_ = first ? v.list_first + kFirstRun : L + kChangeRun;
            std::string err;
            if (!open(game, err)) fail(err);
        }
        if (!film_) return;
        const int64_t want = std::max<int64_t>(L - start_, 0) / 2;
        std::string err;
        while (next_ <= want) {
            const int64_t before = next_;
            if (!step(r, game, want, err)) {
                fail(err);
                return;
            }
            if (next_ == before && ended_twice_) return;   // a film without pictures
        }
    }

    // The picture for TestRunArt::backdrop. False = none.
    bool picture(const GpuTexture& fb, GsDraw& d) const {
        if (!tex_.w) return false;
        d = GsDraw{};
        d.prim = 6;
        d.tme = true;
        d.field_copy = true;   // drawn before the field copy, like the 3D layers
        d.target = &fb;
        d.tex = &tex_;
        const int32_t x0 = kX * 16 - 8, x1 = Renderer::kTargetW * 16 - 8, y0 = -8, y1 = height_ * 16 - 8;
        d.verts = {GsVtx{x0, y0, x0 + 8, 0, 128, 128, 128, 128}, GsVtx{x1, y1, x1 + 8, height_ * 16, 128, 128, 128, 128}};
        return true;
    }

    void close(Renderer& r) {
        film_.reset();
        if (tex_.w) r.release_texture(tex_);
        tex_ = {};
        key_ = -1;
    }

private:
    static constexpr int kX = 353;               // FUN_00367250 (the film's left edge; its top is line 0)
    static constexpr int64_t kFirstRun = 8;      // FIT
    static constexpr int64_t kChangeRun = 17;    // FIT

    struct Film {
        PssDemuxer demux;
        Mpeg2Decoder decoder;
        bool eof = false;
    };

    bool open(const IFileSource& game, std::string& err) {
        film_ = std::make_unique<Film>();
        next_ = 0;
        pictures_seen_ = false;
        ended_twice_ = false;
        return open_file(game, err);
    }
    bool open_file(const IFileSource& game, std::string& err) {
        // Courses in the order of the lists (FUN_0031A9B0 gives the film number of a course).
        static constexpr const char* kNames[kListCourses] = {"HAKO", "HIRO", "HARU", "AKAG", "URAR", "ROKK", "KUSA", "IROH", "ZAOO", "ASOO",
                                                             "HOKK", "TOUK", "USUI", "MYOU", "HAPP", "YOKO", "OHNI", "KIRI", "OHRU"};
        const std::string path = std::string("MOV/MV2/") + kNames[key_ / 2] + (key_ & 1 ? "_N.PSS" : "_D.PSS");
        return film_->demux.open(game, path, err) && film_->decoder.open(err);
    }

    bool step(Renderer& r, const IFileSource& game, int64_t want, std::string& err) {
        std::vector<uint8_t> px;
        while (film_->decoder.pop(px)) {
            pictures_seen_ = true;
            const int64_t index = next_++;
            if (index < want) continue;   // late: only the picture of this label is uploaded
            GpuTexture t;
            const int w = std::min(film_->decoder.width(), Renderer::kTargetW - kX);
            height_ = std::min(film_->decoder.height(), Renderer::kTargetH);
            stage_.assign(static_cast<size_t>(Renderer::kTargetW) * Renderer::kTargetH * 4, 0);
            for (int y = 0; y < height_; ++y)
                std::copy_n(&px[static_cast<size_t>(y) * film_->decoder.width() * 4], static_cast<size_t>(w) * 4,
                            &stage_[(static_cast<size_t>(y) * Renderer::kTargetW + kX) * 4]);
            if (!r.create_texture(Renderer::kTargetW, Renderer::kTargetH, stage_.data(), t, err)) return false;
            if (tex_.w) r.release_texture(tex_);
            tex_ = t;
            return true;
        }
        if (film_->eof) {   // from the start again
            if (!pictures_seen_) {
                ended_twice_ = true;
                return true;
            }
            pictures_seen_ = false;
            film_ = std::make_unique<Film>();
            return open_file(game, err);
        }
        std::vector<uint8_t> es;
        if (film_->demux.next_video(es, err)) return film_->decoder.feed(es.data(), es.size(), err);
        if (!err.empty()) return false;
        film_->eof = true;
        return film_->decoder.finish(err);
    }

    void fail(const std::string& err) {
        log_error("course preview: %s", err.c_str());
        film_.reset();
    }

    std::unique_ptr<Film> film_;
    GpuTexture tex_{};      // the frame with the picture at its place
    std::vector<uint8_t> stage_;
    int height_ = 0;
    int key_ = -1;          // list * 2 + night, -1 = closed
    int64_t start_ = 0;     // label at which picture 0 starts to run
    int64_t next_ = 0;      // pictures taken from the decoder since start_
    bool pictures_seen_ = false;
    bool ended_twice_ = false;
};

}  // namespace garage
