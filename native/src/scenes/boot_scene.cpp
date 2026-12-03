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
    if (!load_scene_.load(r, toc_, *game_, err)) return false;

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
    load_scene_.unload(r);
    for (auto& entry : pictures_) r.release_texture(entry.second);
    pictures_.clear();
}

void BootScene::tick() {
    ++ticks_;
    if (current_frame() >= kBootMovieFrame) finished = true;  // the movie is the next milestone
}

void BootScene::draw_gs(GsBatch& gs) {
    const int frame = current_frame();
    if (frame < 0) return;
    if (boot_screen_at_frame(frame) == kLoadScreenIndex) load_scene_.draw(frame, gs);
}

void BootScene::draw(SpriteBatch& batch) {
    const int frame = current_frame();
    if (frame < 0) return;
    const int screen = boot_screen_at_frame(frame);
    if (screen < 0) return;  // black
    const BootScreen& s = kBootScreens[screen];
    if (s.toc_left < 0) return;  // screen not reconstructed yet (A): black

    // The fade is the GS MODULATE of compose_boot.py, done per output row in the pixel shader.
    const BootModulate m = boot_modulate(screen, frame);
    const Modulate mod{static_cast<float>(m.even), static_cast<float>(m.odd)};
    const Color white{};  // colour is not used by the boot screens: the modulate does the fade
    batch.draw(pictures_.at(s.toc_left), 0.0f, 0.0f, kPictureW, kPictureH, white, false, 0.0f, 0.0f, 1.0f,
               1.0f, mod);
    batch.draw(pictures_.at(s.toc_right), static_cast<float>(kPictureW), 0.0f, kPictureW, kPictureH, white,
               false, 0.0f, 0.0f, 1.0f, 1.0f, mod);
    // Column x = 639 (texel 319 of the right picture) is not faded: drawn at M = 128 up to col_last,
    // black after it. Drawn last, it overwrites the faded column.
    const float u0 = static_cast<float>(kPictureW - 1) / static_cast<float>(kPictureW);
    const float lc = static_cast<float>(m.last_col);
    batch.draw(pictures_.at(s.toc_right), static_cast<float>(2 * kPictureW - 1), 0.0f, 1.0f,
               kPictureH, white, false, u0, 0.0f, 1.0f, 1.0f, Modulate{lc, lc});
}
