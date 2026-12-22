#include "render/renderer.h"

#include "render/renderer_sdl.h"

std::unique_ptr<Renderer> create_renderer(const std::string& name, std::string& err) {
    if (name == "sdlgpu") {
        return std::make_unique<SdlGpuRenderer>();
    }
    err = "unknown renderer: " + name;
    return nullptr;
}
