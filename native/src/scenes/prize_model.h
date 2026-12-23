#pragma once
// The turning model on the page of a prize (info_screens.md 4.3): package 18821 + number = model, pictures and the path of the camera.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "formats/toc.h"
#include "render/gs_batch.h"
#include "render/model_gpu.h"
#include "render/model_pass.h"
#include "render/renderer.h"
#include "vfs/file_source.h"

namespace garage {

class PrizeModel {
public:
    // Reads the prize `n` unless it is the one in memory.
    bool load(Renderer& r, const IFileSource& game, int n, std::string& err);
    void release(Renderer& r);
    // Draws it into `color` (which keeps its contents): `frame` = labels since the start of the camera path, from 1.
    void emit(GsBatch& gs, const GpuTexture& color, const GpuTexture& depth, int64_t frame);

private:
    static constexpr int kChannels = 10;   // field of view, three angles of the up vector, eye, target
    int loaded_ = -1;
    ModelGpu model_;
    std::vector<std::array<float, kChannels>> path_;   // one entry per frame
    ModelPass pass_;
};

}  // namespace garage
