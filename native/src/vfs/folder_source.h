#pragma once
#include <filesystem>

#include "vfs/file_source.h"

// An extracted game folder (<repo>\game\). Each path component is matched case-insensitively
// if the exact spelling is not found.
class FolderSource : public IFileSource {
public:
    explicit FolderSource(std::filesystem::path root) : root_(std::move(root)) {}

    bool exists(const std::string& path) const override;
    bool size(const std::string& path, uint64_t& out) const override;
    bool read(const std::string& path, uint64_t offset, void* dst, uint64_t len) const override;
    std::string describe() const override { return "folder " + root_.string(); }

private:
    bool resolve(const std::string& path, std::filesystem::path& out) const;

    std::filesystem::path root_;
};
