#pragma once
// Development shortcut --dev-garage3d: the production GARAGE scene (scenes/garage_scene.h) pinned to one fixed state
// (turntable n, stage mask, UI on / off). It is a thin wrapper: every pixel comes from the same draw path as the flow.
#include <memory>
#include <string>

#include "formats/save_data.h"
#include "scenes/garage_scene.h"
#include "scenes/scene.h"
#include "vfs/file_source.h"

class DevGarage3DScene : public Scene {
public:
    DevGarage3DScene(const IFileSource& game, std::string memcard, std::string game_dir);

    void set_pin(const garage::GarageScene::DevPin& p) { pin_ = p; }
    void set_car(int index) { car_ = index; }   // -2 = the car of the save
    void set_dump_xform(std::string path) { dump_path_ = std::move(path); }

    bool load(Renderer& r, std::string& err) override;
    void unload(Renderer& r) override;
    void tick() override;
    void draw(SpriteBatch& batch) override { (void)batch; }
    void draw_gs(GsBatch& gs) override;

private:
    const IFileSource& game_;
    std::string memcard_;
    std::string game_dir_;
    std::string dump_path_;
    garage::GarageScene::DevPin pin_;
    std::unique_ptr<garage::GarageScene> scene_;
    uint64_t ticks_ = 0;
    int car_ = -2;
};
