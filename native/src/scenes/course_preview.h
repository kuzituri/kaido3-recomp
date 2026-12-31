#pragma once
// Preview film of the course lists and option pages of TEST RUN (tune_up.md 9.4): MOV\MV2\<course>_D.PSS by day, _N.PSS by
// night, 288 x 400 at 30 pictures per second, repeated without end. It lies between the base (part 15) and the plates of the
// backdrop 19603, whose entry sequence uncovers it. The films have no sound (the audio stream is not read).
// A thread reads and decodes, so a slow disc never holds a frame: a late picture moves the start of the film instead.
#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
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
    // Fixed-step runs wait for every picture, so that their frames do not depend on the speed of the disc.
    static inline bool wait_for_pictures = false;

    CoursePreview() = default;
    CoursePreview(const CoursePreview&) = delete;
    CoursePreview& operator=(const CoursePreview&) = delete;
    ~CoursePreview() {
        {
            std::lock_guard<std::mutex> lock(m_);
            quit_ = true;
        }
        cv_.notify_all();
        if (thread_.joinable()) thread_.join();
    }

    // Called for every drawn label: opens the film of the shown course and decodes up to the picture of label L.
    void update(Renderer& r, const IFileSource& game, const TestRunView& v, int64_t L) {
        const int under = v.screen == kScreenPopup ? v.base : v.screen;
        const bool active = v.mode == TestMode::kTest && (under == kScreenList || under == kScreenOption);
        const int night = (under == kScreenOption && v.list < kListLong) ? v.night : 0;
        update(r, game, active, v.mode == TestMode::kBlack, v.list, night, v.list_first, L);
    }

    // Generic interface for screens that show a course preview film (GO PASS 0x0B).
    void update(Renderer& r, const IFileSource& game, bool active, bool black, int course, int night, int64_t first_L, int64_t L) {
        if (black) return;   // the fades keep the film
        if (!active) {
            close(r);
            return;
        }
        if (course < 0 || course >= kListCourses) {
            close(r);
            return;
        }
        const int key = course * 2 + (night ? 1 : 0);
        if (key != key_) {
            const bool first = key_ < 0;
            key_ = key;   // the old picture stays until the first one of the new film is there
            // FIT: disc and decoder start-up of PCSX2_ref (it varies by a few labels). Picture 0 stands still until then.
            start_ = first ? first_L + load_waits::frames(kFirstRun + load_waits::film_delay) : L + load_waits::frames(kChangeRun + load_waits::film_delay);
            next_ = 0;
            request(&game, key);
        }
        const int64_t want = std::max<int64_t>(L - start_, 0) / 2;
        Picture p;
        bool have = false;
        while (next_ <= want && take(p)) {
            have = true;
            ++next_;
        }
        if (next_ <= want) start_ = std::max(start_, L - 2 * next_);   // not decoded yet: it is due from now on
        std::string err;
        if (have && !upload(r, p, err)) log_error("course preview: %s", err.c_str());
        if (!have && failed() && tex_.w) {   // no picture of another course
            r.release_texture(tex_);
            tex_ = {};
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
        if (key_ >= 0) request(nullptr, -1);
        if (tex_.w) r.release_texture(tex_);
        tex_ = {};
        key_ = -1;
    }

private:
    static constexpr int kX = 353;               // FUN_00367250 (the film's left edge; its top is line 0)
    static constexpr int64_t kFirstRun = 8;      // FIT
    static constexpr int64_t kChangeRun = 17;    // FIT

    static constexpr size_t kAhead = 6;          // pictures decoded ahead

    struct Picture {
        std::vector<uint8_t> px;
        int w = 0, h = 0;
    };
    struct Film {
        PssDemuxer demux;
        Mpeg2Decoder decoder;
    };

    // Drops the pictures of the old film and gives the thread a new one (game = nullptr: none).
    void request(const IFileSource* game, int key) {
        {
            std::lock_guard<std::mutex> lock(m_);
            queue_.clear();
            game_ = game;
            job_ = key;
            ++serial_;
            failed_ = false;
        }
        if (game && !thread_.joinable()) thread_ = std::thread(&CoursePreview::worker, this);
        cv_.notify_all();
    }

    bool failed() {
        std::lock_guard<std::mutex> lock(m_);
        return failed_ && queue_.empty();
    }

    bool take(Picture& p) {
        std::unique_lock<std::mutex> lock(m_);
        if (wait_for_pictures) cv_.wait(lock, [this] { return !queue_.empty() || failed_; });
        if (queue_.empty()) return false;
        p = std::move(queue_.front());
        queue_.pop_front();
        lock.unlock();
        cv_.notify_all();
        return true;
    }

    void worker() {
        uint64_t serial = 0;
        std::unique_lock<std::mutex> lock(m_);
        for (;;) {
            cv_.wait(lock, [&] { return quit_ || serial_ != serial; });
            if (quit_) return;
            serial = serial_;
            const IFileSource* game = game_;
            const int key = job_;
            if (!game) continue;
            lock.unlock();
            std::string err;
            const bool ok = play(*game, key, serial, err);
            lock.lock();
            if (!ok && serial_ == serial) {
                failed_ = true;
                log_error("course preview: %s", err.c_str());
                cv_.notify_all();
            }
        }
    }

    // Decodes the film again and again until another one is asked for. False = error.
    bool play(const IFileSource& game, int key, uint64_t serial, std::string& err) {
        // Courses in the order of the lists (FUN_0031A9B0 gives the film number of a course).
        static constexpr const char* kNames[kListCourses] = {"HAKO", "HIRO", "HARU", "AKAG", "URAR", "ROKK", "KUSA", "IROH", "ZAOO", "ASOO",
                                                             "HOKK", "TOUK", "USUI", "MYOU", "HAPP", "YOKO", "OHNI", "KIRI", "OHRU"};
        const std::string path = std::string("MOV/MV2/") + kNames[key / 2] + (key & 1 ? "_N.PSS" : "_D.PSS");
        for (;;) {
            Film film;
            if (!film.demux.open(game, path, err) || !film.decoder.open(err)) return false;
            bool seen = false;
            for (bool eof = false; !eof;) {
                std::vector<uint8_t> es;
                if (film.demux.next_video(es, err)) {
                    if (!film.decoder.feed(es.data(), es.size(), err)) return false;
                } else {
                    if (!err.empty()) return false;
                    eof = true;
                    if (!film.decoder.finish(err)) return false;
                }
                Picture p;
                while (film.decoder.pop(p.px)) {
                    seen = true;
                    p.w = film.decoder.width();
                    p.h = film.decoder.height();
                    std::unique_lock<std::mutex> lock(m_);
                    cv_.wait(lock, [&] { return quit_ || serial_ != serial || queue_.size() < kAhead; });
                    if (quit_ || serial_ != serial) return true;
                    queue_.push_back(std::move(p));
                    lock.unlock();
                    cv_.notify_all();
                    p = Picture{};
                }
                std::lock_guard<std::mutex> lock(m_);
                if (quit_ || serial_ != serial) return true;
            }
            if (!seen) {
                err = "no pictures in " + path;
                return false;
            }
        }
    }

    // The frame with the picture at its place.
    bool upload(Renderer& r, const Picture& p, std::string& err) {
        const int w = std::min(p.w, Renderer::kTargetW - kX);
        height_ = std::min(p.h, Renderer::kTargetH);
        stage_.assign(static_cast<size_t>(Renderer::kTargetW) * Renderer::kTargetH * 4, 0);
        for (int y = 0; y < height_; ++y)
            std::copy_n(&p.px[static_cast<size_t>(y) * p.w * 4], static_cast<size_t>(w) * 4,
                        &stage_[(static_cast<size_t>(y) * Renderer::kTargetW + kX) * 4]);
        GpuTexture t;
        if (!r.create_texture(Renderer::kTargetW, Renderer::kTargetH, stage_.data(), t, err)) return false;
        if (tex_.w) r.release_texture(tex_);
        tex_ = t;
        return true;
    }

    // Shared with the thread, under m_.
    std::mutex m_;
    std::condition_variable cv_;
    std::deque<Picture> queue_;
    const IFileSource* game_ = nullptr;
    int job_ = -1;
    uint64_t serial_ = 0;
    bool failed_ = false;
    bool quit_ = false;
    std::thread thread_;

    GpuTexture tex_{};      // the frame with the picture at its place
    std::vector<uint8_t> stage_;
    int height_ = 0;
    int key_ = -1;          // list * 2 + night, -1 = closed
    int64_t start_ = 0;     // label at which picture 0 starts to run
    int64_t next_ = 0;      // pictures taken since the film was opened
};

}  // namespace garage
