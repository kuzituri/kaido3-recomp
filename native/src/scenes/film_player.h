#pragma once
// Sequential PSS film player (screen 0x35 and NEW GAME): plays a list of films one after the other with fade-in/out and START skip.
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "render/renderer.h"
#include "scenes/film_clip.h"
#include "scenes/scene.h"
#include "vfs/file_source.h"

namespace garage {

class FilmPlayer {
public:
    void open(const IFileSource& game, std::vector<std::string> paths, int64_t from);
    // Returns true when the last film has ended or was skipped (or no film could be opened).
    bool tick(Renderer& r, int64_t L, bool start_pressed);
    int black(int64_t shown) const;
    bool movie(MoviePass& out, int64_t shown) const;
    void close(Renderer& r);
    bool active() const { return active_; }

private:
    bool open_next(int64_t from);

    const IFileSource* game_ = nullptr;
    std::vector<std::string> paths_;
    size_t index_ = 0;
    std::unique_ptr<FilmClip> clip_;
    bool active_ = false;
    int64_t from_ = 0;
    int64_t skip_ = -1;
    uint64_t pushed_ = 0;
    std::vector<int16_t> pcm_;
};

}  // namespace garage
