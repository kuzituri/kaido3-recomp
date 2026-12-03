#include "vfs/game_source.h"

#include <filesystem>
#include <system_error>

#include "vfs/folder_source.h"
#include "vfs/iso_source.h"

namespace fs = std::filesystem;

std::unique_ptr<IFileSource> open_game_source(const std::string& path, std::string& err) {
    fs::path p(path);
    std::error_code ec;
    if (fs::is_directory(p, ec)) {
        return std::make_unique<FolderSource>(p);
    }
    if (fs::is_regular_file(p, ec)) {
        auto iso = std::make_unique<IsoSource>();
        if (!iso->open(path, err)) return nullptr;
        return iso;
    }
    err = "not a folder or a file: " + path;
    return nullptr;
}

std::string find_default_game_folder() {
    std::error_code ec;
    fs::path base = fs::current_path(ec);
    for (int i = 0; i <= 4; ++i) {
        fs::path candidate = base / "game";
        if (fs::is_regular_file(candidate / "BUILD.TOC", ec)) return candidate.string();
        fs::path parent = base.parent_path();
        if (parent == base) break;
        base = parent;
    }
    return "";
}
