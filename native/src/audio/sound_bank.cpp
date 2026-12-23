#include "audio/sound_bank.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr uint32_t kNoEntry = 0xFFFFFFFFu;
constexpr size_t kHeadStart = 0x10u;
constexpr size_t kSplitSize = 20u;

struct Reader {
    const uint8_t* data = nullptr;
    size_t size = 0;

    bool check(size_t offset, size_t len) const {
        return offset <= size && len <= size - offset;
    }

    bool u8(size_t offset, uint8_t& out) const {
        if (!check(offset, 1u)) return false;
        out = data[offset];
        return true;
    }

    bool s8(size_t offset, int8_t& out) const {
        if (!check(offset, 1u)) return false;
        out = static_cast<int8_t>(data[offset]);
        return true;
    }

    bool u16(size_t offset, uint16_t& out) const {
        if (!check(offset, 2u)) return false;
        out = static_cast<uint16_t>(
            static_cast<uint32_t>(data[offset]) |
            (static_cast<uint32_t>(data[offset + 1u]) << 8));
        return true;
    }

    bool u32(size_t offset, uint32_t& out) const {
        if (!check(offset, 4u)) return false;
        out = static_cast<uint32_t>(data[offset]) |
              (static_cast<uint32_t>(data[offset + 1u]) << 8) |
              (static_cast<uint32_t>(data[offset + 2u]) << 16) |
              (static_cast<uint32_t>(data[offset + 3u]) << 24);
        return true;
    }
};

struct ChunkTable {
    std::vector<uint32_t> offsets;  // absolute header offsets, or kNoEntry
};

bool read_chunk_table(const Reader& r, uint32_t chunk_off, const char* name, ChunkTable& out, std::string& err) {
    const size_t base = static_cast<size_t>(chunk_off);
    if (!r.check(base, 0x10u)) {
        err = std::string("SoundBank: truncated ") + name + " chunk header";
        return false;
    }

    uint32_t max_index = 0;
    if (!r.u32(base + 0x0Cu, max_index)) {
        err = std::string("SoundBank: failed reading ") + name + " max index";
        return false;
    }

    const uint64_t count64 = static_cast<uint64_t>(max_index) + 1u;
    const uint64_t table_bytes = count64 * 4u;
    const size_t table_off = base + 0x10u;
    if (table_bytes > r.size || !r.check(table_off, static_cast<size_t>(table_bytes))) {
        err = std::string("SoundBank: truncated ") + name + " offset table";
        return false;
    }

    out.offsets.resize(static_cast<size_t>(count64));
    for (size_t i = 0; i < out.offsets.size(); ++i) {
        uint32_t rel = 0;
        if (!r.u32(table_off + i * 4u, rel)) {
            err = std::string("SoundBank: failed reading ") + name + " offset entry";
            return false;
        }
        if (rel == kNoEntry) {
            out.offsets[i] = kNoEntry;
            continue;
        }
        const uint64_t abs_off = static_cast<uint64_t>(chunk_off) + static_cast<uint64_t>(rel);
        if (abs_off >= r.size) {
            err = std::string("SoundBank: out-of-range ") + name + " entry offset";
            return false;
        }
        out.offsets[i] = static_cast<uint32_t>(abs_off);
    }
    return true;
}

}  // namespace

namespace audio {

bool SoundBank::load(const IFileSource& game, const BuildToc& toc, size_t header_entry, size_t body_entry, std::string& err) {
    std::vector<uint8_t> hdr;
    if (!toc.read_entry(game, header_entry, hdr, err)) {
        return false;
    }
    std::vector<uint8_t> body_data;
    if (!toc.read_entry(game, body_entry, body_data, err)) {
        return false;
    }

    const Reader r{hdr.data(), hdr.size()};
    if (!r.check(0u, 8u) || std::memcmp(hdr.data(), "IECSsreV", 8u) != 0) {
        err = "SoundBank: invalid header magic";
        return false;
    }

    if (!r.check(kHeadStart, 0x24u)) {
        err = "SoundBank: truncated Head section";
        return false;
    }

    uint32_t prog_chunk_off = 0;
    uint32_t sset_chunk_off = 0;
    uint32_t smpl_chunk_off = 0;
    uint32_t vagi_chunk_off = 0;
    if (!r.u32(kHeadStart + 0x14u, prog_chunk_off) ||
        !r.u32(kHeadStart + 0x18u, sset_chunk_off) ||
        !r.u32(kHeadStart + 0x1Cu, smpl_chunk_off) ||
        !r.u32(kHeadStart + 0x20u, vagi_chunk_off)) {
        err = "SoundBank: failed reading chunk offsets";
        return false;
    }

    ChunkTable prog_table;
    ChunkTable sset_table;
    ChunkTable smpl_table;
    ChunkTable vagi_table;
    if (!read_chunk_table(r, prog_chunk_off, "Prog", prog_table, err) ||
        !read_chunk_table(r, sset_chunk_off, "Sset", sset_table, err) ||
        !read_chunk_table(r, smpl_chunk_off, "Smpl", smpl_table, err) ||
        !read_chunk_table(r, vagi_chunk_off, "Vagi", vagi_table, err)) {
        return false;
    }

    std::vector<BankProgram> parsed_programs(prog_table.offsets.size());

    for (size_t pi = 0; pi < prog_table.offsets.size(); ++pi) {
        const uint32_t prog_off = prog_table.offsets[pi];
        if (prog_off == kNoEntry) continue;

        const size_t pbase = static_cast<size_t>(prog_off);
        if (!r.check(pbase, 0x0Du)) {
            err = "SoundBank: truncated program entry";
            return false;
        }

        uint32_t split_rel = 0;
        uint8_t num_splits = 0;
        uint8_t attr = 0;
        BankProgram& prog = parsed_programs[pi];
        if (!r.u32(pbase + 0x00u, split_rel) ||
            !r.u8(pbase + 0x04u, num_splits) ||
            !r.u8(pbase + 0x06u, prog.volume) ||
            !r.u8(pbase + 0x07u, prog.pan) ||
            !r.s8(pbase + 0x08u, prog.transpose) ||
            !r.s8(pbase + 0x09u, prog.detune) ||
            !r.u8(pbase + 0x0Cu, attr)) {
            err = "SoundBank: failed reading program entry";
            return false;
        }
        prog.phase_pan = (attr & 0x01u) != 0u;

        if (num_splits == 0u) continue;

        const uint64_t split_base64 = static_cast<uint64_t>(prog_off) + static_cast<uint64_t>(split_rel);
        const uint64_t splits_bytes = static_cast<uint64_t>(num_splits) * kSplitSize;
        if (split_base64 > r.size || !r.check(static_cast<size_t>(split_base64), static_cast<size_t>(splits_bytes))) {
            err = "SoundBank: truncated split block";
            return false;
        }

        prog.splits.reserve(num_splits);
        for (size_t si = 0; si < static_cast<size_t>(num_splits); ++si) {
            const size_t sbase = static_cast<size_t>(split_base64) + si * kSplitSize;
            uint16_t sset_idx = 0;
            uint8_t key_low = 0;
            uint8_t key_high = 0;
            BankSplit split;
            if (!r.u16(sbase + 0x00u, sset_idx) ||
                !r.u8(sbase + 0x02u, key_low) ||
                !r.u8(sbase + 0x04u, key_high) ||
                !r.u16(sbase + 0x06u, split.bend_down) ||
                !r.u16(sbase + 0x08u, split.bend_up) ||
                !r.u8(sbase + 0x10u, split.volume) ||
                !r.u8(sbase + 0x11u, split.pan) ||
                !r.s8(sbase + 0x12u, split.transpose) ||
                !r.s8(sbase + 0x13u, split.detune)) {
                err = "SoundBank: failed reading split entry";
                return false;
            }
            split.key_low = static_cast<uint8_t>(key_low & 0x7Fu);
            split.key_high = static_cast<uint8_t>(key_high & 0x7Fu);

            if (sset_idx < sset_table.offsets.size() && sset_table.offsets[sset_idx] != kNoEntry) {
                const size_t set_base = static_cast<size_t>(sset_table.offsets[sset_idx]);
                uint8_t sample_count = 0;
                if (!r.check(set_base, 4u) ||
                    !r.u8(set_base + 1u, split.set_vel_low) ||
                    !r.u8(set_base + 2u, split.set_vel_high) ||
                    !r.u8(set_base + 3u, sample_count)) {
                    err = "SoundBank: truncated sample set header";
                    return false;
                }
                const size_t idx_bytes = static_cast<size_t>(sample_count) * 2u;
                if (!r.check(set_base + 4u, idx_bytes)) {
                    err = "SoundBank: truncated sample set index list";
                    return false;
                }

                split.samples.reserve(sample_count);
                for (size_t k = 0; k < static_cast<size_t>(sample_count); ++k) {
                    uint16_t smpl_idx = 0;
                    if (!r.u16(set_base + 4u + k * 2u, smpl_idx)) {
                        err = "SoundBank: failed reading sample index";
                        return false;
                    }
                    if (smpl_idx >= smpl_table.offsets.size() || smpl_table.offsets[smpl_idx] == kNoEntry) {
                        continue;
                    }

                    const size_t sm_base = static_cast<size_t>(smpl_table.offsets[smpl_idx]);
                    if (!r.check(sm_base, 0x2Au)) {
                        err = "SoundBank: truncated sample entry";
                        return false;
                    }

                    uint16_t vagi_idx = 0;
                    uint8_t vel_low = 0;
                    uint8_t vel_high = 0;
                    uint8_t route = 0;
                    BankSample sample;
                    if (!r.u16(sm_base + 0x00u, vagi_idx) ||
                        !r.u8(sm_base + 0x02u, vel_low) ||
                        !r.u8(sm_base + 0x04u, vel_high) ||
                        !r.u8(sm_base + 0x0Bu, sample.base_note) ||
                        !r.s8(sm_base + 0x0Cu, sample.detune) ||
                        !r.u8(sm_base + 0x0Du, sample.pan) ||
                        !r.u8(sm_base + 0x0Fu, sample.priority) ||
                        !r.u8(sm_base + 0x10u, sample.volume) ||
                        !r.u16(sm_base + 0x12u, sample.adsr1) ||
                        !r.u16(sm_base + 0x14u, sample.adsr2) ||
                        !r.u8(sm_base + 0x29u, route)) {
                        err = "SoundBank: failed reading sample entry";
                        return false;
                    }
                    sample.effect_l = (route & 0x04u) != 0u;
                    sample.effect_r = (route & 0x08u) != 0u;
                    sample.vel_low = static_cast<uint8_t>(vel_low & 0x7Fu);
                    sample.vel_high = static_cast<uint8_t>(vel_high & 0x7Fu);

                    if (vagi_idx >= vagi_table.offsets.size() || vagi_table.offsets[vagi_idx] == kNoEntry) {
                        continue;
                    }

                    const size_t vbase = static_cast<size_t>(vagi_table.offsets[vagi_idx]);
                    uint16_t rate = 0;
                    uint8_t vagi_attr = 0;
                    if (!r.check(vbase, 7u) ||
                        !r.u32(vbase + 0u, sample.offset) ||
                        !r.u16(vbase + 4u, rate) ||
                        !r.u8(vbase + 6u, vagi_attr)) {
                        err = "SoundBank: truncated vagi entry";
                        return false;
                    }
                    sample.rate = static_cast<uint32_t>(rate);
                    sample.loops = (vagi_attr & 0x01u) != 0u;

                    split.samples.push_back(sample);
                }
            }

            prog.splits.push_back(std::move(split));
        }
    }

    programs = std::move(parsed_programs);
    body = std::move(body_data);
    return true;
}

}  // namespace audio
