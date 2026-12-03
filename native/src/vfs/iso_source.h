#pragma once
#include <cstdint>
#include <fstream>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "vfs/file_source.h"

// Read-only ISO9660 image (2048-byte sectors, primary volume descriptor at sector 16).
// Only the ISO9660 view is used; the UDF bridge is ignored. Version suffixes (";1") are stripped.
class IsoSource : public IFileSource {
public:
    struct Entry {
        uint32_t lba = 0;
        uint64_t size = 0;
        bool dir = false;
    };

    bool open(const std::string& image_path, std::string& err);

    bool exists(const std::string& path) const override;
    bool size(const std::string& path, uint64_t& out) const override;
    bool read(const std::string& path, uint64_t offset, void* dst, uint64_t len) const override;
    std::string describe() const override { return "iso " + image_path_; }

private:
    bool lookup(const std::string& path, Entry& out) const;
    bool read_bytes(uint64_t pos, void* dst, uint64_t len) const;
    bool read_directory(const Entry& dir, std::vector<uint8_t>& data) const;

    std::string image_path_;
    mutable std::ifstream file_;
    mutable std::mutex mu_;
    Entry root_;
    mutable std::unordered_map<std::string, Entry> cache_;
};
