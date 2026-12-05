#pragma once
// Car record (BUILD.TOC entry 2870) -> tyre parameters, wheel placement and body paint of the GARAGE car.
// Port of native/tools/tyre_rewrite.py (car_record, tyre_params, placement) and of the paint inputs of
// native/tools/model_material.py. Rules: native/docs/oracle_3d_audit.md 12.1 / 12.4, FORMATS.md 10.8.2.
// Nothing is stored: the record is read from the game data at run time (and the ride / camber / toe steps from the save).
#include <cstdint>
#include <string>

#include "formats/save_data.h"
#include "vfs/file_source.h"

namespace carsetup {

constexpr uint32_t kDbToc = 2870;       // car DB entry: 264 records of kRecBytes
constexpr size_t kRecBytes = 0x1C00;
constexpr size_t kFrontTyre = 0xBD4;    // tyre records inside a car record (FUN_00185e90)
constexpr size_t kRearTyre = 0x1360;

// P of FUN_0017d2b0: (rim in, width m, rim width in, aspect).
struct TyreParams {
    float rim_in = 0, width_m = 0, rim_width_in = 0, aspect = 0;
};

struct Wheel {
    float hub[3] = {0, 0, 0};   // hub in car space (x, y, z)
    float camber_deg = 0;       // signed, as applied: Rx(camber)
    float toe_deg = 0;          // signed, as applied: Ry(toe)
    bool right = false;         // z > 0 (the rim is drawn with F = diag(-1,1,-1), tyre meshes 1 instead of 0)
    bool front = false;
};

// Paint record of one slot (6 bytes in the car description: hue, sat, value, reflection, alpha). rgb is the grey / colour
// scalar the VU multiplies in (qw54), refl = qw53.w, alpha = qw54.w.
struct Paint {
    float rgb[3] = {1, 1, 1};
    float refl = 0.0f;
    float alpha = 1.0f;
    bool valid = false;
};

struct CarSetup {
    TyreParams front, rear;
    float radius_front = 0, radius_rear = 0;   // tyre outer radius R = hub height
    float wheelbase = 0;
    float body_y = 0;           // body matrix translation y = (h0 + h1) / 2
    float body_pitch_deg = 0;   // atan2(h0 - h1, wheelbase); 0 with the default ride height
    Wheel wheel[4];             // axle 0 z<0, axle 0 z>0, axle 1 z<0, axle 1 z>0
    Paint body_paint[4];        // slots 0x1, 0x2, 0x4, 0x8 (car record +0x1AF4, 4 bytes each: hue u16, sat, value)
};

// Reads the car record of `car_id` and the save's ride / camber / toe steps.
bool load_car_setup(const IFileSource& game, uint32_t car_id, const saveio::SaveData& save, CarSetup& out,
                    std::string& err);

}  // namespace carsetup
