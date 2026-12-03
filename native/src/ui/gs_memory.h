#pragma once
// GS local memory (4 MiB) with the block/column addressing of the GS, used to undo the swizzle of
// KAIDO UI pictures. Port of compose_load.py (Vram, a_ct32, a_ct16, a_t4, a_t8, host_write) restricted to
// the operations the UI decoder uses: host writes as CT32 / CT16 and texture reads as T4 / T8.
// The tables are in gs_tables.h (from the runtime headers ps2_gs_*.h).
#include <cstddef>
#include <cstdint>
#include <vector>

class GsMemory {
public:
    static constexpr size_t kBytes = 4u << 20;

    GsMemory();

    // Host -> local transfer of rrw x rrh texels (no offset) in format dpsm: 0 = CT32 (4 bytes),
    // 2 = CT16 (2 bytes). `data` holds the texels row by row.
    void host_write(uint32_t dbp, uint32_t dbw, int dpsm, uint32_t rrw, uint32_t rrh, const uint8_t* data);

    uint8_t read_t4(uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) const;  // 4-bit index
    uint8_t read_t8(uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) const;  // 8-bit index

private:
    std::vector<uint8_t> m_;
};
