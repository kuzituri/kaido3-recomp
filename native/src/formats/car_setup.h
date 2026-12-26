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
constexpr uint32_t kWheelListToc = 2869;   // aftermarket wheels: records of 0x2C bytes, id 1 first
constexpr size_t kRecBytes = 0x1C00;
constexpr size_t kFrontTyre = 0xBD4;    // tyre records inside a car record (FUN_00185e90)
constexpr size_t kRearTyre = 0x1360;

// A stored colour as r, g, b (FUN_001CB1F0): hue in 1/6 degrees, saturation and value 0..255.
void hsv_rgb(uint16_t hue, uint8_t sat, uint8_t val, uint8_t rgb[3]);

// P of FUN_0017d2b0: (rim in, width m, rim width in, aspect).
struct TyreParams {
    float rim_in = 0, width_m = 0, rim_width_in = 0, aspect = 0;
};

// FUN_00361530 part record of one axle (5 bytes pb[0..4]): pb[0] / pb[3] from the rim inch, pb[1] / pb[2] / pb[4] from
// the car DB record (B = record + 0x108 + 0x10 * axle, bytes 0xC..0xE) and the save car record bytes 0x25 / 0x26.
// FUN_00181290 selects the 2576 meshes from it (garage3d.cpp append_wheels).
struct WheelPart {
    uint8_t pb[5] = {0, 0, 0, 0, 0};
};

struct Wheel {
    float hub[3] = {0, 0, 0};   // hub in car space (x, y, z)
    float camber_deg = 0;       // signed, as applied: Rx(camber)
    float toe_deg = 0;          // signed, as applied: Ry(toe) (degrees, for the log)
    float toe_sin = 0, toe_cos = 1;   // sin / cos of the applied toe from the game's own float32 sin/cos (audit 13.6)
    bool right = false;         // z > 0 (the rim is drawn with F = diag(-1,1,-1), tyre meshes 1 instead of 0)
    bool front = false;
};

// Paint record (6 bytes in the car appearance: hue u16 (x6 = degrees), sat, value, reflection, alpha). rgb is the colour
// the VU multiplies in (qw54.rgb, FUN_001CB1F0 HSV->RGB), refl = qw53.w, alpha = qw54.w (all 0..1).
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
    WheelPart part[2];          // FUN_00361530 record per axle (index = wheel set ax, the same as wheel[] / wheel_set_of_axle_)
    // The 9 paint records of the GARAGE car in the order of FUN_00185EB0 (record i -> slot mask in car_material.cpp):
    // 0..3 body (car DB 2870 at 0x1AF4 + 16*c + 4*i), 4 lamps, 5 window tint A, 6 tint B, 7 tint C, 8 clear coat.
    Paint paint[9];
    // The rim and the tyre of each axle (index = wheel set ax). A stock wheel comes from the car record (0x1BC8), an aftermarket one from
    // the wheel list (TOC 2869, record +0x2B / +0x2F).
    struct WheelKind {
        uint32_t rim_id = 0;     // rim TOC = rim id + 0xA16
        uint32_t tyre_id = 1;    // tyre TOC = tyre id + 0xA12
        uint8_t pattern = 0;     // sidewall of the tyre: meshes 2 n and 2 n + 1, picture n
        Paint rim[2], tyre[2];   // slot masks 1 and 2
    } kind[2];
    bool carbon_bonnet = false, carbon_boot = false;
    bool sheet_bonnet = false, sheet_sides = false;   // cutting sheets present on side 0 / side 1
    bool luster_bonnet = false, luster_sides = false; // any non-empty layer on side 0 / side 1 has its luster bit
    bool maziora = false;                             // rec+0 == -1: MAZIORA body paint (FUN_003617C0)
};

// Paint records of a car record (`car_rec` = 0xD8 bytes) using its car DB record (`db_rec` = 0x1C00 bytes).
void build_paint_records(const uint8_t* db_rec, const uint8_t* car_rec, Paint out[9], bool& maziora);

// Reads the car record of `car_id`, the save's ride / camber / toe steps and the paint records of the save's car.
bool load_car_setup(const IFileSource& game, uint32_t car_id, const saveio::SaveData& save, CarSetup& out,
                    std::string& err);

}  // namespace carsetup
