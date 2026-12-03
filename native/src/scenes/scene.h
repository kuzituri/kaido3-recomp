#pragma once
#include "render/renderer.h"
#include "render/sprite_batch.h"

// A scene is driven by the fixed 60 Hz logic clock (tick) and drawn once per rendered frame.
class Scene {
public:
    virtual ~Scene() = default;
    virtual bool load(Renderer& r, std::string& err) = 0;  // create GPU resources
    virtual void unload(Renderer& r) { (void)r; }
    virtual void tick() = 0;                                // one 60 Hz logic step
    virtual void draw(SpriteBatch& batch) = 0;              // build this frame's sprite list

    bool finished = false;
};
