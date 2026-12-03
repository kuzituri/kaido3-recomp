#pragma once
#include <memory>
#include <string>

#include "vfs/file_source.h"

// A folder is opened as FolderSource, a regular file as an ISO9660 image (IsoSource).
// Returns nullptr and sets err on failure.
std::unique_ptr<IFileSource> open_game_source(const std::string& path, std::string& err);

// Looks for "game\BUILD.TOC" in the current directory and up to 4 parents. Returns "" if none.
std::string find_default_game_folder();
