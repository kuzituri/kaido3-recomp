#include "formats/car_setup.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "formats/car_db.h"
#include "formats/toc.h"
#include "game/dress_up.h"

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

// Aftermarket wheels are `inches` larger: wider, with a lower tyre, so that the outer radius stays (FUN_00361F10, FUN_003620C0).
TyreParams size_up(const TyreParams& p, int inches) {
    constexpr double kInch = 0.0254;
    const float outer = static_cast<float>(p.rim_in * kInch + static_cast<double>(p.width_m * p.aspect * 2.0f));
    TyreParams q;
    q.rim_in = p.rim_in + static_cast<float>(inches);
    q.width_m = p.width_m + static_cast<float>(inches * 0.01);
    q.rim_width_in = p.rim_width_in + static_cast<float>(inches * 0.5);
    q.aspect = static_cast<float>((static_cast<double>(outer) - q.rim_in * kInch) / static_cast<double>(q.width_m * 2.0f));
    return q;
}

// Python floor division (the tool's // on possibly negative numerators).
int32_t floordiv(int32_t a, int32_t b) {
    int32_t q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0))) --q;
    return q;
}

// The game's sin / cos (FUN_00141660 behind FUN_00141870 / FUN_00141950), float32: cos = odd polynomial of
// x = pi/2 - |a| with the 4 coefficient floats at ELF VA 0x395600, sin = sqrt(1 - cos^2) with the sign of a. For small
// angles the cancellation quantises sin (port of tyre_rewrite.py game_sincos; audit 13.6). Coefficients are read from the
// game ELF at run time.
bool game_sincos(const IFileSource& game, double angle_rad, float& s, float& c, std::string& err) {
    uint8_t raw[16];
    if (!cardb::elf_read(game, 0x395600, raw, sizeof raw, err)) return false;
    float k[4];
    std::memcpy(k, raw, sizeof k);
    const float C0 = k[0], C1 = k[1], C2 = k[2], C3 = k[3];
    const float pih = 1.5707964f;
    const float a = static_cast<float>(angle_rad);
    const float x = a < 0 ? a + pih : pih - a;
    const float z = x * x;
    const float t3 = C3 * z;
    const float t2 = (C2 * z) * z;
    const float t1 = ((C1 * z) * z) * z;
    const float t0 = (((C0 * z) * z) * z) * z;
    float cc = (((1.0f + t3) + t2) + t1) + t0;
    cc = cc * x;
    const float sv = std::sqrt(1.0f - cc * cc);
    s = a < 0 ? -sv : sv;
    c = cc;
    return true;
}

}  // namespace

// Paint records of the save's car (FUN_00185EB0, port of model_material.py build_paint). `rec` = car DB record of the car.
// Records 4..8 are code constants; records 0..3 come from the DB (c = save s16 +0) or are the reset value (c == -1), and
// c == -2 takes the DB row of s16 +2 and replaces records 0 and 2 with the custom colour (hue s16 +4, sat +6, value +7).
void build_paint_records(const uint8_t* rec, const uint8_t* car_rec, Paint out[9], bool& maziora) {
    struct Raw { uint16_t hue; uint8_t sat, val, refl, alpha; };
    static const Raw kFixed[9] = {{0, 0, 0, 0, 0}, {0, 0, 0, 0, 0}, {0, 0, 0, 0, 0}, {0, 0, 0, 0, 0}, {0, 0, 0, 0, 255},
                                  {0, 0, 0, 0xAA, 0xAA}, {0, 0, 0, 0xAA, 0xDC}, {0, 0, 0, 0xAA, 0xFF}, {0, 0, 0x14, 100, 255}};
    const auto car_s16 = [car_rec](size_t o) -> int16_t {
        if (!car_rec) return 0;
        return static_cast<int16_t>(car_rec[o] | (car_rec[o + 1] << 8));
    };
    const auto car_u8 = [car_rec](size_t o) -> uint8_t {
        return car_rec ? car_rec[o] : 0;
    };
    const int c = car_s16(0);
    maziora = (c == -1);
    Raw raw[9];
    for (int i = 0; i < 9; ++i) raw[i] = kFixed[i];
    const int base = c == -2 ? car_s16(2) : c;
    for (int i = 0; i < 4; ++i) {
        const size_t p = 0x1AF4 + 16 * static_cast<size_t>(base < 0 ? 0 : base) + 4 * static_cast<size_t>(i);
        if (c == -1 || base < 0 || p + 4 > kRecBytes) {   // no paint: the reset value of the car description
            raw[i] = {0, 0, 0x80, 0, 255};
            continue;
        }
        raw[i] = {static_cast<uint16_t>(rec[p] | (rec[p + 1] << 8)), rec[p + 2], rec[p + 3], 0, 255};
    }
    if (c == -2) {
        const uint16_t hue = static_cast<uint16_t>(car_s16(4));
        for (int i : {0, 2}) raw[i] = {hue, car_u8(6), car_u8(7), 0, 255};
    }
    for (int i = 0; i < 9; ++i) {
        uint8_t rgb[3];
        hsv_rgb(raw[i].hue, raw[i].sat, raw[i].val, rgb);
        for (int k = 0; k < 3; ++k) out[i].rgb[k] = rgb[k] / 255.0f;
        out[i].refl = raw[i].refl / 255.0f;
        out[i].alpha = raw[i].alpha / 255.0f;
        out[i].valid = true;
    }
}

// FUN_001CB1F0 (byte exact, port of model_material.py hsv_rgb): hue in 1/6 degrees as stored, sat / val 0..255.
void hsv_rgb(uint16_t hue, uint8_t sat, uint8_t val, uint8_t rgb[3]) {
    if (sat == 0) {
        rgb[0] = rgb[1] = rgb[2] = val;
        return;
    }
    const int32_t h6 = static_cast<int32_t>(static_cast<uint16_t>(hue * 6 + 0x8000)) - 0x8000;   // ((x) & 0xFFFF) - 0x8000
    const int32_t sec = h6 / 360;                                                              // C truncation
    const int32_t r = h6 - 360 * sec;
    const int32_t v = val, sa = sat;
    const int32_t b4 = floordiv(v * (255 - sa), 255);
    const int32_t b5 = floordiv(v * (255 - floordiv(sa * r, 360)), 255);
    const int32_t b1 = floordiv(v * (255 - floordiv(sa * (360 - r), 360)), 255);
    int32_t out[3];
    switch (sec) {
        case 4: out[0] = b1; out[1] = b4; out[2] = v; break;
        case 3: out[0] = b4; out[1] = b5; out[2] = v; break;
        case 2: out[0] = b4; out[1] = v; out[2] = b1; break;
        case 1: out[0] = b5; out[1] = v; out[2] = b4; break;
        case 0: out[0] = v; out[1] = b1; out[2] = b4; break;
        default: out[0] = v; out[1] = b4; out[2] = b5; break;
    }
    for (int k = 0; k < 3; ++k) rgb[k] = static_cast<uint8_t>(out[k]);
}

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
    const TyreParams stock[2] = {tyre_at(rec, kFrontTyre), tyre_at(rec, kRearTyre)};
    out.carbon_bonnet = save.car_u8(0x32) == 1;
    out.carbon_boot = save.car_u8(0x33) == 1;
    {
        game::SheetSide sheets[game::kSheetSides];
        game::read_sheets(save.car_record(), sheets);
        auto scan = [](const game::SheetSide& s, bool& has_any, bool& luster) {
            has_any = false;
            luster = false;
            for (int l = 0; l < game::kSheetLayers; ++l) {
                if (s.layer[l].id >= 0) {
                    has_any = true;
                    if ((s.luster & (1u << l)) != 0) luster = true;
                }
            }
        };
        scan(sheets[0], out.sheet_bonnet, out.luster_bonnet);
        scan(sheets[1], out.sheet_sides, out.luster_sides);
    }
    // FUN_00360CF0 / FUN_00361BC0. Wheel record (0x2C bytes): name, rim colours at +8 (two of hue u16, sat, value; then the gloss), tyre
    // colours at +0x14, tyre id at +0x20, rim number at +0x28.
    constexpr size_t kWheelRec = 0x2C;
    std::vector<uint8_t> list;
    for (int ax = 0; ax < 2; ++ax) {
        CarSetup::WheelKind& kind = out.kind[ax];
        const uint8_t id = save.car_u8(ax == 0 ? 0x2B : 0x2F);
        const uint8_t* w = rec + 0x1BC8;
        if (id != 0) {
            if (list.empty() && !toc.read_entry(game, kWheelListToc, list, err)) return false;
            if (id * kWheelRec > list.size()) {
                err = "wheel outside the wheel list";
                return false;
            }
            w = &list[(id - 1) * kWheelRec];
        }
        const auto u32 = [&](size_t o) { uint32_t v; std::memcpy(&v, w + o, 4); return v; };
        kind.rim_id = id == 0 ? car_id : u32(0x28) + 0xDB;
        kind.tyre_id = u32(0x20);
        kind.pattern = save.car_u8(ax == 0 ? 0x29 : 0x2D);
        const auto paint = [&](size_t colour, size_t gloss) {
            Paint p;
            uint8_t rgb[3];
            hsv_rgb(static_cast<uint16_t>(w[colour] | (w[colour + 1] << 8)), w[colour + 2], w[colour + 3], rgb);
            for (int k = 0; k < 3; ++k) p.rgb[k] = rgb[k] / 255.0f;
            p.refl = w[gloss] / 255.0f;
            p.valid = true;
            return p;
        };
        for (size_t k = 0; k < 2; ++k) {
            kind.rim[k] = paint(8 + 4 * k, 0x10);
            kind.tyre[k] = paint(0x14 + 4 * k, 0x1C);
        }
        (ax == 0 ? out.front : out.rear) = size_up(stock[ax], save.car_u8(ax == 0 ? 0x2C : 0x30));
    }
    out.radius_front = f32(rec, kFrontTyre + 0x2C);
    out.radius_rear = f32(rec, kRearTyre + 0x2C);
    out.wheelbase = f32(rec, 0x218);
    const bool wide = save.car_u8(0x38) != 0;   // wide body: the wheels stand further out on each side
    const float track0 = f32(rec, 0x21C) + (wide ? 2.0f * f32(rec, 0x224) : 0.0f);
    const float track1 = f32(rec, 0x220) + (wide ? 2.0f * f32(rec, 0x228) : 0.0f);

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

    // FUN_00361530 (part records of the axles; FACT from static RE, verified on the disc for car 247). Axle a reads the
    // car DB record B = rec + 0x108 + 0x10 * a (bytes 0xC, 0xD, 0xE) and its tyre rim (the record of the same axle).
    // save[0x25] / save[0x26] are bytes of the save car record (both 0 for the stock car).
    for (int a = 0; a < 2; ++a) {
        const uint8_t* B = rec + 0x108 + 0x10 * a;
        WheelPart& wp = out.part[a];
        const int rim = static_cast<int>(stock[a].rim_in);   // the brakes stay with larger wheels
        // Rim inch -> pb[0], pb[3] (the table of FUN_00361530; rims above 22 in use the last row).
        if (rim < 12) {
            wp.pb[0] = 0; wp.pb[3] = 0;
        } else if (rim <= 14) {
            wp.pb[0] = 0; wp.pb[3] = static_cast<uint8_t>(rim - 11);   // 12 -> 1, 13 -> 2, 14 -> 3
        } else if (rim <= 17) {
            wp.pb[0] = 1; wp.pb[3] = static_cast<uint8_t>(rim - 11);   // 15 -> 4, 16 -> 5, 17 -> 6
        } else if (rim <= 20) {
            wp.pb[0] = 2; wp.pb[3] = static_cast<uint8_t>(rim - 11);   // 18 -> 7, 19 -> 8, 20 -> 9
        } else {
            wp.pb[0] = 3; wp.pb[3] = static_cast<uint8_t>(rim <= 22 ? rim - 11 : 12);   // 21 -> 10, 22 -> 11, >22 -> 12
        }
        wp.pb[4] = B[0xC] == 0 ? 2 : static_cast<uint8_t>(B[0xC] - 1);
        wp.pb[2] = B[0xE] == 0 ? 2 : static_cast<uint8_t>(B[0xE] - 1);
        if (B[0xD] == 0) {
            wp.pb[1] = 6;
        } else if (save.car_u8(0x25) == 0) {
            wp.pb[1] = static_cast<uint8_t>(B[0xD] - 1);
        } else {
            switch (save.car_u8(0x26)) {   // FUN_00361530 mapping of the save byte 0x26
                case 3: wp.pb[1] = 2; break;
                case 2: wp.pb[1] = 0; break;
                case 1: wp.pb[1] = 1; break;
                case 0: wp.pb[1] = 4; break;
                default: wp.pb[1] = 5; break;
            }
        }
    }

    build_paint_records(rec, save.car_record(), out.paint, out.maziora);

    // Toe through the game's sin / cos (audit 13.6): rear 0, front 0.068528 deg for the traced car.
    for (Wheel& w : out.wheel) {
        if (!game_sincos(game, static_cast<double>(w.toe_deg) * kPi / 180.0, w.toe_sin, w.toe_cos, err)) return false;
    }
    return true;
}

}  // namespace carsetup
