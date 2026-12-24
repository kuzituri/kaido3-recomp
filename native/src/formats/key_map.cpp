#include "formats/key_map.h"

#include <cstddef>

namespace keymap {
namespace {

// P1 offsets in sys: controller, GT FORCE, GT FORCE PRO (26 bytes each). P2 is at +0x58.
constexpr size_t kOffBase = 0x21D74;
constexpr size_t kPlayerStride = 0x58;

// Code 0..9 -> slot for devices 0 and 2 (FUN_00290F00):
// triangle, square, circle, cross, L1, L2, L3, R1, R2, R3.
constexpr int kPadSlot[10] = {6, 9, 7, 8, 10, 12, 14, 11, 13, 15};

// Code 10..16 -> slot for device 1 GT FORCE (FUN_00290F00): 10 = none.
constexpr int kWheelSlot[7] = {-1, 6, 7, 0, 1, 10, 11};

size_t offset_of(int device, int player) {
    return kOffBase + static_cast<size_t>(player) * kPlayerStride + static_cast<size_t>(device) * kSlots;
}

int slot_of_code(int device, int code) {
    if (device == 1) {
        if (code < 10 || code > 16) return -1;
        return kWheelSlot[code - 10];
    }
    if (code < 0 || code >= 10) return -1;
    return kPadSlot[code];
}

// Slot -> code when loading (FUN_002910D0), or -1 if the slot is not mapped for the device.
int code_of_slot(int device, int slot) {
    if (device == 1) {
        for (int i = 1; i < 7; ++i) {
            if (kWheelSlot[i] == slot) return 10 + i;
        }
        if (slot == 9) return kNoCode;
        return -1;
    }
    for (int i = 0; i < 10; ++i) {
        if (kPadSlot[i] == slot) return i;
    }
    return -1;
}

}  // namespace

Map load(const saveio::SaveData& save, int device, int player) {
    if (!save.usable() || device < 0 || device >= kDevices || player < 0 || player >= 2) return defaults(device);
    Map m{};
    const size_t off = offset_of(device, player);
    for (int i = 0; i < kSlots; ++i) m.slot[static_cast<size_t>(i)] = save.u8(off + static_cast<size_t>(i));
    return m;
}

void store(saveio::SaveData& save, int device, int player, const Map& m) {
    if (!save.usable() || device < 0 || device >= kDevices || player < 0 || player >= 2) return;
    const size_t off = offset_of(device, player);
    for (int i = 0; i < kSlots; ++i) save.set_u8(off + static_cast<size_t>(i), m.slot[static_cast<size_t>(i)]);
}

// Defaults (FUN_0022C190 + FUN_00157230): slot i = function i,
// except GT FORCE slots 0, 1, 6, 7 = 6, 13, 1, 7 and PRO slots 8, 9 = 0x1A.
Map defaults(int device) {
    Map m{};
    for (int i = 0; i < kSlots; ++i) m.slot[static_cast<size_t>(i)] = static_cast<uint8_t>(i);
    if (device == 1) {
        m.slot[0] = 6;
        m.slot[1] = 13;
        m.slot[6] = 1;
        m.slot[7] = 7;
    } else if (device == 2) {
        m.slot[8] = kNoFunction;
        m.slot[9] = kNoFunction;
    }
    return m;
}

int code_of(const Map& m, int device, int function) {
    if (device < 0 || device >= kDevices || function < 0 || function >= kNoFunction) return kNoCode;
    const int first = device == 0 ? 6 : 0;
    for (int s = first; s <= 15; ++s) {
        if (m.slot[static_cast<size_t>(s)] != function) continue;
        const int c = code_of_slot(device, s);
        if (c >= 0) return c;
    }
    return kNoCode;
}

// Each assigned function goes to its code's slot; the same function is removed from every other slot (FUN_00292560).
void assign(Map& m, int device, int function, int code) {
    if (device < 0 || device >= kDevices || function < 0 || function >= kNoFunction) return;
    const uint8_t fn = static_cast<uint8_t>(function);
    for (int s = 0; s < kSlots; ++s) {
        if (m.slot[static_cast<size_t>(s)] == fn) m.slot[static_cast<size_t>(s)] = kNoFunction;
    }
    const int s = slot_of_code(device, code);
    if (s >= 0 && s < kSlots) m.slot[static_cast<size_t>(s)] = fn;
}

}  // namespace keymap
