#pragma once
#include <cstdint>

// Opaque handles owned by the Renderer. Never defined here; render/nvrhi/ casts them to its own types.
struct GpuTextureObj;
struct GpuBufferObj;

enum class BufferUsage : uint8_t { kVertex, kIndex };

// A texture uploaded to the GPU. Pixels are RGBA8, rows top to bottom.
struct GpuTexture {
    GpuTextureObj* tex = nullptr;
    int w = 0;
    int h = 0;
};
