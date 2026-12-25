#pragma once
// Editor preview of cutting sheets (view class vtable 0x3E3150; native/docs/scenes/cutting_sheets.md section 4).
// Caches recoloured pic-0 GpuTextures with hard cut-out alpha (A >= 0x40 -> 255, else 0) and emits the placing / work quads.
#include <cstdint>
#include <list>
#include <string>
#include <vector>

#include "formats/toc.h"
#include "game/dress_up.h"
#include "render/gpu_types.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

class Renderer;

namespace sheets {

class Preview {
public:
    // Prepares or reuses GPU textures for the layers of `placing` and `work` on `side` (cache capped at 24 textures).
    void sync(Renderer& r, const IFileSource& game, const BuildToc& toc, int side,
              const game::SheetSide& placing, const game::SheetSide& work, bool inspect);

    // Emits layer quads (0..4) for the first box (`placing`) or the second box (`work`).
    void draw(std::vector<GsDraw>& out, const GpuTexture& fb, bool second) const;

    // Releases all cached GPU textures.
    void clear(Renderer& r);

private:
    struct TexKey {
        int side = 0;
        int16_t id = -1;
        uint16_t hue = game::kNoColour;
        uint8_t sat = 0;
        uint8_t val = 0;
        bool operator==(const TexKey& o) const {
            return side == o.side && id == o.id && hue == o.hue && sat == o.sat && val == o.val;
        }
    };

    struct CacheItem {
        TexKey key;
        GpuTexture tex;
    };

    const GpuTexture* ensure_tex(Renderer& r, const IFileSource& game, const BuildToc& toc,
                                 int side, const game::Sheet& s);
    const GpuTexture* find_tex(const TexKey& key) const;

    static constexpr size_t kMaxCached = 24;
    std::list<CacheItem> cache_;
    int side_ = 0;
    bool inspect_ = false;
    game::SheetSide placing_{};
    game::SheetSide work_{};
};

// Default colour of sheet (side, id) for DressUp::default_colour; returns hue 360 when it cannot be loaded.
game::Sheet default_colour(const IFileSource& game, const BuildToc& toc, int side, int id);

}  // namespace sheets
