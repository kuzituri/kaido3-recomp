#pragma once
// Self-test output of the model decoder (kaido_native.exe --selftest-model TOC, --selftest-car). Writes JSON; the
// checker is native/tools/check_model_pkg.py.
#include <cstddef>
#include <cstdint>
#include <string>

#include "vfs/file_source.h"

// JSON summary of one BUILD.TOC entry decoded with modelpkg::parse_package.
bool model_selftest_json(const IFileSource& game, size_t toc_index, std::string& json, std::string& err);

// JSON of the car choice: car DB id (from --car-id or from the save) -> model id -> TOC ids, and the room TOCs.
// `memcard` / `game_dir` are the same as for saveio::load_save (used only without --car-id).
bool car_selftest_json(const IFileSource& game, bool use_arg, uint32_t car_id, const std::string& memcard,
                       const std::string& game_dir, std::string& json, std::string& err);
