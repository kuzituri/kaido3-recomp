#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "render/gpu_types.h"
#include "render/gs_batch.h"
#include "render/model_pass.h"
#include "render/movie_pass.h"
#include "render/sprite_batch.h"

struct SDL_Window;

// Abstract renderer interface.
// Each frame: the SpriteBatch is drawn into an offscreen 640x448 RGBA8 target, then that
// target is drawn onto the window with a 4:3 letterbox.
class Renderer {
public:
    static constexpr int kTargetW = 640;
    static constexpr int kTargetH = 448;

    virtual ~Renderer() = default;

    // driver: GPU API name ("direct3d12", "vulkan") or nullptr/empty for the renderer's choice.
    // prefer_low_power: request the low-power GPU (the iGPU when there is one).
    virtual bool init(SDL_Window* window, bool fixed_step, const char* driver, bool prefer_low_power,
                      std::string& err) = 0;
    virtual void shutdown() = 0;

    virtual bool create_texture(int w, int h, const uint8_t* rgba, GpuTexture& out, std::string& err) = 0;
    // Empty RGBA8 texture that can be a render target and be sampled (the GS-model passes use these).
    virtual bool create_render_target(int w, int h, GpuTexture& out, std::string& err) = 0;
    virtual void release_texture(GpuTexture& t) = 0;

    // The 640x448 output frame as a GS render target (GsOp::target).
    virtual GpuTexture output_target() const = 0;

    // Renders one frame: first the GS-model ops (gs), then the sprite batch. If the GS ops ran, the
    // sprite pass keeps the output they wrote. If capture is non-null, it receives the output (RGBA8, 640x448).
    // If movie is active, the movie pass (two pictures, exact GS field copy) is drawn after the GS ops and
    // before the sprites; the sprites are drawn on top of it.
    // If models is non-null, the 3D model pass (depth-tested, into models->color / models->depth) runs first, before
    // the GS ops, so the GS ops can present its target. models == nullptr is the 2D flow, unchanged.
    virtual bool render(const SpriteBatch& batch, const GsBatch& gs, const MoviePass* movie, const ModelPass* models,
                        std::vector<uint8_t>* capture, std::string& err) = 0;

    // Static GPU buffer, uploaded once (usage: BufferUsage::kVertex or kIndex). Release with release_buffer.
    virtual bool create_static_buffer(const void* data, uint32_t bytes, BufferUsage usage, GpuBufferObj*& out,
                                      std::string& err) = 0;
    virtual void release_buffer(GpuBufferObj*& b) = 0;
    // D32_FLOAT depth target (DEPTH_STENCIL_TARGET). Fails if the driver does not support the format.
    virtual bool create_depth_target(int w, int h, GpuTexture& out, std::string& err) = 0;

    virtual const char* driver_name() const = 0;
    // Human name of the API: "Direct3D 12", "Vulkan", ...
    virtual const char* api_name() const = 0;
    // Backend name shown in the window title (e.g. "SDL_GPU").
    virtual const char* backend_name() const = 0;
    // SDL window flags the backend needs at window creation.
    virtual uint64_t window_flags(const char* /*driver*/) const { return 0; }

    // On-screen text drawn over the window (FPS overlay). It is drawn in the swapchain pass only, after the
    // letterbox, so it is never in the 640x448 target and never in a capture.
    void set_overlay(bool on, const std::string& line1, const std::string& line2) {
        overlay_on_ = on;
        overlay_line1_ = line1;
        overlay_line2_ = line2;
    }

protected:
    bool overlay_on_ = false;
    std::string overlay_line1_;
    std::string overlay_line2_;
};

// Creates a renderer by name ("sdlgpu", "nvrhi"). On error, sets err and returns nullptr.
std::unique_ptr<Renderer> create_renderer(const std::string& name, std::string& err);
