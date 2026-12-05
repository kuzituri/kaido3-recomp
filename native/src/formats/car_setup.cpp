#include "formats/car_setup.h"

#include <cmath>
#include <cstring>
#include <vector>

#include "formats/toc.h"

namespace carsetup {
namespace {

constexpr double kPi = 3.14159265358979323846;

float f32(const uint8_t* rec, size_t o) {
    float v;
    std::memcpy(&v, rec + o, sizeof v);
    return v;
}

TyreParams tyre_at(const uint8_t* rec, size_t base) {
    TyreParams p;
    p.rim_in = f32(rec, base + 0x50);
    p.width_m = f32(rec, base + 0x30);
    p.rim_width_in = f32(rec, base + 0x58);
    p.aspect = f32(rec, base + 0x54);
    return p;
}

// HSV -> RGB scalar of one paint record. sat = 0 is grey: the value in all three channels (the only case of the GARAGE
// car's slots). TODO(oracle_3d_audit 13): FUN_001CB1F0 for sat != 0 (hue unit); not needed by the traced car.
void paint_rgb(const uint8_t* p, Paint& out) {
    const float val = static_cast<float>(p[3]) / 255.0f;
    out.rgb[0] = out.rgb[1] = out.rgb[2] = val;
}

}  // namespace

bool load_car_setup(const IFileSource& game, uint32_t car_id, const saveio::SaveData& save, CarSetup& out,
                    std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    std::vector<uint8_t> db;
    if (!toc.read_entry(game, kDbToc, db, err)) return false;
    if ((static_cast<size_t>(car_id) + 1) * kRecBytes > db.size()) {
        err = "car id outside the car DB";
        return false;
    }
    const uint8_t* rec = db.data() + static_cast<size_t>(car_id) * kRecBytes;
    out = CarSetup();
    out.front = tyre_at(rec, kFrontTyre);
    out.rear = tyre_at(rec, kRearTyre);
    out.radius_front = f32(rec, kFrontTyre + 0x2C);
    out.radius_rear = f32(rec, kRearTyre + 0x2C);
    out.wheelbase = f32(rec, 0x218);
    const float track0 = f32(rec, 0x21C), track1 = f32(rec, 0x220);

    // FUN_00361030 (audit 12.4). Save car record bytes: 0x58 / 0x59 toe steps, 0x5A / 0x5B camber steps (x 0.25 deg),
    // 0x62 / 0x63 ride height (x 0.006 m).
    const float ride0 = static_cast<float>(save.car_s8(0x62)) * 0.006f, ride1 = static_cast<float>(save.car_s8(0x63)) * 0.006f;
    const float h0 = ride0 + out.radius_front, h1 = ride1 + out.radius_rear;
    out.body_y = (h0 + h1) * 0.5f;
    out.body_pitch_deg = static_cast<float>(std::atan2(h0 - h1, out.wheelbase) * 180.0 / kPi);
    const float cam0 = static_cast<float>(save.car_s8(0x5A)) * 0.25f + f32(rec, 0x60);
    const float cam1 = static_cast<float>(save.car_s8(0x5B)) * 0.25f + f32(rec, 0xA0);
    const float toe0 = f32(rec, 0x64) +
                       static_cast<float>(std::atan((save.car_s8(0x58) / 2.0) / (out.radius_front * 2.0 * 1000.0)) * 180.0 / kPi);
    const float toe1 = f32(rec, 0xA4) +
                       static_cast<float>(std::atan((save.car_s8(0x59) / 2.0) / (out.radius_rear * 2.0 * 1000.0)) * 180.0 / kPi);

    // Axle 0 at +wheelbase / 2, axle 1 at -wheelbase / 2 (nose at -x). Applied signs (TODO(oracle_3d_audit 13): the
    // code reading of FUN_00361030 leaves the sign convention open; these follow the matrices decoded from the oracle
    // trace, audit 11.1: the left (z < 0) wheel gets +|camber| for a negative record camber, toe keeps its sign, the
    // z > 0 wheel gets the mirrored pair).
    const float cam[2] = {cam0, cam1}, toe[2] = {toe0, toe1}, trk[2] = {track0, track1};
    const float hubx[2] = {out.wheelbase * 0.5f, -out.wheelbase * 0.5f};
    const float rad[2] = {out.radius_front, out.radius_rear};
    for (int ax = 0; ax < 2; ++ax) {
        for (int side = 0; side < 2; ++side) {
            Wheel& w = out.wheel[ax * 2 + side];
            w.hub[0] = hubx[ax];
            w.hub[1] = rad[ax];
            w.hub[2] = (side == 0 ? -1.0f : 1.0f) * trk[ax] * 0.5f;
            w.right = side == 1;
            w.front = ax == 1;
            w.camber_deg = side == 0 ? -cam[ax] : cam[ax];
            w.toe_deg = side == 0 ? toe[ax] : -toe[ax];
        }
    }

    // Body paint slots (car record +0x1AF4, 4 bytes each). Reflection 0 and alpha 1 are the defaults of the traced slot.
    for (int s = 0; s < 4; ++s) {
        const uint8_t* p = rec + 0x1AF4 + 4 * s;
        paint_rgb(p, out.body_paint[s]);
        out.body_paint[s].refl = 0.0f;
        out.body_paint[s].alpha = 1.0f;
        out.body_paint[s].valid = true;
    }
    return true;
}

}  // namespace carsetup
