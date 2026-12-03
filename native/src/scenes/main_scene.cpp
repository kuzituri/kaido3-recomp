#include "scenes/main_scene.h"

bool MainScene::load(Renderer& r, std::string& err) {
    return boot_.load(r, err) && movie_.load(r, err);
}

void MainScene::unload(Renderer& r) {
    boot_.unload(r);
    movie_.unload(r);
}

void MainScene::tick() {
    // Both scenes tick every frame; each one draws only its own frames.
    boot_.tick();
    movie_.tick();
}
