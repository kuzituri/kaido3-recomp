#pragma once
// Key maps of the controller and wheels (option.md 4.5).
// Saved map: 26 bytes per device and player, index = physical input slot, byte = function id (0x1A = none).
// Physical buttons for codes 0..9: triangle, square, circle, cross, L1, L2, L3, R1, R2, R3
// in slots 6, 9, 7, 8, 10, 12, 14, 11, 13, 15.
#include <array>
#include <cstdint>

#include "formats/save_data.h"

namespace keymap {

constexpr int kSlots = 26;
constexpr int kDevices = 3;
constexpr uint8_t kNoFunction = 0x1A;
constexpr int kNoCode = 10;

struct Map {
    std::array<uint8_t, kSlots> slot{};
};

Map load(const saveio::SaveData& save, int device, int player);
void store(saveio::SaveData& save, int device, int player, const Map& m);
Map defaults(int device);
int code_of(const Map& m, int device, int function);
void assign(Map& m, int device, int function, int code);

}  // namespace keymap
