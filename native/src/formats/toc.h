#pragma once
// BUILD.TOC index and BUILD.DAT entry reader. Port of native/tools/kaido_extract.py (Toc, read_entry).
// Layout: native/docs/FORMATS.md section 2.
#include <cstdint>
#include <string>
#include <vector>

#include "vfs/file_source.h"

struct TocRecord {
    uint32_t lbn = 0;       // first sector in BUILD.DAT (byte offset = lbn * 2048)
    uint32_t packed = 0;    // bytes on disk
    uint32_t unpacked = 0;  // unpacked size; 0 = stored uncompressed
    uint32_t flag = 0;      // meaning open (FORMATS.md 9.1)
};

class BuildToc {
public:
    // Reads BUILD.TOC from the game source. Returns false and sets err on failure.
    bool load(const IFileSource& game, std::string& err);

    size_t count() const { return records_.size(); }
    const TocRecord& record(size_t index) const { return records_[index]; }

    // Returns the fully unpacked bytes of entry `index` (decompresses NRV2E chunks).
    bool read_entry(const IFileSource& game, size_t index, std::vector<uint8_t>& out, std::string& err) const;
    // Reads `len` bytes at `offset` of an entry that is stored without compression.
    bool read_stored(const IFileSource& game, size_t index, uint64_t offset, uint64_t len, std::vector<uint8_t>& out, std::string& err) const;

private:
    std::vector<TocRecord> records_;
};
