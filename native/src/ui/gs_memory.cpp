#include "ui/gs_memory.h"

#include "ui/gs_tables.h"

namespace {

// BLOCK16 / COLUMN16 tables of compose_load.py (hard-coded there; the 16-bit tables are not in the headers
// used above).
constexpr uint8_t kBlockTable16[8][4] = {
    {0, 2, 8, 10}, {1, 3, 9, 11}, {4, 6, 12, 14}, {5, 7, 13, 15},
    {16, 18, 24, 26}, {17, 19, 25, 27}, {20, 22, 28, 30}, {21, 23, 29, 31}};
constexpr uint16_t kColumnTable16[2][16] = {
    {0, 2, 8, 10, 16, 18, 24, 26, 1, 3, 9, 11, 17, 19, 25, 27},
    {4, 6, 12, 14, 20, 22, 28, 30, 5, 7, 13, 15, 21, 23, 29, 31}};

uint32_t a_ct32(uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) {
    const uint32_t ppr = bw ? bw : 1;
    const uint32_t page = (bp >> 5) + (y >> 5) * ppr + (x >> 6);
    const uint32_t bid = (bp & 31) + kBlockTable32[(y >> 3) & 3][(x >> 3) & 7];
    return (page << 13) + ((bid >> 5) << 13) + (bid & 31) * 256 + kColumnTable32[y & 7][x & 7] * 4;
}

uint32_t a_ct16(uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) {
    const uint32_t ppr = bw ? bw : 1;
    const uint32_t page = (bp >> 5) + (y >> 6) * ppr + (x >> 6);
    const uint32_t bid = (bp & 31) + kBlockTable16[(y >> 3) & 7][(x >> 4) & 3];
    return (page << 13) + ((bid >> 5) << 13) + (bid & 31) * 256 + ((y >> 1) & 3) * 64 +
           kColumnTable16[y & 1][x & 15] * 2;
}

// Nibble index n: byte = n >> 1, low nibble when n is even.
uint32_t a_t4(uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) {
    const uint32_t ppr = (bw >> 1) ? (bw >> 1) : 1;
    const uint32_t page = (bp >> 5) + (y >> 7) * ppr + (x >> 7);
    const uint32_t bid = (bp & 31) + kBlockTable4[(y >> 4) & 7][(x >> 5) & 3];
    return (page << 14) + ((bid >> 5) << 14) + (bid & 31) * 512 + kColumnTable4[y & 15][x & 31];
}

uint32_t a_t8(uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) {
    const uint32_t ppr = (bw >> 1) ? (bw >> 1) : 1;
    const uint32_t page = (bp >> 5) + (y >> 6) * ppr + (x >> 7);
    const uint32_t bid = (bp & 31) + kBlockTable8[(y >> 4) & 3][(x >> 4) & 7];
    return (page << 13) + ((bid >> 5) << 13) + (bid & 31) * 256 + kColumnTable8[y & 15][x & 15];
}

}  // namespace

GsMemory::GsMemory() : m_(kBytes, 0) {}

void GsMemory::host_write(uint32_t dbp, uint32_t dbw, int dpsm, uint32_t rrw, uint32_t rrh, const uint8_t* data) {
    for (uint32_t y = 0; y < rrh; ++y) {
        for (uint32_t x = 0; x < rrw; ++x) {
            const uint32_t k = y * rrw + x;
            if (dpsm == 0) {
                const uint32_t a = a_ct32(dbp, dbw, x, y);
                if (a + 4 > kBytes) continue;
                for (int b = 0; b < 4; ++b) m_[a + b] = data[4 * k + b];
            } else if (dpsm == 2) {
                const uint32_t a = a_ct16(dbp, dbw, x, y);
                if (a + 2 > kBytes) continue;
                m_[a] = data[2 * k];
                m_[a + 1] = data[2 * k + 1];
            }
        }
    }
}

uint8_t GsMemory::read_t4(uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) const {
    const uint32_t n = a_t4(bp, bw, x, y);
    if ((n >> 1) >= kBytes) return 0;
    return static_cast<uint8_t>((m_[n >> 1] >> ((n & 1) * 4)) & 0xF);
}

uint8_t GsMemory::read_t8(uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) const {
    const uint32_t a = a_t8(bp, bw, x, y);
    return a < kBytes ? m_[a] : 0;
}
