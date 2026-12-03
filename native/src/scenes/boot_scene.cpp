#include "scenes/boot_scene.h"

#include <set>

#include "formats/tim2.h"
#include "render/renderer.h"
#include "scenes/boot_timeline.h"

namespace {

constexpr int kPictureW = 320;
constexpr int kPictureH = 448;

}  // namespace

bool BootScene::load(Renderer& r, std::string& err) {
    if (!toc_.load(*game_, err)) return false;

    // Decode each picture the timeline needs once: the fade is applied per sprite in the shader.
    std::set<int> needed;
    for (const BootScreen& s : kBootScreens) {
        if (s.toc_left >= 0) needed.insert(s.toc_left);
        if (s.toc_right >= 0) needed.insert(s.toc_right);
    }
    for (int index : needed) {
        std::vector<uint8_t> data;
        if (!toc_.read_entry(*game_, static_cast<size_t>(index), data, err)) {
            err = "BUILD.TOC entry " + std::to_string(index) + ": " + err;
            return false;
        }
        std::vector<Tim2Picture> pics;
        if (!tim2_parse(data, pics, err) || pics.empty()) {
            err = "BUILD.TOC entry " + std::to_string(index) + ": " + (err.empty() ? "no pictures" : err);
            return false;
        }
        std::vector<uint8_t> rgba;
        if (!tim2_decode_rgba(data, pics[0], rgba, err)) {
            err = "BUILD.TOC entry " + std::to_string(index) + ": " + err;
            return false;
        }
        if (pics[0].width != kPictureW || pics[0].height != kPictureH) {
            err = "BUILD.TOC entry " + std::to_string(index) + ": unexpected picture size";
            return false;
        }
        GpuTexture tex;
        if (!r.create_texture(kPictureW, kPictureH, rgba.data(), tex, err)) return false;
        pictures_[index] = tex;
    }
    return true;
}

void BootScene::unload(Renderer& r) {
    for (auto& entry : pictures_) r.release_texture(entry.second);
    pictures_.clear();
}

void BootScene::tick() {
    ++ticks_;
    if (current_frame() >= kBootMovieFrame) finished = true;  // the movie is the next milestone
}

void BootScene::draw(SpriteBatch& batch) {
    const int frame = current_frame();
    if (frame < 0) return;
    const int screen = boot_screen_at_frame(frame);
    if (screen < 0) return;  // black
    const BootScreen& s = kBootScreens[screen];
    if (s.toc_left < 0) return;  // screen not reconstructed yet (A): black

    const float k = fade_level(screen, frame);
    if (k <= 0.0f) return;
    const Color tint{k, k, k, 1.0f};  // fade = colour multiply; the picture is opaque
    batch.draw(pictures_.at(s.toc_left), 0.0f, 0.0f, kPictureW, kPictureH, tint, false);
    batch.draw(pictures_.at(s.toc_right), static_cast<float>(kPictureW), 0.0f, kPictureW, kPictureH, tint, false);
}
