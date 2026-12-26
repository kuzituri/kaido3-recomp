#pragma once
// Reader of the KAIDO3 system save (memory card file BISLPM-66022-SYS.00) for the HOME screen.
// Port of native/tools/kaido_save.py; layout in native/docs/FORMATS.md section 8b. Writing is done by save_writer.{h,cpp}
// (to <game folder>/mc0 with a backup in <game folder>/mc0_backup/<time>/; --memcard only with --memcard-write).
#include <cstdint>
#include <string>
#include <vector>

namespace saveio {

constexpr const char* kSysName = "BISLPM-66022-SYS.00";

// Day / month / week / weekday strip of the HOME header (kaido_save.header_strip).
struct HeaderStrip {
    int days = 0, month = 1, week = 1, weekday = 0;
};

// CRC-16/CCITT of the save files (poly 0x1021, start 0xFFFF, high bit first).
uint16_t crc16_ccitt(const uint8_t* data, size_t len);

class SaveData {
public:
    // All-zero payload (no save found, or the file did not parse): HOME shows zeroed values.
    static SaveData zeroed();

    bool usable() const { return u32(0x00) == 1; }          // sys+0x00 == 1 (a usable save exists)
    bool eight_icons() const;                               // sys+4 != 0 or sys+0xCD4 bit 2 (8-icon HOME)
    int nick_word(int k) const { return k == 0 ? u8(0x17) : u8(0x18); }   // message ids 0x650 + n / 0x688 + n
    int32_t days() const { return s32(0xD10); }
    bool night() const { return u8(0xD14) == 1; }
    int weather() const { return u8(0xCD8); }
    int32_t cp_k() const { return s32(0xD70); }             // CP in units of 1,000
    uint32_t fan() const { return u32(0xD6C); }
    // Owned cars: a list of `owned_cars()` records. current_index() -1 = the special record at 0x3880 (the car of the start).
    int owned_cars() const { return s16(0xE44); }
    int current_index() const { return s32(0x387C); }
    // Makes car `index` the current one, in memory only: the memory card is never written.
    void select_car(int index);
    // The owned cars in a new order, in memory only: car `i` is the one that was `from[i]`. The current car stays the current one.
    void reorder_cars(const std::vector<int>& from);
    // Options of the system save (+0x21D6C, +0x21D6D, +0x21D64), in memory only as well.
    void set_options(int music15, int effects15, bool vibration);
    bool vibration() const { return u32(0x21D64) != 0; }
    const uint8_t* car_record() const;                      // the current car record (0xD8 bytes), null without a save
    int16_t car_model() const;                              // car record +8 (247 in the reference save)
    int8_t car_s8(size_t off) const;                        // signed byte of the current car record (ride / camber / toe steps)
    int16_t car_s16(size_t off) const;                      // s16 of the current car record (paint colour index, custom colour)
    uint8_t car_u8(size_t off) const;                       // u8 of the current car record (custom colour sat / value)
    HeaderStrip header_strip() const;

    uint32_t u32(size_t o) const;
    int32_t s32(size_t o) const;
    int16_t s16(size_t o) const;
    uint8_t u8(size_t o) const;
    void set_u8(size_t o, uint8_t v);
    void set_s32(size_t o, int32_t v);
    // Byte of the current car record (0..0xD7), in memory only; ignored when !usable().
    void set_car_byte(size_t o, uint8_t v);

    // Header words of the file (0..3) and the payload size; empty when zeroed().
    uint32_t header[4] = {0, 0, 0, 0};
    uint32_t generation = 0;   // counts the times that the whole save was replaced (LOAD, NEW GAME)
    std::string path;           // empty when zeroed()
    std::vector<uint8_t> sys;   // payload = the `sys` struct

private:
    size_t car_record_offset() const;
};

// Result of reload_save(): ok, file missing, or file size / CRC mismatch.
enum class ReloadResult { kOk, kNoFile, kBadData };

// Returns true when the save file exists under the same locations that load_save() searches.
bool save_exists(const std::string& memcard, const std::string& game_dir);

// Looks for the save under `memcard` (a root with <name>/<name> inside), else under the default locations of
// kaido_save.py: <game_dir>/mc0 and <game_dir>/../build/native_ref/save_snapshot/mc0 (game_dir = folder of the game
// data; empty when the game is an ISO). Returns false with `err` set when no file is found or it does not parse.
bool load_save(const std::string& memcard, const std::string& game_dir, SaveData& out, std::string& err);

// Reads the save again from the same locations as load_save(), checks the header payload size and CRC16
// (poly 0x1021, init 0xFFFF, MSB first, compared against header word 3 low 16 bits), and only then replaces
// `out` in place. On failure `out` is left untouched. Read-only.
ReloadResult reload_save(const std::string& memcard, const std::string& game_dir, SaveData& out, std::string& err);

}  // namespace saveio
