#include "formats/toc.h"

#include <cstring>

#include "formats/nrv2e.h"

namespace {

constexpr uint64_t kSector = 2048;
constexpr uint64_t kTocHeaderSize = 16;
constexpr uint64_t kTocRecordSize = 16;
// Chunk header offsets inside a compressed entry (big-endian u32 fields).
constexpr size_t kChunkOutOff = 0x12;   // unpacked size of this chunk
constexpr size_t kChunkInOff = 0x16;    // packed size of this chunk
constexpr size_t kChunkDataOff = 0x1A;  // first packed byte of the chunk
constexpr size_t kEntryTotalOff = 0x0E; // total unpacked size (BE u32)
constexpr size_t kEntryHeaderBytes = 0x40;
constexpr uint8_t kUclMagic[8] = {0x00, 0xE9, 0x55, 0x43, 0x4C, 0xFF, 0x01, 0x1A};

uint32_t le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

uint32_t be32(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

}  // namespace

bool BuildToc::load(const IFileSource& game, std::string& err) {
    uint64_t size = 0;
    if (!game.size("BUILD.TOC", size)) {
        err = "BUILD.TOC not found in " + game.describe();
        return false;
    }
    std::vector<uint8_t> raw(static_cast<size_t>(size));
    if (!game.read("BUILD.TOC", 0, raw.data(), size)) {
        err = "cannot read BUILD.TOC";
        return false;
    }
    if (size < kTocHeaderSize) {
        err = "BUILD.TOC is too short";
        return false;
    }
    // The record count comes from the file size, as in kaido_extract.py.
    const size_t n = static_cast<size_t>((size - kTocHeaderSize) / kTocRecordSize);
    records_.resize(n);
    for (size_t i = 0; i < n; ++i) {
        const uint8_t* p = raw.data() + kTocHeaderSize + kTocRecordSize * i;
        records_[i] = TocRecord{le32(p), le32(p + 4), le32(p + 8), le32(p + 12)};
    }
    return true;
}

bool BuildToc::read_entry(const IFileSource& game, size_t index, std::vector<uint8_t>& out, std::string& err) const {
    out.clear();
    if (index >= records_.size()) {
        err = "TOC index out of range";
        return false;
    }
    const TocRecord& rec = records_[index];
    uint64_t dat_size = 0;
    if (!game.size("BUILD.DAT", dat_size)) {
        err = "BUILD.DAT not found";
        return false;
    }
    const uint64_t offset = static_cast<uint64_t>(rec.lbn) * kSector;  // 64-bit: BUILD.DAT is 1.8 GB
    if (offset > dat_size) {
        err = "entry starts beyond the end of BUILD.DAT";
        return false;
    }

    if (rec.unpacked == 0) {  // stored uncompressed
        out.resize(rec.packed);
        if (!game.read("BUILD.DAT", offset, out.data(), rec.packed)) {
            err = "cannot read stored entry";
            return false;
        }
        return true;
    }

    // Read the packed bytes plus the 0x40 slack that kaido_extract.py also reads.
    const uint64_t want = static_cast<uint64_t>(rec.packed) + kEntryHeaderBytes;
    const uint64_t blob_len = want < dat_size - offset ? want : dat_size - offset;
    std::vector<uint8_t> blob(static_cast<size_t>(blob_len));
    if (!game.read("BUILD.DAT", offset, blob.data(), blob_len)) {
        err = "cannot read compressed entry";
        return false;
    }
    if (blob.size() < 8 || std::memcmp(blob.data(), kUclMagic, 8) != 0) {
        err = "unexpected entry header (not NRV2E)";
        return false;
    }
    if (blob.size() < kChunkDataOff) {
        err = "compressed entry header is truncated";
        return false;
    }
    const uint32_t total = be32(blob.data() + kEntryTotalOff);

    // Chunk loop: each chunk has its own header at `pos`.
    size_t pos = 0;
    while (out.size() < total) {
        if (pos + kChunkDataOff > blob.size()) {
            err = "chunk header past the end of the entry";
            return false;
        }
        const uint32_t chunk_out = be32(blob.data() + pos + kChunkOutOff);
        const uint32_t chunk_in = be32(blob.data() + pos + kChunkInOff);
        if (chunk_out == 0) break;
        const uint8_t* data = blob.data() + pos + kChunkDataOff;
        const size_t avail = blob.size() - (pos + kChunkDataOff);
        if (chunk_in < chunk_out) {
            std::vector<uint8_t> part;
            if (!nrv2e_decode(data, avail, chunk_out, part, err)) return false;
            out.insert(out.end(), part.begin(), part.end());
        } else {
            const size_t n = chunk_out < avail ? chunk_out : avail;  // a short tail is copied as far as it goes
            out.insert(out.end(), data, data + n);
        }
        pos += kChunkDataOff + chunk_in;
    }
    if (out.size() > rec.unpacked) out.resize(rec.unpacked);  // as kaido_extract.py: out[:unpacked]
    return true;
}

bool BuildToc::read_stored(const IFileSource& game, size_t index, uint64_t offset, uint64_t len, std::vector<uint8_t>& out,
                           std::string& err) const {
    if (index >= records_.size() || records_[index].unpacked != 0 || offset + len > records_[index].packed) {
        err = "not a stored part of entry " + std::to_string(index);
        return false;
    }
    out.resize(static_cast<size_t>(len));
    if (!game.read("BUILD.DAT", static_cast<uint64_t>(records_[index].lbn) * kSector + offset, out.data(), len)) {
        err = "cannot read stored entry";
        return false;
    }
    return true;
}
