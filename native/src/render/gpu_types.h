#pragma once
#include <cstdint>

// Opaque handles owned by the active Renderer implementation.
// Never defined here; each backend casts them to its own type.
struct GpuTextureObj;
struct GpuBufferObj;

enum class BufferUsage : uint8_t { kVertex, kIndex };

// A texture uploaded to the GPU. Pixels are RGBA8, rows top to bottom.
struct GpuTexture {
    GpuTextureObj* tex = nullptr;
    int w = 0;
    int h = 0;
};
