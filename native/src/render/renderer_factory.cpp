#include "render/renderer.h"

#include "render/renderer_sdl.h"
#if KAIDO_WITH_NVRHI
#include "render/nvrhi/renderer_nvrhi.h"
#endif

std::unique_ptr<Renderer> create_renderer(const std::string& name, std::string& err) {
    if (name == "sdlgpu") {
        return std::make_unique<SdlGpuRenderer>();
    }
    if (name == "nvrhi") {
#if KAIDO_WITH_NVRHI
        return std::make_unique<NvrhiRenderer>();
#else
        err = "this build has no NVRHI renderer (KAIDO_WITH_NVRHI)";
        return nullptr;
#endif
    }
    err = "unknown renderer: " + name;
    return nullptr;
}
