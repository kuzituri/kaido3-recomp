#pragma once
// Car choice -> model package TOC ids, and the room TOC of an environment. Port of car_model_id() and car_toc_ids()
// in native/tools/kaido_model.py. Layout: native/docs/scenes/garage.md section 4 (FACT), FORMATS 8b.
//
// Naming: the "car id" is the car DB id (save car record +0x08, e.g. 247). saveio::SaveData::car_model() returns that
// same value, despite its name. The model id comes from the u16 table at ELF address 0x3C6C40 [car id][flag].
#include <cstdint>
#include <string>

#include "vfs/file_source.h"

namespace cardb {

constexpr const char* kElfName = "SLPM_660.22";
constexpr uint32_t kCarModelTable = 0x3C6C40;  // u16 [car id][flag] -> model id (FUN_00314D30), 264 cars
constexpr uint32_t kRoomTocBase = 0xB28;       // room TOC = 0xB28 + env id (FUN_0017BD40); env 1 day, 2 night
constexpr uint32_t kCarDbToc = 2870;           // car DB entry (FUN_00185C10): 264 records of kCarDbRecBytes
constexpr size_t kCarDbRecBytes = 0x1C00;
constexpr size_t kCarDbLengthOff = 0x2CC;      // u32 length in mm (car 247 = 4135)
constexpr size_t kCarDbHeightOff = 0x2D0;      // u32 height in mm (car 247 = 1285)
constexpr size_t kCarDbMakerOff = 0x2F5;       // u8 maker_id (0..21) copied to race_car + 0x165

struct CarTocIds {
    uint32_t model_id = 0;
    uint32_t shared = 0;      // shared package (body parts / interior)
    uint32_t lod[5] = {0, 0, 0, 0, 0};  // LOD0..LOD4 packages
};

// Model id of a car DB id: reads the ELF through `game` (read-only). The file offset is found from the ELF PT_LOAD
// headers; it must equal 0x80 + 0x3C6C40 - 0x100000 + 4 * car + 2 * flag, as kaido_model.py assumes (checked).
// `flag` is 0 in every caller so far (kaido_model.py uses 0).
bool model_id_of_car(const IFileSource& game, uint32_t car_id, uint32_t flag, uint16_t& model_id, std::string& err);

// Maker id (0..21) of a car DB id: reads byte +0x2F5 of the car's 0x1C00-byte record in BUILD.TOC 2870.
bool maker_id_of_car(const IFileSource& game, uint32_t car_id, uint8_t& maker_id, std::string& err);

// Length and height (mm) of a car DB id: reads u32 +0x2CC and +0x2D0 of the car's 0x1C00-byte record in BUILD.TOC 2870.
bool dimensions_of_car(const IFileSource& game, uint32_t car_id, uint32_t& length_mm, uint32_t& height_mm, std::string& err);

// TOC ids of a car MODEL id (FUN_00177E00). Pure arithmetic, no file access.
CarTocIds toc_ids_of_model(uint32_t model_id);

// Reads n bytes at virtual address `va` of SLPM_660.22 (read-only, through the PT_LOAD segments).
bool elf_read(const IFileSource& game, uint32_t va, uint8_t* out, size_t n, std::string& err);

// Room TOC index for an environment id 0..10.
uint32_t room_toc(uint32_t env_id);

}  // namespace cardb
