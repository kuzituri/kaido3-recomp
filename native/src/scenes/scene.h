#pragma once
#include "render/gs_batch.h"
#include "render/model_pass.h"
#include "render/movie_pass.h"
#include "render/renderer.h"
#include "input/pad_state.h"
#include "render/sprite_batch.h"

// A scene is driven by the fixed 60 Hz logic clock (tick) and drawn once per rendered frame.
class Scene {
public:
    virtual ~Scene() = default;
    virtual bool load(Renderer& r, std::string& err) = 0;  // create GPU resources
    virtual void unload(Renderer& r) { (void)r; }
    virtual void tick() = 0;                                // one 60 Hz logic step
    virtual void draw(SpriteBatch& batch) = 0;              // build this frame's sprite list
    virtual void draw_gs(GsBatch& gs) { (void)gs; }          // GS-model passes of this frame (before the sprites)
    // The movie pass of this frame (drawn before the sprites). False = no movie this frame.
    virtual bool movie(MoviePass& out) const {
        (void)out;
        return false;
    }
    // The 3D model pass of this frame, or nullptr. The list is built by the scene (static buffers); the renderer draws it.
    virtual const ModelPass* model_pass() const { return nullptr; }
    virtual void report() const {}  // end-of-run statistics (--stats)

    // Strength of the pad's large motor after the last tick, 0 (off) .. 255.
    virtual uint8_t vibration() const { return 0; }

    // Pad state of the tick being run. The main loop calls set_pad() before each tick(). No scene reads it yet.
    void set_pad(const PadFrame& pad) { pad_ = pad; }
    const PadFrame& pad() const { return pad_; }

    bool finished = false;

private:
    PadFrame pad_;
};
