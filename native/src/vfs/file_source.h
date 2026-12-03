#pragma once
#include <cstdint>
#include <string>

// Read-only view of the game's files. Paths use '/' or '\' and are relative to the game root
// (for example "BUILD.TOC" or "IRX/SOMETHING.IRX"). Lookup is case-insensitive.
class IFileSource {
public:
    virtual ~IFileSource() = default;
    virtual bool exists(const std::string& path) const = 0;
    virtual bool size(const std::string& path, uint64_t& out) const = 0;
    // Reads len bytes starting at offset. Fails if the range is outside the file.
    virtual bool read(const std::string& path, uint64_t offset, void* dst, uint64_t len) const = 0;
    virtual std::string describe() const = 0;
};
