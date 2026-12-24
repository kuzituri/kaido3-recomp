#include "scenes/dev_garage3d_scene.h"

#include "formats/save_data.h"
#include "platform/log.h"
#include "render/model_xform.h"

DevGarage3DScene::DevGarage3DScene(const IFileSource& game, std::string memcard, std::string game_dir)
    : game_(game), memcard_(std::move(memcard)), game_dir_(std::move(game_dir)) {}

bool DevGarage3DScene::load(Renderer& r, std::string& err) {
    auto save = std::make_shared<saveio::SaveData>();
    if (!saveio::load_save(memcard_, game_dir_, *save, err)) {
        err = "dev-garage3d needs the save (--memcard): " + err;
        return false;
    }
    if (car_ >= -1) save->select_car(car_);
    scene_ = std::make_unique<garage::GarageScene>(false, game_, std::move(save));
    if (!scene_->load(r, err)) return false;
    if (!scene_->layer3d().loaded()) {
        err = "dev-garage3d: the 3D layer did not load (see the log)";
        return false;
    }
    pin_.on = true;
    scene_->set_dev_pin(pin_);
    scene_->start(100);   // the first draw label is arbitrary: the pin shows E + pin_.label_after_enter
    log_info("dev-garage3d: turntable n %d (yaw %.6f deg), stages %u, ui %d", pin_.turntable_n,
             modelxf::turntable_yaw_deg(pin_.turntable_n), pin_.stages, pin_.ui ? 1 : 0);
    if (!dump_path_.empty()) {
        if (!scene_->layer3d().dump_xform(dump_path_, modelxf::turntable_yaw_deg(pin_.turntable_n), err)) return false;
        log_info("dev-garage3d: dump written to %s", dump_path_.c_str());
    }
    return true;
}

void DevGarage3DScene::unload(Renderer& r) {
    if (scene_) scene_->unload(r);
}

void DevGarage3DScene::tick() { ++ticks_; }

void DevGarage3DScene::draw_gs(GsBatch& gs) {
    if (scene_) scene_->draw_gs(gs, ticks_);
}
