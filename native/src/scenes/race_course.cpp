#include "scenes/race_course.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>

#include "audio/sound_system.h"
#include "formats/car_db.h"
#include "formats/model_pkg.h"
#include "game/race_fx_params.h"
#include "formats/tim2.h"
#include "platform/log.h"
#include "ui/gs_draw.h"

namespace race {
namespace {

uint16_t le16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}
uint64_t le64(const uint8_t* p) { return le32(p) | (static_cast<uint64_t>(le32(p + 4)) << 32); }
float lef(const uint8_t* p) {
    const uint32_t v = le32(p);
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}

// Follow-camera formula (native/docs/scenes/race_camera_wheels.md item 1); lens in code.
constexpr double kCarY = 0.365;
// Body origin P above W (mean of the 4 wheel hubs) along U, car 247 (FACT measured from the dump). follow_up counts from it; the
// driven car has its own value in RaceCamera::hub_drop.
constexpr double kBodyAboveMeanHub = 0.3118759;
constexpr double kCameraTargetAboveHubs = 1.3;
constexpr double kCameraAngleDeg[5] = {6.0, 9.0, 12.0, 17.0, 22.0};
constexpr uint8_t kDefaultCameraAngleIdx = 2;   // 12 deg (FUN_00313B20(0)+0x21D69)
constexpr double kDegToRad = 0.017453292519943295;
constexpr double kFocalX = 614.714, kFocalAspect = 0.9125;
constexpr uint32_t kEnvSize = 128;
constexpr uint32_t kGlowSize = 128;   // the glow map of the road (view 3)
// Reflection map camera (FUN_00155F20, race_start.md 28): from the body origin + kEnvEyeUp toward the main eye lowered by kEnvTargetDown; the sky
// uses the main camera turned round, with 1/5 of its focal length.
constexpr double kEnvEyeUp = 0.5, kEnvTargetDown = 1.57, kEnvFocal = 32.0, kEnvSkyFocal = kFocalX / 5.0;
// Sun glare of the map: a half sphere (TOC 2857, radius 10) seen with focal length 1000 so that it fills the map, black material, specular only.
constexpr size_t kEntryGlare = 2857;
constexpr float kHeadlightOnCar = 0.25f;
constexpr float kHeadlightReach = 20.0f;
constexpr size_t kEntryHeadlight = 2867;   // beam of the headlights
constexpr double kGlareRadius = 10.0, kGlareFocal = 1000.0;
constexpr double kCarPitch = 0.00242;
constexpr float kMirrorX = 192.0f, kMirrorY = 72.0f, kMirrorW = 256.0f, kMirrorH = 64.0f;
constexpr double kMirrorFocal = 122.943;
constexpr float kMirrorNear = 2.0f;   // a car whose middle is nearer is left out (GUESS)
constexpr float kLampNear = 1.0f, kLampFar = 2000.0f;   // far plane of the race view
constexpr double kSkyTransZ = 32502.252;   // camera-centred sky matrix, race_start.md 11.2
// Stage environment record of the TEST COURSE (ELF SLPM_660.22 at 0x3ADFA0, race_start.md 16.1): FOGCOL +4, course fog window
// near / far +8 / +0xC, hill colour +0x18 and window +0x1C / +0x20, sky colour +0x7C and window +0x80 / +0x84, background +0. The constants
// are the fallback when the ELF cannot be read.
// Scene record of a course (CourseInfo::scene_record): sun angles +0x24 / +0x28 (degrees), ground glow stretch +0x34 / +0x38 (FUN_0018B5F0), map darkening +0x40, glare +0x48 and its exponent +0x4C
// +0x18 sky, +0x1C hills and +0x20 ground glow of the sun shown (FUN_0018D370); without the sky only the background colour and the mist are seen,
// +0x5C draw distance of the course objects [GUESS]; the stage (fog) record is at +0x60. The ground glow is 2 pictures after the sun.
constexpr uint32_t kStageOffset = 0x60;
struct FogWin {
    float nearv, farv, draw = 0;
};
constexpr float kNear = 0.5f;
constexpr float kGuardX = 2000.0f, kGuardY = 1400.0f;   // half size of the area the VU programs draw in, px (camera +0xA0, +0xA4)
constexpr int kMistW = 64, kMistH = 56;                   // size of view 9, the small picture of the mist
constexpr float kMistScale = 10.0f;                       // main view / view 9
constexpr int kMistAtlasW = 512, kMistAtlasH = 512;       // ours: one cell per puff
constexpr int kMistGain = 16;                             // ours: brightness of the copy that is added to the frame
constexpr float kEnvNear = 0.2f;   // the reflection map camera is 0.5 m above the ground
constexpr float kSmokeSide = 2.0f;   // smoke quad side / particle size (VU1 program: +-size)
constexpr float kBackground[3] = {150.0f / 255.0f, 175.0f / 255.0f, 210.0f / 255.0f};

struct Pic {
    int w = 0, h = 0;
    uint64_t tex0 = 0;
    std::vector<uint8_t> rgba;   // GS alpha (0x80 = 1.0)
};

// TIM2 of the course packages: format 1 (byte 5) = pictures at +0x80, each aligned to 0x80; format 0 = +0x10.
bool decode_tim2_blob(const std::vector<uint8_t>& blob, std::vector<Pic>& out, std::string& err) {
    if (blob.size() < 16 || std::memcmp(blob.data(), "TIM2", 4) != 0) {
        err = "course TIM2: bad magic";
        return false;
    }
    const uint16_t count = le16(blob.data() + 6);
    size_t pos = blob[5] == 1 ? 0x80 : 0x10;
    for (uint16_t n = 0; n < count; ++n) {
        Tim2Picture p;
        if (!tim2_read_picture_header(blob, pos, p) || p.total == 0) {
            err = "course TIM2: bad picture header";
            return false;
        }
        // The TEX0 PSM field of these pictures is not reliable (kaido_course.tim2_pics): the image type gives the format.
        p.psm = p.img_type == 4 ? 0x14 : (p.img_type == 5 ? 0x13 : 0x00);
        Pic pic;
        std::vector<uint8_t> raw;
        if (!tim2_decode_rgba(blob, p, pic.rgba, err, &raw)) {
            err += " (picture " + std::to_string(n) + " of " + std::to_string(count) + ", off " + std::to_string(pos) + ", " +
                   std::to_string(p.width) + "x" + std::to_string(p.height) + " img_type " + std::to_string(p.img_type) + " psm " +
                   std::to_string(p.psm) + " total " + std::to_string(p.total) + " img " + std::to_string(p.img_size) + " clut " +
                   std::to_string(p.clut_size) + " hdr " + std::to_string(p.hdr_size) + " blob " + std::to_string(blob.size()) + ")";
            return false;
        }
        pic.w = p.width;
        pic.h = p.height;
        pic.tex0 = p.tex0;
        const bool has = raw.size() == static_cast<size_t>(pic.w) * pic.h;
        for (size_t i = 0; 4 * i < pic.rgba.size(); ++i) pic.rgba[4 * i + 3] = has ? raw[i] : 128;
        out.push_back(std::move(pic));
        pos += p.total;
        if (blob[5] == 1) pos = (pos + 0x7F) & ~static_cast<size_t>(0x7F);
    }
    return true;
}

std::vector<uint8_t> slice(const std::vector<uint8_t>& d, size_t a, size_t b) {
    a = std::min(a, d.size());
    b = std::min(b, d.size());
    return std::vector<uint8_t>(d.begin() + a, d.begin() + b);
}

// Texture rule of one descriptor type (race_start.md 12.1: sub-part header of TOC 14192 at 0x36DB0, 0xA0 bytes each).
struct Rule {
    int pic = -1;                    // global picture index
    int tw = 1, th = 1;              // atlas size from the TIM2 TEX0
    int ws = 0, wt = 0, minu = 0, maxu = 0, minv = 0, maxv = 0;
    bool road = false;               // header flag 0x01000000 and key below 50: its texture alpha is the strength of the sun glow
    bool lamp = false;               // header flag 0x01000000: the headlights light it (short courses 13, 14 and 18: no road has it)
    bool ate = false;
    bool flat = false;               // PRIM without TME: vertex colours only
    bool full = false;               // header flag 0x40 clear: the VU program does not halve the vertex colours
    bool env = true;                 // drawn into the reflection map as well
    bool cull = false;               // header flag 0x10: the VU program drops back faces
    float tint[3] = {1, 1, 1};       // header +0x20
    uint32_t cut = 0;                // header flags 0x60000: what happens at the draw distance (RaceCourse::far_plane)
    uint8_t blend = 0;               // PRIM ABE: low byte of ALPHA (0x44 mix, 0x48 add, 0x42 subtract), 0 = opaque
};

struct VBatch {
    std::vector<float> pos;          // 3 per vertex
    std::vector<int16_t> uv;         // 2 per vertex (s16 / 4096)
    std::vector<uint8_t> col;        // 4 per vertex; byte 3 bit 0 = strip restart (ADC)
    bool flip = false;               // w of the lower box corner is negative: the strip starts with the other winding
};

struct Object {
    uint32_t type = 0;               // descriptor type (texture rule), 0 for sky chains
    std::vector<VBatch> batches;
};

// Port of kaido_course.find_chains: DMA chains whose first payload is STCYCL(2,2) + UNPACK V4-32 x2 @ 0x8000.
std::vector<std::pair<size_t, size_t>> find_chains(const std::vector<uint8_t>& d) {
    std::vector<std::pair<size_t, size_t>> out;
    const size_t n = d.size();
    size_t j = 0;
    auto is_head = [&](size_t o) {
        const uint64_t tag = le64(d.data() + o);
        return ((tag >> 28) & 7) == 1 && (tag & 0xFFFF) && le32(d.data() + o + 16) == 0x01000202u &&
               le32(d.data() + o + 20) == 0x6C028000u;
    };
    while (j + 32 <= n) {
        if (is_head(j)) {
            const size_t s = j;
            size_t o = j;
            while (o + 32 <= n) {
                const uint64_t t = le64(d.data() + o);
                const uint64_t q = t & 0xFFFF;
                if (((t >> 28) & 7) == 1 && q && le32(d.data() + o + 16) == 0x01000202u &&
                    le32(d.data() + o + 20) == 0x6C028000u) {
                    o += 16 + 16 * q;
                } else {
                    break;
                }
            }
            const size_t end = o + 16;
            out.emplace_back(s, end);
            j = end;
        } else {
            j += 16;
        }
    }
    return out;
}

// Port of kaido_course.decode_chain2: one DMA CNT packet = one batch. Slots: +2 position V3-32, +3 UV V2-16, +5 V4-8.
std::vector<VBatch> decode_chain(const std::vector<uint8_t>& d, size_t s, size_t e) {
    std::vector<VBatch> out;
    size_t o = s;
    while (o + 16 <= e) {
        const uint64_t tag = le64(d.data() + o);
        const size_t qwc = tag & 0xFFFF;
        const size_t po = o + 16, pe = o + 16 + qwc * 16;
        if (pe > d.size()) break;
        VBatch b;
        size_t cur = po;
        while (cur + 4 <= pe) {
            const uint32_t v = le32(d.data() + cur);
            cur += 4;
            const uint32_t cmd = (v >> 24) & 0x7F, num = (v >> 16) & 0xFF, imm = v & 0xFFFF;
            if ((cmd & 0x60) == 0x60) {
                static const uint32_t kBits[4] = {32, 16, 8, 5};
                const uint32_t comps = ((cmd >> 2) & 3) + 1, bits = kBits[cmd & 3];
                const size_t nb = (static_cast<size_t>(num) * comps * bits + 31) / 32 * 4;
                const uint32_t addr = imm & 0x3FF;
                if ((cmd & 15) == 12 && num == 2 && addr == 0 && cur + 32 <= d.size()) {
                    b.flip = lef(d.data() + cur + 12) < 0;
                } else if ((cmd & 15) == 8 && addr % 4 == 2 && cur + 12ull * num <= d.size()) {
                    b.pos.resize(3ull * num);
                    for (uint32_t i = 0; i < num; ++i)
                        for (int k = 0; k < 3; ++k) b.pos[3 * i + k] = lef(d.data() + cur + 12 * i + 4 * k);
                } else if ((cmd & 15) == 5 && addr % 4 == 3 && cur + 4ull * num <= d.size()) {
                    b.uv.resize(2ull * num);
                    for (uint32_t i = 0; i < num; ++i)
                        for (int k = 0; k < 2; ++k) b.uv[2 * i + k] = static_cast<int16_t>(le16(d.data() + cur + 4 * i + 2 * k));
                } else if ((cmd & 15) == 2 && addr % 4 == 1 && cur + static_cast<size_t>(num) <= d.size()) {
                    // V1-8: only the strip flags; the object has the colour of its header (posts, cables).
                    b.col.assign(4ull * num, 255);
                    for (uint32_t i = 0; i < num; ++i) b.col[4 * i + 3] = d[cur + i];
                } else if ((cmd & 15) == 14 && addr % 4 == 1 && cur + 4ull * num <= d.size()) {
                    b.col.assign(d.begin() + cur, d.begin() + cur + 4ull * num);
                }
                cur = (cur + nb + 3) & ~static_cast<size_t>(3);
            }
        }
        if (!b.pos.empty()) out.push_back(std::move(b));
        o = pe;
    }
    return out;
}

// One draw state of a run of triangles.
enum FlatKey { kFlatFull = 1, kFlatCull = 2, kFlatCut = 4, kFlatDrop = 8 };   // whole vertex colour (else half of it as under a picture), back faces dropped, header flags 0x40000 and 0x20000
struct Key {
    int kind = 0;        // 0 vertex colours without a picture, 1 texture rule of a type, 2 texture rule of the sky or the hills
    int id = 0;          // rule; kind 0: bits of FlatKey and 0x100 * blend
    uint32_t views = ~0u;   // bit 0 = the picture of the player, 1 = the mirror, 3 = the reflection map
    bool operator==(const Key& o) const { return kind == o.kind && id == o.id && views == o.views; }
};

struct Run {
    Key key;
    uint32_t first = 0, count = 0;   // index range
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    int section = -1;
};

struct Builder {
    int section = -1;
    std::vector<ModelVertex> verts;
    std::vector<uint32_t> idx;
    std::vector<Run>* runs = nullptr;
    bool split = false;   // the next batch starts a new run

    // Triangle assembly of course_render.triangles: strip of the batch, restart on ADC (col[i][3] & 1).
    // tint: colour of the sub-part header, multiplies the vertex colours.
    void add(const VBatch& b, const Key& key, bool drop_textured = false, const float* tint = nullptr) {
        const size_t n = b.pos.size() / 3;
        if (n < 3 || b.col.size() < 4 * n) return;
        const bool notex = b.uv.size() != 2 * n;
        if (!notex && drop_textured) return;   // an object without a picture mapping: only its flat batches are drawn
        const uint32_t base = static_cast<uint32_t>(verts.size());
        for (size_t i = 0; i < n; ++i) {
            ModelVertex v{};
            v.pos[0] = b.pos[3 * i];
            v.pos[1] = b.pos[3 * i + 1];
            v.pos[2] = b.pos[3 * i + 2];
            if (!notex) {
                v.uv[0] = b.uv[2 * i] / 4096.0f;
                v.uv[1] = b.uv[2 * i + 1] / 4096.0f;
            }
            v.col[0] = b.col[4 * i];
            v.col[1] = b.col[4 * i + 1];
            v.col[2] = b.col[4 * i + 2];
            for (int k = 0; tint && k < 3; ++k) v.col[k] = static_cast<uint8_t>(std::clamp(static_cast<float>(v.col[k]) * tint[k], 0.0f, 255.0f));
            v.col[3] = b.col[4 * i + 3] & 0xFE;   // twice the alpha of the GS
            v.spare = 1.0f;
            verts.push_back(v);
        }
        const Key k = notex && key.kind != 0 ? Key{0, 0, key.views} : key;
        const uint32_t first = static_cast<uint32_t>(idx.size());
        for (size_t i = 2; i < n; ++i) {
            if (b.col[4 * i + 3] & 1) continue;
            // The winding alternates with the place in the batch, not with the place in the strip (FORMATS.md 10.6).
            const bool even = (i % 2 == 0) != b.flip;
            const uint32_t a = static_cast<uint32_t>(even ? i - 2 : i - 1), c = static_cast<uint32_t>(even ? i - 1 : i - 2);
            idx.push_back(base + a);
            idx.push_back(base + c);
            idx.push_back(base + static_cast<uint32_t>(i));
        }
        const uint32_t cnt = static_cast<uint32_t>(idx.size()) - first;
        if (!cnt) return;
        if (!split && !runs->empty() && runs->back().key == k && runs->back().first + runs->back().count == first) {
            runs->back().count += cnt;
        } else {
            runs->push_back(Run{k, first, cnt});
            runs->back().section = section;
            split = false;
        }
        Run& run = runs->back();
        for (size_t i = 0; i < 3 * n; ++i) {
            run.lo[i % 3] = std::min(run.lo[i % 3], b.pos[i]);
            run.hi[i % 3] = std::max(run.hi[i % 3], b.pos[i]);
        }
    }
};

void cross(const double a[3], const double b[3], double o[3]) {
    o[0] = a[1] * b[2] - a[2] * b[1];
    o[1] = a[2] * b[0] - a[0] * b[2];
    o[2] = a[0] * b[1] - a[1] * b[0];
}
// A draw of the model program for a target of another size than the frame.
void fit_target(ModelDraw& d, const garage::Garage3D::RaceView& v) {
    if (v.width == d.vs.target[0]) return;
    d.vs.target[0] = v.width;
    d.vs.target[1] = v.height;
    d.vs.xyoff[0] = modelxf::kCentreGs - 0.5f * v.width;
    d.vs.xyoff[1] = modelxf::kCentreGs - 0.5f * v.height;
}
void normalise(double v[3]) {
    const double l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    for (int i = 0; i < 3; ++i) v[i] /= l;
}
double dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// course_render.rules_camera + chase-camera formula (race_camera_wheels.md item 1).
bool make_start_camera(const game::CourseInfo& ci, const std::vector<uint8_t>& poly, const IFileSource& game, uint32_t car_id, uint8_t cam_opt,
                       RaceCamera& cam, std::string& err) {
    uint32_t length_mm = 0, height_mm = 0;
    if (!cardb::dimensions_of_car(game, car_id, length_mm, height_mm, err)) return false;
    const uint8_t angle_idx = cam_opt < 5 ? cam_opt : kDefaultCameraAngleIdx;
    const double d = static_cast<double>(length_mm) * 0.5 / 1000.0 + 4.5;
    const double h = static_cast<double>(height_mm) * 0.5 / 1000.0;
    const double angle_rad = kCameraAngleDeg[angle_idx] * kDegToRad;
    const double follow_back = d * std::cos(angle_rad);
    const double follow_up = d * std::sin(angle_rad) + h - kBodyAboveMeanHub;
    const double target_up = kCameraTargetAboveHubs - kBodyAboveMeanHub;

    // The slot, its neighbours on the course line and the two edges. The line and its edges are seen from a car that drives against
    // the order of the points (direction 0).
    const game::CourseLine line(poly);
    const int sec = ci.start_section, at = ci.start_point, ahead = ci.sel.dir ? 1 : -1;
    if (!line.point(sec, at, 0, cam.slot) || !line.point(sec, at + ahead, 0, cam.slot_ahead) || !line.point(sec, at - ahead, 0, cam.slot_behind) ||
        !line.point(sec, at, ci.sel.dir ? 2 : 1, cam.slot_right) || !line.point(sec, at, ci.sel.dir ? 1 : 2, cam.slot_left)) {
        err = "course line: start slot not found";
        return false;
    }
    double P[3] = {cam.slot[0], cam.slot[1] + kCarY, cam.slot[2]};
    const double N[3] = {cam.slot_behind[0], cam.slot_behind[1], cam.slot_behind[2]};
    double f[3] = {P[0] - N[0], 0.0, P[2] - N[2]};
    normalise(f);
    const double up0[3] = {0, 1, 0};

    // Traced car frame (F, U, R) from the clockwise OVAL test-course start (game physics state, not a general rule).
    // Use it only when the derived horizontal forward agrees with the traced F (normalised x/z dot > 0.9999);
    // otherwise fall back to the general derivation from the start polyline normal N and kCarPitch.
    constexpr double kTracedF[3] = {-0.0979796648, 0.00241690851, -0.995185494};
    constexpr double kTracedU[3] = {1.97007321e-05, 0.999997079, 0.00242665433};
    constexpr double kTracedR[3] = {0.995188475, 0.000218156725, -0.0979794264};
    const double traced_xz_len = std::hypot(kTracedF[0], kTracedF[2]);
    const double horiz_dot = (f[0] * kTracedF[0] + f[2] * kTracedF[2]) / traced_xz_len;
    const bool use_traced = horiz_dot > 0.9999;

    double uc[3], rc[3];
    if (use_traced) {
        for (int i = 0; i < 3; ++i) {
            f[i] = kTracedF[i];
            uc[i] = kTracedU[i];
            rc[i] = kTracedR[i];
        }
    } else {
        f[1] += kCarPitch;
        normalise(f);
        cross(f, up0, rc);
        normalise(rc);
        cross(rc, f, uc);
    }

    static bool logged = false;
    if (!logged) {
        logged = true;
        log_info("race start camera: using %s car frame (horiz_dot=%.6f), car=%u L=%u H=%u opt=%u -> back=%.5f up=%.6f target_up=%.6f",
                 use_traced ? "traced" : "derived", horiz_dot, car_id, length_mm, height_mm,
                 static_cast<unsigned>(angle_idx), follow_back, follow_up, target_up);
    }
    double eye[3], tgt[3];
    for (int i = 0; i < 3; ++i) {
        eye[i] = P[i] - follow_back * f[i] + follow_up * uc[i];
        tgt[i] = P[i] + target_up * uc[i];
    }
    double fw[3] = {tgt[0] - eye[0], tgt[1] - eye[1], tgt[2] - eye[2]};
    normalise(fw);
    double rt[3], up[3];
    cross(fw, up0, rt);
    normalise(rt);
    cross(rt, fw, up);
    const double fx = kFocalX, fy = kFocalX * kFocalAspect;
    double col[4][3];   // columns of the matrix: x, y, (0), w
    for (int i = 0; i < 3; ++i) {
        col[0][i] = 2048 * fw[i] + fx * rt[i];
        col[1][i] = 2048 * fw[i] - fy * up[i];
        col[2][i] = 0;
        col[3][i] = fw[i];
    }
    for (int c = 0; c < 4; ++c) {
        for (int r = 0; r < 3; ++r) cam.mvp[r * 4 + c] = col[c][r];
        cam.mvp[12 + c] = -dot(col[c], eye);
    }
    for (int i = 0; i < 3; ++i) {
        cam.eye[i] = eye[i];
        cam.target[i] = tgt[i];
        cam.car[0 + i] = f[i];
        cam.car[4 + i] = uc[i];
        cam.car[8 + i] = rc[i];
        cam.car[12 + i] = P[i];
    }
    cam.car[15] = 1.0;
    cam.follow_back = follow_back;
    cam.follow_up = follow_up;
    cam.target_up = target_up;
    cam.seat = game::seat_point(length_mm, height_mm);
    return true;
}

// Chains of the sky (chunk 2) and the hills (chunk 3) of a course package: chunk = {count 3, off0, off1, off2}; sub-entry 1 = {count n,
// n x {program, 0, 0, 0}, n x 0xA0 sub-part headers}, sub-entry 2 = {count, 0, 0, 0, n x {number, views, -, 0}}. Chain k uses number k.
struct ChainRule {
    uint32_t views = 0;     // bit 0 = the picture of the player, bit 3 = the reflection map
    size_t header = 0;
};
std::vector<ChainRule> chain_rules(const std::vector<uint8_t>& c) {
    std::vector<ChainRule> out;
    if (c.size() < 16) return out;
    const size_t o1 = le32(c.data() + 8), o2 = le32(c.data() + 12);
    if (o1 + 4 > c.size()) return out;
    const uint32_t cnt = le32(c.data() + o1);
    for (uint32_t k = 0; k < cnt; ++k) {
        ChainRule r;
        r.header = o1 + 0x10 * (1 + static_cast<size_t>(cnt)) + 0xA0 * static_cast<size_t>(k);
        const size_t view = o2 + 0x14 + 0x10 * static_cast<size_t>(k);
        if (r.header + 0xA0 > c.size() || view + 4 > c.size()) break;
        r.views = le32(c.data() + view);
        out.push_back(r);
    }
    return out;
}

}  // namespace

bool RaceCourse::load(Renderer& r, const IFileSource& game, const game::CourseSelect& sel, std::string& err, uint32_t car_id, uint8_t cam_opt,
                      bool spectators) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    game::CourseInfo ci;
    if (!game::load_course_info(game, sel, ci, err)) return false;
    r_ = &r;
    {
        std::string es;
        if (!game::load_race_fx(game, es)) log_info("race course: effect parameters not read (%s)", es.c_str());
        weather_tick_ = -1;
        if (!weather_.load(game, sel.weather, sel.night, es)) log_info("race course: weather parameters not read (%s)", es.c_str());
        petal_tick_ = -1;
        if (!petals_.load(game, sel.course, sel.weather, sel.night != 0, es)) log_info("race course: petals not read (%s)", es.c_str());
        air_tick_ = -1;
        if (!air_.load(game, sel.course, sel.weather, sel.night != 0, es)) log_info("race course: moths, leaves, mist not read (%s)", es.c_str());
        if (weather_.any()) {
            const std::vector<uint8_t> px(8 * 8 * 4, 255);
            if (!r.create_texture(8, 8, px.data(), weather_tex_, es)) log_info("race course: weather texture: %s", es.c_str());
        }
    }
    {   // FX particle textures from TOC 19740 (SLPM_660.22 particle descriptor table 0x003CC700):
        //   pic[13] @0x8780 / CLUT 0x8B80 -> asphalt tyre smoke (type 0)
        //   pic[15] @0x9880 / CLUT 0x9C80 -> spray of a wet road (type 1); pic[4] and pic[5], 64 x 64 -> mud (types 10 and 11)
        //   pic[6]  @0x4C00 / CLUT 0x5000 -> dirt/grass dust (types 5 to 9)
        //   pic[2]  @0x1200 / CLUT 0x1600 -> tyre marks (FUN_0037B550: picture number 2)
        std::vector<uint8_t> sd;
        std::string es;
        if (toc.read_entry(game, 19740, sd, es) && sd.size() >= 0x9C80 + 1024) {
            auto decode_fx = [&](size_t img_off, size_t clut_off, int alpha_mul, GpuTexture& dst, const char* name, int side = 32) {
                std::vector<uint8_t> px(static_cast<size_t>(side * side * 4));
                for (int i = 0; i < side * side; ++i) {
                    const uint32_t e = sd[img_off + i];
                    const uint32_t f = (e & 0xE7u) | ((e & 8u) << 1) | ((e & 16u) >> 1);
                    const uint8_t* c = &sd[clut_off + 4 * f];
                    px[4 * i + 0] = c[0];
                    px[4 * i + 1] = c[1];
                    px[4 * i + 2] = c[2];
                    px[4 * i + 3] = static_cast<uint8_t>(alpha_mul ? std::min(255, (c[3] * 255 * alpha_mul + 64) / 128) : c[3]);   // 0 = raw
                }
                if (!r.create_texture(side, side, px.data(), dst, es)) log_info("race course: %s texture: %s", name, es.c_str());
            };
            decode_fx(0x8780, 0x8B80, 1, smoke_tex_, "smoke");
            decode_fx(0x4C00, 0x5000, 1, dirt_tex_, "dirt");
            decode_fx(0x9880, 0x9C80, 0, spray_tex_, "spray");
            decode_fx(0x5480, 0x5880, 0, stir_tex_[1], "road petal");   // picture 7
            decode_fx(0x6580, 0x6980, 1, stir_tex_[0], "road leaf");    // picture 9
            decode_fx(0x2300, 0x3300, 1, mud_tex_[0], "mud 0", 64);
            decode_fx(0x3780, 0x4780, 1, mud_tex_[1], "mud 1", 64);
            decode_fx(0x0100, 0x0500, 0, flame_tex_[0], "flame 0");
            decode_fx(0x0980, 0x0D80, 0, flame_tex_[1], "flame 1");
            decode_fx(0x1200, 0x1600, 1, skid_tex_, "skid");
            if (!weather_.snow().empty()) decode_fx(0x9000, 0x9400, 1, air_tex_[4], "snow");   // picture 14
            if (!weather_.mist().empty()) {
                decode_fx(0x7680, 0x7A80, 0, mist_tex_, "weather mist");   // picture 11 (FUN_0037BCA0)
                if (!r.create_render_target(kMistAtlasW, kMistAtlasH, mist_target_, es) ||
                    !r.create_render_target(kMistAtlasW, kMistAtlasH, mist_sum_, es)) log_info("race course: mist target: %s", es.c_str());
            }
            if (petals_.any()) decode_fx(0x5D00, 0x6100, 1, petal_tex_, "petal");   // picture 8 (FUN_00378990)
            if (!air_.moths().empty()) decode_fx(0x1A80, 0x1E80, 1, air_tex_[0], "moth");   // picture 3 (FUN_0037AAA0)
            if (!air_.leaves().empty()) {   // pictures 9 and 10 (FUN_00378A10)
                decode_fx(0x6580, 0x6980, 1, air_tex_[1], "leaf 0");
                decode_fx(0x6E00, 0x7200, 1, air_tex_[2], "leaf 1");
            }
            if (!air_.clouds().empty() && sd.size() >= 0xA500 + 1024) decode_fx(0xA100, 0xA500, 1, air_tex_[3], "mist");   // picture 16 (FUN_00384030)
        } else {
            log_info("race course: smoke texture not read (%s)", es.c_str());
        }
    }
    if (sel.night) {
        std::vector<uint8_t> d;   // 0x40 bytes of header, then 64 x 64 RGBA with raw alpha
        std::string es;
        if (!toc.read_entry(game, kEntryHeadlight, d, es) || d.size() < 0x40 + 64 * 64 * 4 || !r.create_texture(64, 64, d.data() + 0x40, headlight_tex_, es))
            log_info("race course: headlight picture: %s", es.c_str());
    }
    std::vector<uint8_t> poly, d1;
    if (!toc.read_entry(game, ci.line, poly, err) || !toc.read_entry(game, ci.textures, d1, err)) return false;
    // Package = {count, offsets}; an entry ends where the next one starts.
    const auto part = [](const std::vector<uint8_t>& d, uint32_t k) {
        const uint32_t n = d.size() >= 4 ? le32(d.data()) : 0;
        if (k >= n || 4 * (static_cast<size_t>(n) + 1) > d.size()) return std::vector<uint8_t>{};
        return slice(d, le32(d.data() + 4 + 4 * k), k + 1 < n ? le32(d.data() + 8 + 4 * k) : d.size());
    };
    if (!make_start_camera(ci, poly, game, car_id, cam_opt, start_cam_, err)) return false;

    // Pictures: the two TIM2 files of the texture package, then the file of each section class.
    std::vector<Pic> texs;
    const auto add_tim2 = [&](const std::vector<uint8_t>& blob) {
        std::vector<Pic> v;
        if (blob.size() >= 0x40 && !decode_tim2_blob(blob, v, err)) return false;   // 0x20 bytes = empty
        for (Pic& p : v) texs.push_back(std::move(p));
        return true;
    };
    if (!add_tim2(part(d1, 0))) return false;
    const int n_a = static_cast<int>(texs.size());
    if (!add_tim2(part(d1, 1))) return false;
    const int n_ab = static_cast<int>(texs.size());
    // Signs whose picture changes (FUN_0018A1E0): records of 0x58 bytes {file (-1 = course), mirror in direction 0, count, ticks per
    // picture, now, number, pictures[16]}, ended by a record without pictures.
    pic_anims_.clear();
    const std::vector<uint8_t> anims = part(d1, 6);
    for (size_t at = 0; at + 0x58 <= anims.size() && le32(anims.data() + at + 0x14) != 0; at += 0x58) {
        const uint8_t* a = anims.data() + at;
        if (le32(a) != 0xFFFFFFFFu || le32(a + 0x0C) == 0) continue;
        PicAnim an;
        an.period = static_cast<int>(le32(a + 0x0C));
        for (uint32_t k = 0; k < std::min(le32(a + 0x14), 16u); ++k) an.frames.push_back(static_cast<size_t>(n_a) + le32(a + 0x18 + 4 * k));
        const auto [lo, hi] = std::minmax_element(an.frames.begin(), an.frames.end());
        if (*hi >= static_cast<size_t>(n_ab)) continue;
        if (sel.dir == 0 && le32(a + 4) != 0)   // FUN_0018A300
            for (size_t t = *lo; t <= *hi; ++t) {
                Pic& p = texs[t];
                for (int y = 0; y < p.h; ++y)
                    for (int x = 0; x < p.w / 2; ++x) {
                        const size_t i = static_cast<size_t>(y) * p.w + x, j = static_cast<size_t>(y) * p.w + p.w - 1 - x;
                        std::swap_ranges(p.rgba.begin() + static_cast<std::ptrdiff_t>(4 * i), p.rgba.begin() + static_cast<std::ptrdiff_t>(4 * i + 4), p.rgba.begin() + static_cast<std::ptrdiff_t>(4 * j));
                    }
            }
        pic_anims_.push_back(std::move(an));
    }

    // Texture rule per descriptor type from the 14192 sub-part header table (race_start.md 12.1 / 13.1).
    // A class package is {4, ..., TIM2, ..., {count, records, headers}}. Rule key = class * kClassStride + type.
    constexpr int kClassStride = 1024, kModelRules = 1000 * kClassStride, kBannerRules = kModelRules - 4, kHillRules = kModelRules - 40, kSkyRules = kModelRules - 80;
    std::map<int, Rule> rules;
    // Rule `id` from a sub-part header; n_c = first picture of its section class (bank 3).
    const auto add_rule = [&](int id, const uint8_t* h, int n_c) {
        if (!(le32(h + 0x48) & 0x10)) {
            Rule ru;
            ru.flat = true;
            ru.full = (le32(h) & 0x40u) == 0;
            ru.cull = (le32(h) & 0x10u) != 0;
            ru.cut = le32(h) & 0x60000u;
            ru.blend = (le32(h + 0x48) & 0x40) != 0 ? h[0x50] : 0;
            for (int i = 0; i < 3; ++i) ru.tint[i] = lef(h + 0x20 + 4 * i);
            rules[id] = ru;
            return true;
        }
        const int bank = h[0x45], blk = le16(h + 0x46);
        int gi = -1;
        if (bank == 0 && blk < n_a) gi = blk;
        else if (bank == 1 && n_a + blk < n_ab) gi = n_a + blk;
        else if (bank == 3 && n_c + blk < static_cast<int>(texs.size())) gi = n_c + blk;
        if (gi < 0) return false;
        const uint64_t cl = le64(h + 0x58), test = le64(h + 0x60), t0 = texs[gi].tex0;
        Rule ru;
        for (int i = 0; i < 3; ++i) ru.tint[i] = lef(h + 0x20 + 4 * i);
        ru.pic = gi;
        ru.tw = 1 << ((t0 >> 26) & 15);
        ru.th = 1 << ((t0 >> 30) & 15);
        ru.ws = static_cast<int>(cl & 3);
        ru.wt = static_cast<int>((cl >> 2) & 3);
        ru.minu = static_cast<int>((cl >> 4) & 0x3FF);
        ru.maxu = static_cast<int>((cl >> 14) & 0x3FF);
        ru.minv = static_cast<int>((cl >> 24) & 0x3FF);
        ru.maxv = static_cast<int>((cl >> 34) & 0x3FF);
        ru.ate = (test & 1) != 0 && (test & 0x0E) != 0;   // ATST NEVER with AFAIL FB_ONLY only keeps the depth
        ru.blend = (le32(h + 0x48) & 0x40) != 0 ? h[0x50] : 0;
        ru.cull = (le32(h) & 0x10u) != 0;
        ru.cut = le32(h) & 0x60000u;
        ru.lamp = (le32(h) & 0x01000000u) != 0;
        rules[id] = ru;
        return true;
    };
    const auto rule_key = [&](int kind, int id) { const Rule& ru = rules.at(id); return ru.flat ? Key{0, (ru.full ? kFlatFull : 0) | (ru.cull ? kFlatCull : 0) | (ru.cut & 0x40000u ? kFlatCut : 0) | (ru.cut & 0x20000u ? kFlatDrop : 0) | ru.blend << 8} : Key{kind, id}; };
    const auto key_blend = [&](const Key& k) { return k.kind == 0 ? static_cast<uint8_t>(k.id >> 8) : k.kind == 1 ? rules.at(k.id).blend : uint8_t{0}; };
    // Groups of pictures that face the camera: {count, offsets}; group {count, -, -, -, records}; record = sub-part header of 0x60 bytes
    // (+4 bank and picture, +0x30 number of places) and 0x30 bytes per place {position, size, colour, ...}. Type 0x200 = lamp glows; the
    // others are spectators (shown in battles, skipped in TEST RUN).
    street_lamps_.clear();
    spectators_.clear();
    shadow_lamps_.clear();
    const auto read_street_lamps = [&](const std::vector<uint8_t>& b, int n_c) {
        const uint32_t groups = b.size() >= 4 ? le32(b.data()) : 0;
        for (uint32_t g = 0; g < groups && 8 + 4 * static_cast<size_t>(g) <= b.size(); ++g) {
            const size_t at = le32(b.data() + 4 + 4 * g);
            if (at + 0x10 > b.size()) return;
            size_t p = at + 0x10;
            for (uint32_t n = le32(b.data() + at); n > 0 && p + 0x60 <= b.size(); --n) {
                const uint32_t flags = le32(b.data() + p);
                const uint32_t places = le32(b.data() + p + 0x30), pic = le32(b.data() + p + 4);
                const bool is_lamp = (flags & 0x200) != 0;
                const bool glow = is_lamp && (pic & 0xFFFF) == 0 && static_cast<int>(pic >> 16) < n_a;
                const bool shadows = (flags & 0x201) == 0x201;
                int spec_pic = -1;
                if (!is_lamp && spectators) {
                    const uint32_t bank = (pic >> 8) & 0xFFu;
                    const uint32_t blk = pic >> 16;
                    if (bank == 0 && static_cast<int>(blk) < n_a) spec_pic = static_cast<int>(blk);
                    else if (bank == 1 && n_a + static_cast<int>(blk) < n_ab) spec_pic = n_a + static_cast<int>(blk);
                    else if (bank == 3 && n_c + static_cast<int>(blk) < static_cast<int>(texs.size())) spec_pic = n_c + static_cast<int>(blk);
                }
                p += 0x60;
                if (p + 0x30 * static_cast<size_t>(places) > b.size()) return;
                for (uint32_t k = 0; k < places; ++k, p += 0x30) {
                    if (shadows) shadow_lamps_.push_back({lef(b.data() + p), lef(b.data() + p + 4), lef(b.data() + p + 8)});
                    if (glow) {
                        StreetLamp l;
                        for (int i = 0; i < 3; ++i) {
                            l.pos[i] = lef(b.data() + p + 4 * i);
                            l.col[i] = lef(b.data() + p + 0x10 + 4 * i);
                        }
                        l.size = lef(b.data() + p + 0x0C);
                        l.pic = pic >> 16;
                        street_lamps_.push_back(l);
                    } else if (spec_pic >= 0) {
                        StreetLamp s;
                        for (int i = 0; i < 3; ++i) {
                            s.pos[i] = lef(b.data() + p + 4 * i);
                            s.col[i] = lef(b.data() + p + 0x10 + 4 * i);
                        }
                        s.size = lef(b.data() + p + 0x0C);
                        s.pic = static_cast<size_t>(spec_pic);
                        spectators_.push_back(s);
                    }
                }
            }
        }
    };
    for (size_t ic = 0; ic < ci.classes.size(); ++ic) {
        std::vector<uint8_t> d2;
        if (!toc.read_entry(game, ci.classes[ic].types, d2, err)) return false;
        const int n_c = static_cast<int>(texs.size());
        if (!add_tim2(part(d2, 1))) return false;
        read_street_lamps(part(d2, 2), n_c);
        const std::vector<uint8_t> tb = part(d2, 3);
        const uint32_t types = tb.size() >= 16 ? le32(tb.data()) : 0;
        for (uint32_t ty = 0; ty < types; ++ty) {
            const size_t ho = 0x10 * (1 + static_cast<size_t>(types)) + 0xA0 * static_cast<size_t>(ty);
            if (ho + 0xA0 > tb.size()) break;
            const uint8_t* h = tb.data() + ho;
            // The game adds the glow map after the types with a key below 50 and draws the others over it.
            const int id = static_cast<int>(ic) * kClassStride + static_cast<int>(ty);
            if (add_rule(id, h, n_c) && le32(tb.data() + 0x10 * (1 + static_cast<size_t>(ty))) < 50) rules[id].road = !rules[id].flat && !rules[id].blend && sel.weather != 3;   // FUN_0013A7C0: no glow in the fog
        }
    }

    // Banners over the road: their pictures follow the course pictures (big 0, 1, small 2, 3).
    Builder banner_bld;
    std::vector<Run> banner_runs;
    banners_.clear();
    banner_draws_.clear();
    if (ci.banner_places) {
        std::vector<uint8_t> places, models, pics;
        if (!toc.read_entry(game, ci.banner_places, places, err) || !toc.read_entry(game, ci.banner_models, models, err) ||
            !toc.read_entry(game, ci.banner_pictures, pics, err))
            return false;
        const int n_b = static_cast<int>(texs.size());
        if (!add_tim2(pics)) return false;
        banner_bld.runs = &banner_runs;
        for (int k = 0; k < 4 && n_b + 4 <= static_cast<int>(texs.size()); ++k) {
            // Models 2 and 5 are the rest poses of the big and the small banner (0, 1, 3, 4: work buffers of the game).
            const std::vector<uint8_t> m = part(models, k < 2 ? 2 : 5);
            size_t q = m.size() < 0xB0 ? m.size() : 0x30 + static_cast<size_t>(le32(m.data() + 0x2C)) + 0x30 * static_cast<size_t>(le32(m.data() + 0x20)) + 0x80;
            if (q + 0xD0 > m.size()) break;
            uint8_t h[0xA0];
            std::memcpy(h, m.data() + q, sizeof h);
            h[0x45] = 3;
            h[0x46] = static_cast<uint8_t>(k);
            h[0x47] = 0;
            if (!add_rule(kBannerRules + k, h, n_b)) break;
            rules[kBannerRules + k].road = false;   // the glow lies on the ground
            const size_t dd = q + 0xA0 + (le32(m.data() + q) & 0x10000 ? 0x10 + static_cast<size_t>(le32(m.data() + q + 0xA0)) : 0);
            if (dd + 0x30 > m.size()) break;
            banner_bld.split = true;
            banner_first_[k] = banner_bld.verts.size();
            for (const VBatch& b : decode_chain(m, dd + 0x30, std::min(m.size(), dd + 0x40 + 0x10 * static_cast<size_t>(le32(m.data() + dd + 8)))))
                banner_bld.add(b, Key{1, kBannerRules + k});
            banner_first_[k + 1] = banner_bld.verts.size();
        }
        const uint32_t n = banner_runs.size() == 4 && places.size() >= 16 ? le32(places.data()) : 0;
        for (uint32_t i = 0; i < n && 0x40 + 0x30 * static_cast<size_t>(i) <= places.size(); ++i) {
            // Place = {size, picture, 0, 0, position, rotation in degrees}; the big ones face the driver, so they turn around for the downhill.
            const uint8_t* p = places.data() + 0x10 + 0x30 * i;
            const bool small = le32(p) != 0;
            BannerPlace b;
            const double yaw = (lef(p + 0x24) + (!small && sel.dir == 0 ? 180.0 : 0.0)) * kDegToRad;
            const float c = static_cast<float>(std::cos(yaw)), s = static_cast<float>(std::sin(yaw));
            const float w[16] = {c, 0, -s, 0, 0, 1, 0, 0, s, 0, c, 0, lef(p + 0x10), lef(p + 0x14), lef(p + 0x18), 1};
            std::copy(w, w + 16, b.world);
            b.look = (small ? 2 : 0) + (le32(p + 4) ? 1 : 0);
            for (int a = 0; a < 3; ++a) {
                const float r = a == 1 ? 2.0f : 8.0f;
                b.box.lo[a] = w[12 + a] - r;
                b.box.hi[a] = w[12 + a] + r;
            }
            banners_.push_back(b);
        }
        log_info("race course: %zu banners", banners_.size());
    }

    // Fog (race_start.md 16.1): windows and FOGCOL from the stage record of the ELF.
    float env_draw = 0.0f;   // draw distance of the reflection map
    FogWin fog_course{800.0f, 1600.0f}, fog_hill{500.0f, 2640.0f}, fog_sky{5000.0f, 10000.0f};
    float fog_col[3] = {192.0f, 216.0f, 230.0f}, hill_col[3], sky_col[3], background[3];
    std::copy(fog_col, fog_col + 3, hill_col);
    std::copy(fog_col, fog_col + 3, sky_col);
    std::copy(kBackground, kBackground + 3, background);
    bool show_sky = true, show_hills = true;
    {
        uint8_t rec[0x94], show[0x0C];
        std::string e;
        if (cardb::elf_read(game, ci.scene_record + kStageOffset, rec, sizeof rec, e)) {
            const auto colour = [&](size_t at, float out[3], float scale) {
                const uint32_t c = le32(rec + at);
                for (int i = 0; i < 3; ++i) out[i] = static_cast<float>((c >> (16 - 8 * i)) & 0xFF) * scale;
            };
            colour(0x04, fog_col, 1.0f);
            colour(0x18, hill_col, 1.0f);
            colour(0x7C, sky_col, 1.0f);
            // The TEST COURSE keeps the background measured on the oracle.
            if (sel.course != game::kCourseOval) colour(0x00, background, 1.0f / 255.0f);
            if (cardb::elf_read(game, ci.scene_record + 0x18, show, sizeof show, e)) {
                show_sky = le32(show) != 0;
                show_hills = le32(show + 4) != 0;
            }
            // Groups {draw distance, -, colour, near, far} from scene record +0x5C on, 0x14 bytes each: 0 course, 1 hills, 6 sky.
            // FUN_0018EADC: far = max(1.1 * draw distance, far).
            const auto window = [&](uint32_t group) {
                uint8_t g[0x14] = {};
                cardb::elf_read(game, ci.scene_record + 0x5C + 0x14 * group, g, sizeof g, e);
                return FogWin{lef(g + 0x0C), std::max(1.1f * lef(g), lef(g + 0x10)), lef(g)};
            };
            fog_course = window(0);
            if (split_) {
                fog_course = window(2);
                colour(2 * 0x14 + 0x04, fog_col, 1.0f);
                colour(2 * 0x14, background, 1.0f / 255.0f);
                show_hills = false;
            }
            draw_distance_ = fog_course.draw;
            fog_hill = window(1);
            // The reflection map has a draw distance and a fog of its own, group 4 (often black: only what is near shows on the car).
            const FogWin map = window(4);
            env_draw = env_draw_ = map.draw;
            draw_ = fog_course.draw;
            const FogWin mirror = window(7);
            mirror_far_ = mirror.draw;
            mirror_fog_[0] = mirror.farv;
            mirror_fog_[1] = static_cast<float>(255.0 / (static_cast<double>(mirror.farv) - mirror.nearv));
            colour(7 * 0x14 + 0x04, mirror_fog_ + 2, 1.0f);
            colour(7 * 0x14 + 0x04, mirror_back_, 1.0f / 255.0f);
            env_fog_[0] = map.farv;
            env_fog_[1] = static_cast<float>(255.0 / (static_cast<double>(map.farv) - map.nearv));
            colour(4 * 0x14 + 0x04, env_fog_ + 2, 1.0f);
            colour(4 * 0x14, env_back_, 1.0f / 255.0f);
            fog_sky = window(6);
            // Group 4 (the window of the car runs in a trace of the TEST COURSE) does not fit the car on the other courses; the course window does.
            car_fog_[0] = fog_course.nearv;
            car_fog_[1] = fog_course.farv;
            std::copy(fog_col, fog_col + 3, car_fog_ + 2);
            log_info("race fog: col %.0f %.0f %.0f, course %.0f/%.0f, hills %.0f/%.0f, sky %.0f/%.0f (stage record)", (double)fog_col[0],
                     (double)fog_col[1], (double)fog_col[2], (double)fog_course.nearv, (double)fog_course.farv, (double)fog_hill.nearv,
                     (double)fog_hill.farv, (double)fog_sky.nearv, (double)fog_sky.farv);
        } else {
            log_info("race fog: stage record not readable (%s): built-in windows", e.c_str());
        }
    }

    // Geometry: sky chains (14191 chunk 2), the sections, the hills (chunk 3, world-space).
    Builder bld;
    std::vector<Run> sky_runs, course_runs, rv_sky_runs;
    {   // sky / mountains: picture / ATE per chain from the 0xA0 sub-part headers of 14191 chunk 2 (race_start.md 16.2)
        const std::vector<uint8_t> c2 = part(d1, 2);
        const auto chains = find_chains(c2);
        const auto sky_rules = chain_rules(c2);
        const auto add_sky = [&](std::vector<Run>& runs, uint32_t view) {
            bld.runs = &runs;
            for (size_t oi = 0; oi < chains.size() && oi < sky_rules.size(); ++oi) {
                if (!(sky_rules[oi].views & view)) continue;
                const int id = kSkyRules + static_cast<int>(oi);
                if (!add_rule(id, c2.data() + sky_rules[oi].header, 0)) continue;
                for (const VBatch& b : decode_chain(c2, chains[oi].first, chains[oi].second)) bld.add(b, rule_key(2, id));
            }
        };
        if (show_sky && !split_) add_sky(sky_runs, 1);
        if (show_sky) add_sky(rv_sky_runs, 8);   // most courses have a small sky of its own for the reflection map (FUN_0018D370: the same switch)
    }
    bld.runs = &course_runs;
    int sections = 0;
    {
        std::vector<uint8_t> hides;
        std::string e;
        if (!toc.read_entry(game, ci.hides, hides, e)) hides.clear();
        load_sections(part(d1, 4), hides, ci, fog_course.draw);
    }
    for (size_t ic = 0; ic < ci.classes.size(); ++ic)
        for (uint32_t si = ci.classes[ic].first; si <= ci.classes[ic].last; ++si) {
            const auto known = std::find_if(sections_.begin(), sections_.end(), [&](const Section& s) { return s.file == si; });
            if (!sections_.empty() && known == sections_.end()) continue;   // the form of a section for other kinds of race
            bld.section = sections_.empty() ? -1 : static_cast<int>(known - sections_.begin());
            std::vector<uint8_t> d;
            if (!toc.read_entry(game, si, d, err)) return false;
            if (d.size() < 16) continue;
            const uint32_t n = le32(d.data());
            const auto chains = find_chains(d);
            bld.split = true;
            const size_t cnt = std::min<size_t>(n, chains.size());
            for (size_t k = 0; k < cnt; ++k) {
                const uint32_t ty = 16 * (k + 1) + 4 <= d.size() ? le32(d.data() + 16 * (k + 1)) : 0xFFFF;
                const int id = static_cast<int>(ic) * kClassStride + static_cast<int>(ty & 0xFFFF);
                Key key = rules.count(id) ? rule_key(1, id) : Key{};
                if (16 * (k + 1) + 8 <= d.size()) key.views = le32(d.data() + 16 * (k + 1) + 4);   // {type, views, order, 0}
                bld.split = true;   // every object has a box of its own
                for (const VBatch& b : decode_chain(d, chains[k].first, chains[k].second)) bld.add(b, key, false, rules.count(id) ? rules.at(id).tint : nullptr);
            }
            ++sections;
        }
    bld.section = -1;
    // START and GOAL gates: 0IVX models in course coordinates, pictures of the course (race_courses.md).
    int model_rule = kModelRules;
    const auto add_model = [&](const std::vector<uint8_t>& d, const float* place = nullptr) {
        if (d.size() < 0x90 || std::memcmp(d.data(), "0IVX", 4) != 0) return;
        const uint32_t meshes = le32(d.data() + 0x24);
        size_t p = 0x30 + static_cast<size_t>(le32(d.data() + 0x2C)) + 0x30 * static_cast<size_t>(le32(d.data() + 0x20));
        for (uint32_t m = 0; m < meshes && p + 0x80 <= d.size(); ++m) {
            if (!(le32(d.data() + p) & 0x10)) {
                p += 0x50;
                continue;
            }
            const uint32_t subs = le32(d.data() + p + 0x5C);
            size_t q = p + 0x80;
            for (uint32_t s = 0; s < subs && q + 0xB0 <= d.size(); ++s) {
                const size_t dd = q + 0xA0 + (le32(d.data() + q) & 0x10000 ? 0x10 + static_cast<size_t>(le32(d.data() + q + 0xA0)) : 0);
                if (dd + 0x10 > d.size()) return;
                const size_t chain = dd + 0x30, end = chain + 0x10 * (static_cast<size_t>(le32(d.data() + dd + 8)) + 1);
                if (end > d.size()) return;
                bld.split = true;
                const Key key = add_rule(model_rule, d.data() + q, 0) ? rule_key(1, model_rule) : Key{};
                rules[model_rule++].road = false;   // the gate and its line on the road come after the sun glow
                for (VBatch& b : decode_chain(d, chain, end)) {
                    for (size_t i = 0; place && i < b.pos.size(); ++i) b.pos[i] += place[i % 3];
                    bld.add(b, key);
                }
                q = end;
            }
            p = q + 0x30;
        }
    };
    for (uint32_t g : ci.gates) {
        std::vector<uint8_t> d;
        if (!toc.read_entry(game, g, d, err)) return false;
        add_model(d);
    }
    if (!cones_.load(r, part(d1, 5), err)) return false;
    for (int i = 0; i < RaceCones::kCones && cones_.any(); ++i) add_model(cones_.model(), cones_.place(i));
    // GYMKHANA arrow model (4th item of part 5, gymkhana.md 4.2): kept in local coordinates for per-frame placement.
    Builder arrow_bld;
    std::vector<Run> arrow_runs;
    arrow_draws_.clear();
    if (cones_.any() && !cones_.arrow_model().empty()) {
        const std::vector<uint8_t>& d = cones_.arrow_model();
        arrow_bld.runs = &arrow_runs;
        if (d.size() >= 0x90 && std::memcmp(d.data(), "0IVX", 4) == 0) {
            const uint32_t meshes = le32(d.data() + 0x24);
            size_t p = 0x30 + static_cast<size_t>(le32(d.data() + 0x2C)) + 0x30 * static_cast<size_t>(le32(d.data() + 0x20));
            for (uint32_t m = 0; m < meshes && p + 0x80 <= d.size(); ++m) {
                if (!(le32(d.data() + p) & 0x10)) {
                    p += 0x50;
                    continue;
                }
                const uint32_t subs = le32(d.data() + p + 0x5C);
                size_t q = p + 0x80;
                for (uint32_t s = 0; s < subs && q + 0xB0 <= d.size(); ++s) {
                    const size_t dd = q + 0xA0 + (le32(d.data() + q) & 0x10000 ? 0x10 + static_cast<size_t>(le32(d.data() + q + 0xA0)) : 0);
                    if (dd + 0x10 > d.size()) break;
                    const size_t chain = dd + 0x30, end = chain + 0x10 * (static_cast<size_t>(le32(d.data() + dd + 8)) + 1);
                    if (end > d.size()) break;
                    arrow_bld.split = true;
                    const Key key = add_rule(model_rule, d.data() + q, 0) ? rule_key(1, model_rule) : Key{};
                    rules[model_rule++].road = false;
                    for (VBatch& b : decode_chain(d, chain, end)) {
                        // Half the alpha: measured against PCSX2_ref, the reason is not found in the code (gymkhana.md 4.2).
                        for (size_t i = 3; i < b.col.size(); i += 4) b.col[i] = static_cast<uint8_t>(((b.col[i] >> 2) << 1) | (b.col[i] & 1));
                        arrow_bld.add(b, key);
                    }
                    q = end;
                }
                p = q + 0x30;
            }
        }
    }
    // Part 7 of the texture package holds one line model per corner; TEST RUN does not show them.
    bld.split = true;
    {   // hills: drawn with the course matrix and a fog of their own
        const std::vector<uint8_t> c3 = part(d1, 3);
        const auto chains = find_chains(c3);
        const auto hill_rules = chain_rules(c3);
        // Courses with a draw distance of 10 m for the hills show none.
        for (size_t oi = 0; oi < chains.size() && oi < hill_rules.size() && show_hills && fog_hill.farv > 20.0f; ++oi) {
            const int id = kHillRules + static_cast<int>(oi);
            if (!(hill_rules[oi].views & 1) || !add_rule(id, c3.data() + hill_rules[oi].header, 0)) continue;
            rules[id].env = (hill_rules[oi].views & 8) != 0;
            for (const VBatch& b : decode_chain(c3, chains[oi].first, chains[oi].second)) bld.add(b, rule_key(2, id));
        }
    }
    tri_count_ = bld.idx.size() / 3;

    // GPU resources.
    if (!r.create_static_buffer(bld.verts.data(), static_cast<uint32_t>(bld.verts.size() * sizeof(ModelVertex)),
                                BufferUsage::kVertex, vb_, err) ||
        !r.create_static_buffer(bld.idx.data(), static_cast<uint32_t>(bld.idx.size() * 4), BufferUsage::kIndex, ib_, err))
        return false;
    if (!banners_.empty() && !r.create_static_buffer(banner_bld.idx.data(), static_cast<uint32_t>(banner_bld.idx.size() * 4), BufferUsage::kIndex, banner_ib_, err))
        return false;
    if (!arrow_bld.idx.empty() &&
        (!r.create_static_buffer(arrow_bld.verts.data(), static_cast<uint32_t>(arrow_bld.verts.size() * sizeof(ModelVertex)), BufferUsage::kVertex, arrow_vb_, err) ||
         !r.create_static_buffer(arrow_bld.idx.data(), static_cast<uint32_t>(arrow_bld.idx.size() * 4), BufferUsage::kIndex, arrow_ib_, err))) {
        return false;
    }
    banner_rest_ = std::move(banner_bld.verts);
    pics_.resize(texs.size());
    // The pictures hold the alpha of the GS (128 = 1.0, up to 255: road paint is added twice, the filtered edge of the cherry blossom passes
    // the alpha test further out).
    constexpr float kAlphaRef = 64.99f;   // alpha test "greater than 0x40", which the GS makes with whole numbers
    for (size_t i = 0; i < texs.size(); ++i)
        if (!r.create_texture(texs[i].w, texs[i].h, texs[i].rgba.data(), pics_[i], err)) return false;
    // Sun glow on the road: the picture and the direction come from the scene record of the ELF; the road pictures are kept once more
    // with their raw alpha and the glow picture below them, so the road draws need no second texture.
    sun_ = SunGlow{};
    road_draws_.clear();
    road_pics_.assign(texs.size(), GpuTexture{});
    size_t glow_pic = texs.size();
    {
        uint8_t rec[0x13C];
        std::string e;
        if (cardb::elf_read(game, ci.scene_record, rec, sizeof rec, e)) {
            glow_pic = ci.sun_picture < 0x10000 ? static_cast<size_t>(ci.sun_picture) + 2 : texs.size();   // -1 = no sun
            const double el = -lef(rec + 0x24) * kDegToRad, az = (lef(rec + 0x28) - 90.0) * kDegToRad;
            sun_.dir[0] = std::cos(el) * std::cos(az);
            sun_.dir[1] = -std::sin(el);
            sun_.dir[2] = -std::cos(el) * std::sin(az);
            // Car lights: colours +0x50 ambient, +0x54 sun, +0x58 from above (RGB bytes, 128 = 1). The car shader has one level per light.
            const auto level = [&](size_t o) { return static_cast<float>(rec[o] + rec[o + 1] + rec[o + 2]) / 384.0f; };
            car_light_ = ModelDrawSpec::RaceLight{};
            for (int c = 0; c < 3; ++c) {
                car_light_.dir[0][c] = static_cast<float>(c == 1 ? -sun_.dir[c] : sun_.dir[c]);
                car_light_.dir[1][c] = -car_light_.dir[0][c];
            }
            car_light_.dir[2][1] = 1.0f;   // race_start.md 17: the traced sign (15.1) scores 0.4 dB worse in the native light frame
            car_light_.col[0] = level(0x54);   // full strength, update_car_pose scales it with the road
            car_light_.col[2] = level(0x58);
            car_light_.amb = level(0x50);
            for (int c = 0; c < 3; ++c) window_rgb_[c] = rec[0x134 + 2 - c] / 255.0f;   // stored blue, green, red
            window_refl_ = rec[0x138] / 255.0f;
            window_near_ = lef(rec + 0x12C);
            window_far_ = lef(rec + 0x130);
            wet_ = sel.weather != 0;
            rain_ = sel.weather == 1 || sel.weather == 4;   // FUN_0013AE20
            sun_.scale[0] = lef(rec + 0x34);
            sun_.map_keep = std::min(le32(rec + 0x40), 128u) / 128.0;
            // Glow map of the road: cleared to a colour of the record (grey in the wet) and dimmed (FUN_00162350) before the sun is added; 5 bits per colour.
            const float keep = std::min(le32(rec + 0x44), 128u) / 128.0f;
            sun_.road_grey = 0.0f;
            for (int c = 2; c >= 0; --c) sun_.road_grey = sun_.road_grey * 256.0f + static_cast<float>(static_cast<int>(static_cast<float>(rec[0xC4 + c] & 0xF8) * keep) & 0xF8);
            sun_.glare = lef(rec + 0x48);
            // Exponent of the material: the program squares while 2 + 4 + 8 + .. stays below it.
            sun_.glare_squares = 0;
            for (int left = static_cast<int>(le32(rec + 0x4C)) - 2, step = 4; left > 0 && step < 1 << 16; step *= 2) {
                left -= step;
                ++sun_.glare_squares;
            }
            sun_.scale[1] = lef(rec + 0x38);
            sun_.disc[0] = lef(rec + 0x2C);
            sun_.disc[1] = lef(rec + 0x30);
            sun_.star = lef(rec + 0x3C);
            if (glow_pic < texs.size()) sun_.side = texs[glow_pic].w;
            sun_.ok = glow_pic < static_cast<size_t>(n_a) && texs[glow_pic].w == texs[glow_pic].h && le32(rec + 0x20) != 0 && sun_.scale[0] > 0 && sun_.scale[1] > 0;
        }
        if (!sun_.ok) log_info("race course: no sun glow (%s)", e.c_str());
        // The sun and the flares have a CLUT without alpha: 1.0.
        for (GpuTexture& t : sun_tex_) r.release_texture(t);
        static constexpr size_t kSunPic[5] = {0, 1, 3, 4, 5};
        for (size_t k = 0; sun_.ok && k < 5; ++k) {
            const size_t at = static_cast<size_t>(ci.sun_picture) + kSunPic[k];
            if (at >= static_cast<size_t>(n_a)) break;
            std::vector<uint8_t> px = texs[at].rgba;
            for (size_t i = 3; i < px.size(); i += 4) px[i] = 128;
            if (!r.create_texture(texs[at].w, texs[at].h, px.data(), sun_tex_[k], e)) log_info("race course: sun: %s", e.c_str());
        }
        flares_.assign(12 * 16, 0);
        if (!cardb::elf_read(game, 0x3B1A10, flares_.data(), static_cast<uint32_t>(flares_.size()), e)) flares_.clear();
    }
    {   // half sphere of the sun glare: map position, unit normal in the camera frame, triangle list
        glare_.clear();
        std::vector<uint8_t> d;
        std::string e;
        modelpkg::Package pkg;
        if (toc.read_entry(game, kEntryGlare, d, e) && modelpkg::parse_package(d, pkg, e)) {
            const double half = 0.5 * kEnvSize, dist = std::hypot(kGlareRadius * kGlareFocal / half, kGlareRadius);
            std::vector<uint32_t> tris;
            for (const modelpkg::Mesh& me : pkg.model.meshes)
                for (const modelpkg::SubPart& sp : me.subs)
                    for (const modelpkg::Batch& b : sp.batches) {
                        modelpkg::strip_to_list(b, tris, false);
                        for (uint32_t t : tris) {
                            const modelpkg::Vertex& p = b.verts[t];
                            const double q = kGlareFocal / (dist - p.pos[2]);
                            GlareVertex g;
                            g.x = static_cast<float>(half - p.pos[0] * q);
                            g.y = static_cast<float>(half + p.pos[1] * q);
                            for (int k = 0; k < 3; ++k) g.n[k] = p.nrm16[k] / 32768.0f;
                            glare_.push_back(g);
                        }
                    }
        }
        if (glare_.empty()) log_info("race course: no sun glare (%s)", e.c_str());
    }
    Pic no_glow;
    no_glow.w = no_glow.h = 1;
    no_glow.rgba.assign(4, 0);
    for (const auto& [ty, ru] : rules) {
        const Pic& p = texs[ru.pic];
        if (!(sun_.ok || sun_.road_grey > 0.0f) || !ru.road || road_pics_[ru.pic].tex) continue;
        const Pic& gp = sun_.ok ? texs[glow_pic] : no_glow;
        const int w = std::max(p.w, gp.w), h = p.h + gp.h;
        std::vector<uint8_t> px(static_cast<size_t>(w) * h * 4);
        for (int y = 0; y < p.h; ++y)
            for (int x = 0; x < p.w; ++x) {
                const size_t s = static_cast<size_t>(y) * p.w + x, d = static_cast<size_t>(y) * w + x;
                std::memcpy(&px[4 * d], &p.rgba[4 * s], 4);
            }
        for (int y = 0; y < gp.h; ++y) std::memcpy(&px[static_cast<size_t>(p.h + y) * w * 4], &gp.rgba[static_cast<size_t>(y) * gp.w * 4], static_cast<size_t>(gp.w) * 4);
        if (!r.create_texture(w, h, px.data(), road_pics_[ru.pic], err)) return false;
    }
    if (!r.create_render_target(Renderer::kTargetW, Renderer::kTargetH, color_, err) ||
        !r.create_depth_target(Renderer::kTargetW, Renderer::kTargetH, depth_, err))
        return false;

    pass_ = ModelPass{};
    pass_.color = &color_;
    pass_.depth = &depth_;
    pass_.clear_color = true;
    pass_.clear_depth = true;
    for (int i = 0; i < 3; ++i) pass_.clear_rgba[i] = background[i];
    pass_.clear_rgba[3] = 1.0f;
    auto add_runs = [&](const std::vector<Run>& runs, bool sky) {
        for (const Run& run : runs) {
            ModelDraw d;
            d.vb = vb_;
            d.ib = ib_;
            d.first_index = run.first;
            d.index_count = run.count;
            d.program = 1;
            d.cull = (run.key.kind != 0 ? rules.at(run.key.id).cull : (run.key.id & kFlatCull) != 0) ? ModelCull::kBack : ModelCull::kNone;
            d.depth = sky ? ModelDepth::kAlwaysWrite : ModelDepth::kWrite;
            d.sampler = 0;
            d.cvs.scr[0] = static_cast<float>(Renderer::kTargetW);
            d.cvs.scr[1] = static_cast<float>(Renderer::kTargetH);
            d.cvs.scr[2] = field_phase_odd() ? -0.5f : 0.0f;
            d.cvs.scr[3] = kNear;
            CoursePsUniform& ps = d.cps;
            const uint8_t blend = key_blend(run.key);
            if (blend) {
                d.blend = blend == 0x42 ? ModelBlend::kSubtract : ModelBlend::kPremul;
                d.depth = ModelDepth::kTestOnly;
                ps.blend[0] = blend == 0x44 ? 1.0f : 2.0f;
            }
            ps.flags[2] = 1.0f;
            ps.flags[3] = road_filter() ? 1.0f : 0.0f;
            const FogWin fw = sky ? fog_sky : (run.key.kind == 2 ? fog_hill : fog_course);
            d.cvs.fog[0] = fw.farv;
            d.cvs.fog[1] = static_cast<float>(255.0 / (static_cast<double>(fw.farv) - fw.nearv));   // k = float32(255 / (far - near))
            d.cvs.fog[2] = 1.0f;
            d.cvs.fog[3] = run.key.kind == 0 && (run.key.id & kFlatFull) ? 1.0f : 0.0f;
            for (int i = 0; i < 3; ++i) ps.fogc[i] = (sky ? sky_col : run.key.kind == 2 ? hill_col : fog_col)[i];
            if (blend && blend != 0x44) std::fill(ps.fogc, ps.fogc + 3, 0.0f);   // the fog only dims what is added or taken away
            int gi = -1;
            if (run.key.kind != 0) {
                const Rule& ru = rules.at(run.key.id);
                gi = ru.pic;
                ps.flags[0] = 1.0f;
                ps.flags[1] = ru.ate ? kAlphaRef : 0.0f;
                ps.pic[0] = static_cast<float>(ru.tw);
                ps.pic[1] = static_cast<float>(ru.th);
                ps.wrap[0] = static_cast<float>(ru.ws);
                ps.wrap[1] = static_cast<float>(ru.wt);
                ps.wrap[2] = static_cast<float>(ru.ws == 2 ? ru.minu : (ru.ws == 3 ? ru.maxu : 0));
                ps.wrap[3] = static_cast<float>(ru.wt == 2 ? ru.minv : (ru.wt == 3 ? ru.maxv : 0));
                ps.clmp[0] = static_cast<float>(ru.minu);
                ps.clmp[1] = static_cast<float>(ru.maxu);
                ps.clmp[2] = static_cast<float>(ru.minv);
                ps.clmp[3] = static_cast<float>(ru.maxv);
            }
            if (gi >= 0) {
                ps.pic[2] = static_cast<float>(texs[gi].w);
                ps.pic[3] = static_cast<float>(texs[gi].h);
                ps.tsize[0] = ps.pic[2];
                ps.tsize[1] = ps.pic[3];
                d.tex = pics_[gi].tex;
                if (!sky && run.key.kind == 1 && run.key.id < kBannerRules)
                    for (PicAnim& an : pic_anims_)
                        if (an.frames[0] == static_cast<size_t>(gi)) an.draws.push_back(all_draws_.size());
                if (run.key.kind == 1 && rules.at(run.key.id).road && road_pics_[gi].tex) {
                    const Pic& glow = sun_.ok ? texs[glow_pic] : no_glow;
                    d.tex = road_pics_[gi].tex;
                    ps.tsize[0] = static_cast<float>(std::max(texs[gi].w, glow.w));
                    ps.tsize[1] = static_cast<float>(texs[gi].h + glow.h);
                    ps.tsize[2] = ps.pic[3];
                    ps.tsize[3] = static_cast<float>(glow.w);
                    ps.glowu[3] = 1.0f;
                    ps.glowv[3] = sun_.road_grey;
                    road_draws_.push_back(all_draws_.size());
                }
            }
            all_draws_.push_back(d);
            if (!sky) {
                Box b;
                std::copy(run.lo, run.lo + 3, b.lo);
                std::copy(run.hi, run.hi + 3, b.hi);
                if (run.key.kind == 1 && fog_course.draw > 0.0f) {
                    // The far plane of the view is the draw distance (FUN_001AC820), the reflection map has its own.
                    b.far = fog_course.draw;
                    b.env_far = env_draw;
                    b.reach = fog_course.draw + 50.0f;
                } else {
                    b.far = b.env_far = run.key.kind == 2 ? 0.0f : fog_course.farv;
                }
                b.section = run.section;
                b.model = run.section < 0 && run.key.kind == 1 && run.key.id >= kModelRules;
                b.lit = (run.section >= 0 || sections_.empty()) && run.key.kind == 1 && rules.at(run.key.id).lamp;
                if (run.key.kind == 1) b.cut = rules.at(run.key.id).cut;
                if (run.key.kind == 0) b.cut = (run.key.id & kFlatCut ? 0x40000u : 0u) | (run.key.id & kFlatDrop ? 0x20000u : 0u);
                b.main = (run.key.views & 1) != 0;
                b.mirror = run.key.kind != 2 && (run.key.views & 2) != 0;
                b.env = (run.key.views & 8) != 0 && (run.key.kind == 0 || (run.key.kind == 1 && rules.at(run.key.id).env));   // no hills in the map (FUN_0018D370)
                boxes_.push_back(b);
            }
        }
    };
    // Blended objects (joints between road surfaces, stains, glows) come after the opaque ones.
    std::stable_partition(course_runs.begin(), course_runs.end(), [&](const Run& run) { return !key_blend(run.key); });
    all_draws_.clear();
    boxes_.clear();
    add_runs(sky_runs, true);
    sky_draws_ = all_draws_.size();
    add_runs(course_runs, false);
    {   // the rear-view sky draws are kept apart (not part of the main pass)
        const size_t n0 = all_draws_.size();
        add_runs(rv_sky_runs, true);
        rv_sky_.assign(all_draws_.begin() + static_cast<std::ptrdiff_t>(n0), all_draws_.end());
        all_draws_.resize(n0);
    }
    if (!banners_.empty()) {
        const size_t n0 = all_draws_.size(), b0 = boxes_.size();
        add_runs(banner_runs, false);
        banner_draws_.assign(all_draws_.begin() + static_cast<std::ptrdiff_t>(n0), all_draws_.end());
        all_draws_.resize(n0);
        boxes_.resize(b0);
        for (ModelDraw& d : banner_draws_) d.ib = banner_ib_;
        for (BannerPlace& b : banners_) b.box.far = fog_course.draw > 0.0f ? fog_course.draw : fog_course.farv;
        move_banners(0);
    }
    if (!arrow_runs.empty()) {
        const size_t n0 = all_draws_.size(), b0 = boxes_.size();
        add_runs(arrow_runs, false);
        arrow_draws_.assign(all_draws_.begin() + static_cast<std::ptrdiff_t>(n0), all_draws_.end());
        all_draws_.resize(n0);
        boxes_.resize(b0);
        for (ModelDraw& d : arrow_draws_) {
            d.vb = arrow_vb_;
            d.ib = arrow_ib_;
        }
    }
    set_camera(start_cam_);
    loaded_ = true;
    log_info("race course: %d sections, %zu triangles, %zu vertices, %zu draws (%zu sky), %zu pictures, %zu rules", sections,
             tri_count_, bld.verts.size(), all_draws_.size(), sky_draws_, texs.size(), rules.size());
    return true;
}

// FUN_0018E100: an object is drawn when a corner of its ground area is nearer than the draw distance + 50 m.
bool RaceCourse::in_reach(const Box& b, const double eye[3]) {
    if (b.reach <= 0.0f) return true;
    float d = 1e30f;
    for (int k = 0; k < 4; ++k)
        d = std::min(d, std::hypot((k & 1 ? b.hi[0] : b.lo[0]) - static_cast<float>(eye[0]), (k & 2 ? b.hi[2] : b.lo[2]) - static_cast<float>(eye[2])));
    return d <= b.reach;
}

// False when the box lies wholly outside one side of the view, behind the camera or beyond its draw distance.
bool RaceCourse::visible(const Box& b, const float m[16], float half_w, float half_h) {
    int out[6] = {};
    for (int i = 0; i < 8; ++i) {
        const float p[3] = {i & 1 ? b.hi[0] : b.lo[0], i & 2 ? b.hi[1] : b.lo[1], i & 4 ? b.hi[2] : b.lo[2]};
        const float w = p[0] * m[3] + p[1] * m[7] + p[2] * m[11] + m[15];
        const float x = p[0] * m[0] + p[1] * m[4] + p[2] * m[8] + m[12] - 2048.0f * w;
        const float y = p[0] * m[1] + p[1] * m[5] + p[2] * m[9] + m[13] - 2048.0f * w;
        out[0] += x < -half_w * w - 1.0f;
        out[1] += x > half_w * w + 1.0f;
        out[2] += y < -half_h * w - 1.0f;
        out[3] += y > half_h * w + 1.0f;
        out[4] += w <= 0.0f;
        out[5] += b.far > 0.0f && w > b.far;
    }
    return std::none_of(out, out + 6, [](int n) { return n == 8; });
}

// Choice between the two VU1 programs of an object (FUN_0019A4B0): an object that crosses the near plane or the edge of the GS coordinates is
// cut at all planes; the draw distance alone is a reason only with the flag 0x40000. The other program leaves out whole triangles (negative).
// guard: half size of the drawing area of the view (kGuardX, kGuardY), 0 = the whole GS range.
float RaceCourse::far_plane(const Box& b, const float m[16], float far, const float* guard) {
    if (far <= 0.0f) {
        if (!guard) return 0.0f;
        far = 1e9f;
    }
    const float gx = guard ? guard[0] : 2048.0f, gy = guard ? guard[1] : 2048.0f;
    if (b.cut & 0x20000u) return -far;
    if (b.cut & 0x40000u) return far;
    for (int i = 0; i < 8; ++i) {
        const float p[3] = {i & 1 ? b.hi[0] : b.lo[0], i & 2 ? b.hi[1] : b.lo[1], i & 4 ? b.hi[2] : b.lo[2]};
        const float w = p[0] * m[3] + p[1] * m[7] + p[2] * m[11] + m[15];
        const float x = p[0] * m[0] + p[1] * m[4] + p[2] * m[8] + m[12] - 2048.0f * w, y = p[0] * m[1] + p[1] * m[5] + p[2] * m[9] + m[13] - 2048.0f * w;
        if (w < kNear || std::fabs(x) > gx * w || std::fabs(y) > gy * w) return far;
    }
    return -far;
}

// Main view: triangles with a corner outside the drawing area are left out as well.
void RaceCourse::set_limits(ModelDraw& d, const Box& b, const float m[16]) {
    constexpr float guard[2] = {kGuardX, kGuardY};
    d.cvs.light[7] = far_plane(b, m, b.far, guard);
    d.cvs.light[11] = kGuardX;
    d.cvs.light[15] = kGuardY;
}

// Table of the sections (part 4 of the texture package): one list per class, {n, ..} and n x 0x80 bytes {number, stretch, -, -, centre,
// 4 corners, box}. Their files follow in the same order; a section in a CA area has two: paved road, and loose ground for nights the area is open.
// Walls: {n, offsets}, each {"EDIH", -, count, -, box, count x {from, to}}.
void RaceCourse::load_sections(const std::vector<uint8_t>& table, const std::vector<uint8_t>& hides, const game::CourseInfo& ci, float draw) {
    sections_.clear();
    hides_.clear();
    const uint32_t lists = table.size() >= 4 ? le32(table.data()) : 0;
    bool good = lists == ci.classes.size();
    for (uint32_t k = 0; good && k < lists; ++k) {
        const size_t q = 8 + 4 * static_cast<size_t>(k) <= table.size() ? le32(table.data() + 4 + 4 * k) : table.size();
        const uint32_t n = q + 4 <= table.size() ? le32(table.data() + q) : 0;
        uint32_t file = ci.classes[k].first;
        good = n > 0 && q + 0x80 * (static_cast<size_t>(n) + 1) <= table.size();
        for (uint32_t i = 0; good && i < n; ++i) {
            const uint8_t* e = table.data() + q + 0x80 * (static_cast<size_t>(i) + 1);
            Section sec;
            const uint32_t area = le32(e + 4);   // CA area 1..7 the section lies in, 0 = none
            sec.file = file + (area > 0 && area < 32 && (ci.sel.ca_open >> area & 1u) != 0 ? 1 : 0);
            file += area ? 2 : 1;
            for (int c = 0; c < 2; ++c) {
                sec.centre[c] = lef(e + 0x10 + 8 * c);
                for (int j = 0; j < 4; ++j) sec.corner[j][c] = lef(e + 0x20 + 0x10 * j + 8 * c);
            }
            for (int c = 0; c < 3; ++c) sec.box.lo[c] = lef(e + 0x60 + 4 * c), sec.box.hi[c] = lef(e + 0x70 + 4 * c);
            sec.box.far = draw;
            sec.box.reach = draw > 0.0f ? draw + 50.0f : 0.0f;
            sections_.push_back(sec);
        }
        good = good && file == ci.classes[k].last + 1;
    }
    if (!good) {
        log_info("race course: table of the sections does not fit: all are drawn");
        sections_.clear();
    }
    const uint32_t groups = hides.size() >= 4 ? le32(hides.data()) : 0;
    for (uint32_t k = 0; k < groups && 8 + 4 * static_cast<size_t>(k) <= hides.size(); ++k) {
        const size_t q = le32(hides.data() + 4 + 4 * k);
        if (q + 0x30 > hides.size() || std::memcmp(hides.data() + q, "EDIH", 4) != 0) break;
        HideGroup g;
        for (int c = 0; c < 2; ++c) g.lo[c] = lef(hides.data() + q + 0x10 + 8 * c), g.hi[c] = lef(hides.data() + q + 0x20 + 8 * c);
        const uint32_t n = le32(hides.data() + q + 8);
        for (uint32_t i = 0; i < n && q + 0x50 + 0x20 * static_cast<size_t>(i) <= hides.size(); ++i) {
            const uint8_t* w = hides.data() + q + 0x30 + 0x20 * static_cast<size_t>(i);
            g.walls.push_back({{lef(w), lef(w + 8)}, {lef(w + 0x10), lef(w + 0x18)}});
        }
        hides_.push_back(std::move(g));
    }
}

// Ground coordinates (x, z). A wall hides from one side only, and not when the eye is within 6 m of its line.
bool RaceCourse::hidden(const float eye[2], const float at[2]) const {
    const auto side = [](const float p[2], const float a[2], const float b[2]) {   // y of (p - b) x (a - b)
        return (p[1] - b[1]) * (a[0] - b[0]) - (p[0] - b[0]) * (a[1] - b[1]);
    };
    float dist = -1.0f;   // kept from wall to wall like in the game
    for (const HideGroup& g : hides_) {
        bool apart = false;
        for (int c = 0; c < 2; ++c) apart |= g.lo[c] > std::max(eye[c], at[c]) || g.hi[c] < std::min(eye[c], at[c]);
        if (apart) continue;
        for (const HideWall& w : g.walls) {
            const float s0 = side(w.a, eye, at);
            if (s0 > 0.0f || s0 * side(w.b, eye, at) >= 0.0f) continue;
            const float s1 = side(eye, w.a, w.b);
            if (s1 < 0.0f || s1 * side(at, w.a, w.b) >= 0.0f) continue;
            const float d[2] = {w.b[0] - w.a[0], w.b[1] - w.a[1]}, e[2] = {eye[0] - w.a[0], eye[1] - w.a[1]};
            const float len = std::hypot(d[0], d[1]), along = (d[0] * e[0] + d[1] * e[1]) / len;
            if (along >= 0.0f && along <= len) dist = std::hypot(e[0] - along * d[0] / len, e[1] - along * d[1] / len);
            if (dist <= 0.0f || dist >= 6.0f) return true;
        }
    }
    return false;
}

void RaceCourse::sections_of_eye(const double eye[3]) {
    const float at[2] = {static_cast<float>(eye[0]), static_cast<float>(eye[2])};
    for (Section& s : sections_) {
        float d = 1e30f;
        for (const auto& c : s.corner) d = std::min(d, std::hypot(c[0] - at[0], c[1] - at[1]));
        s.on = (s.box.reach <= 0.0f || d <= s.box.reach) && !hidden(at, s.centre);
    }
}

void RaceCourse::sections_of_view(const float mvp[16], float half_w, float half_h, float far) {
    for (Section& s : sections_) {
        Box b = s.box;
        if (far > 0.0f) b.far = far;
        s.in_view = s.on && visible(b, mvp, half_w, half_h);
    }
}

// Gates, banners and cones: left out when a wall hides the centre of the box (FUN_003689B0, FUN_00368E10).
bool RaceCourse::walled(const Box& b, const double eye[3]) const {
    const float from[2] = {static_cast<float>(eye[0]), static_cast<float>(eye[2])}, at[2] = {0.5f * (b.lo[0] + b.hi[0]), 0.5f * (b.lo[2] + b.hi[2])};
    return hidden(from, at);
}

bool RaceCourse::box_shown(const Box& b, const double eye[3], const float mvp[16], float half_w, float half_h) const {
    if (b.section < 0) return in_reach(b, eye) && visible(b, mvp, half_w, half_h) && !(b.model && walled(b, eye));
    return sections_[static_cast<size_t>(b.section)].in_view && visible(b, mvp, half_w, half_h);
}

void RaceCourse::set_camera(const RaceCamera& cam) {
    float course[16], sky[16];
    for (int i = 0; i < 16; ++i) course[i] = sky[i] = static_cast<float>(cam.mvp[i]);
    sky[12] = 0.0f;
    sky[13] = 0.0f;
    sky[14] = static_cast<float>(kSkyTransZ);
    sky[15] = 0.0f;
    set_glow(cam);
    pass_.draws.clear();
    constexpr float half_w = Renderer::kTargetW * 0.5f + 1.0f, half_h = Renderer::kTargetH * 0.5f + 1.0f;
    sections_of_eye(cam.eye);
    sections_of_view(course, half_w, half_h, 0.0f);
    for (size_t i = 0; i < all_draws_.size(); ++i) {
        const bool is_sky = i < sky_draws_;
        if (!is_sky && (!boxes_[i - sky_draws_].main || !box_shown(boxes_[i - sky_draws_], cam.eye, course, half_w, half_h))) continue;
        pass_.draws.push_back(all_draws_[i]);
        std::memcpy(pass_.draws.back().cvs.mvp, is_sky ? sky : course, sizeof course);
        if (!is_sky) set_limits(pass_.draws.back(), boxes_[i - sky_draws_], course);
        if (!is_sky && boxes_[i - sky_draws_].lit) light_draw(pass_.draws.back(), nullptr);
    }
    add_banners(pass_, cam.eye, course, half_w, half_h, nullptr);
    if (gate_arrow_on_ && !arrow_draws_.empty()) {
        const double yaw = static_cast<double>(gate_arrow_yaw_deg_) * kDegToRad;
        const float cs = static_cast<float>(std::cos(yaw)), sn = static_cast<float>(std::sin(yaw));
        const float world[16] = {
            cs, 0.0f, -sn, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            sn, 0.0f, cs, 0.0f,
            gate_arrow_pos_[0], gate_arrow_pos_[1], gate_arrow_pos_[2], 1.0f,
        };
        Box box;
        for (int a = 0; a < 3; ++a) {
            box.lo[a] = gate_arrow_pos_[a] - (a == 1 ? 1.0f : 10.0f);
            box.hi[a] = gate_arrow_pos_[a] + (a == 1 ? 1.0f : 10.0f);
        }
        box.far = draw_distance_ > 0.0f ? draw_distance_ : 1600.0f;
        if (visible(box, course, half_w, half_h)) {
            for (const ModelDraw& base : arrow_draws_) {
                ModelDraw d = base;
                for (int i = 0; i < 4; ++i) {
                    for (int j = 0; j < 4; ++j) {
                        double s = 0.0;
                        for (int k = 0; k < 4; ++k) s += static_cast<double>(world[4 * i + k]) * course[4 * k + j];
                        d.cvs.mvp[4 * i + j] = static_cast<float>(s);
                    }
                }
                set_limits(d, box, course);
                pass_.draws.push_back(d);
            }
        }
    }
}

void RaceCourse::set_gate_arrow(bool show, const float pos[3], float yaw_deg) {
    gate_arrow_on_ = show;
    if (show && pos) {
        gate_arrow_pos_[0] = pos[0];
        gate_arrow_pos_[1] = pos[1];
        gate_arrow_pos_[2] = pos[2];
        gate_arrow_yaw_deg_ = yaw_deg;
    }
}

// FUN_0018A7B0: a wave runs over the cloth, the whole banner rises and falls slowly; the two ends stay in place.
void RaceCourse::change_pictures(int64_t tick) {
    for (const PicAnim& an : pic_anims_) {
        GpuTextureObj* const tex = pics_[an.frames[static_cast<size_t>((tick + 1) / an.period) % an.frames.size()]].tex;
        for (const size_t i : an.draws) {
            const size_t k = i - sky_draws_;
            all_draws_[i].tex = tex;
            if (k < mirror_all_draws_.size()) mirror_all_draws_[k].tex = tex;
            if (rv_sky_.size() + k < env_all_draws_.size()) env_all_draws_[rv_sky_.size() + k].tex = tex;
        }
    }
}

void RaceCourse::move_banners(int64_t tick) {
    if (banners_.empty() || (banner_vb_ && tick == banner_tick_)) return;
    banner_tick_ = tick;
    constexpr double kPi = 3.14159265358979;
    const double slow = std::sin(2.0 * kPi * static_cast<double>(tick & 0x7F) / 128.0), phase = 2.0 * kPi * static_cast<double>(tick & 0x3F) / 64.0;
    std::vector<ModelVertex> v = banner_rest_;
    for (int k = 0; k < 4; ++k) {
        float lo[2] = {1e30f, 1e30f}, hi[2] = {-1e30f, -1e30f};
        for (size_t i = banner_first_[k]; i < banner_first_[k + 1]; ++i)
            for (int a = 0; a < 2; ++a) {
                lo[a] = std::min(lo[a], v[i].pos[a]);
                hi[a] = std::max(hi[a], v[i].pos[a]);
            }
        for (size_t i = banner_first_[k]; i < banner_first_[k + 1]; ++i) {
            const double x = (v[i].pos[0] - lo[0]) / (hi[0] - lo[0]), y = (v[i].pos[1] - lo[1]) / (hi[1] - lo[1]) - 0.3;
            const double ends = std::sin(kPi * x), r = std::sqrt(std::abs(y * y * y * y * y + (x - 0.6) * (x - 0.6)));
            v[i].pos[1] += static_cast<float>(0.375 * 0.25 * std::sin(kPi * slow) * ends);
            v[i].pos[2] = static_cast<float>(0.375 * std::sin(phase + 2.0 * kPi * r) * ends);
        }
    }
    r_->release_buffer(banner_vb_);
    std::string err;
    if (!r_->create_static_buffer(v.data(), static_cast<uint32_t>(v.size() * sizeof(ModelVertex)), BufferUsage::kVertex, banner_vb_, err)) {
        log_info("race course: banners: %s", err.c_str());
        banners_.clear();
    }
}

void RaceCourse::add_banners(ModelPass& pass, const double eye[3], const float course[16], float half_w, float half_h, const SubView* sub) {
    for (const BannerPlace& b : banners_) {
        Box box = b.box;
        if (sub && sub->fog[0] > 0.0f) box.far = sub->fog[0];
        if (!visible(box, course, half_w, half_h) || walled(box, eye)) continue;
        ModelDraw d = banner_draws_[static_cast<size_t>(b.look)];
        d.vb = banner_vb_;
        if (sub) set_sub_view(d, *sub);
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j) {
                double s = 0;
                for (int k = 0; k < 4; ++k) s += static_cast<double>(b.world[4 * i + k]) * course[4 * k + j];
                d.cvs.mvp[4 * i + j] = static_cast<float>(s);
            }
        if (sub) d.cvs.light[7] = far_plane(box, course, box.far, nullptr);
        else set_limits(d, box, course);
        if (&pass != &mirror_pass_) light_draw(d, b.world);
        pass.draws.push_back(d);
    }
}

// Headlights (FUN_0013A7C0, FUN_001ADCA0): a picture that lies over everything ahead of the car, drawn by the program of the course objects.
void RaceCourse::set_headlights(const double car[16], const garage::Garage3D::CarLamps& lamps) {
    std::fill(headlight_, headlight_ + 16, 0.0f);
    if (!headlight_tex_.tex) return;
    if (lamps.head > 0.0f) beam_of(car, lamps.reach, headlight_);
}

void RaceCourse::beam_of(const double car[16], double reach, float out[16]) {
    // The beam starts 2 m from the body origin along a line 0.05 rad above the axis of the car, and points 0.05 rad down.
    const double cs = std::cos(0.05), sn = std::sin(0.05), len = 1.0 / reach, wide = 1.0 / (0.6 * reach);
    double at[3];
    for (int i = 0; i < 3; ++i) at[i] = car[12 + i] + 2.0 * (cs * car[i] + sn * car[4 + i]);
    for (int i = 0; i < 3; ++i) {
        const double axis[3] = {-wide * car[8 + i], sn * car[i] + cs * car[4 + i], len * (cs * car[i] - sn * car[4 + i])};
        for (int c = 0; c < 3; ++c) {
            out[4 * i + c] = static_cast<float>(axis[c]);
            out[12 + c] -= static_cast<float>(axis[c] * at[i]);
        }
    }
    out[3] = 1.0f;
}

void RaceCourse::light_draw(ModelDraw& d, const float* world) const {
    if (headlight_[3] == 0.0f || d.blend != ModelBlend::kOpaque || d.cps.flags[0] < 0.5f) return;
    d.light = headlight_tex_.tex;
    const float far = d.cvs.light[7], gx = d.cvs.light[11], gy = d.cvs.light[15];
    std::copy(headlight_, headlight_ + 16, d.cvs.light);
    d.cvs.light[7] = far;
    d.cvs.light[11] = gx;
    d.cvs.light[15] = gy;
    if (world)
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 3; ++c) {
                float s = r == 3 ? headlight_[12 + c] : 0.0f;
                for (int k = 0; k < 3; ++k) s += world[4 * r + k] * headlight_[4 * k + c];
                d.cvs.light[4 * r + c] = s;
            }
}

// The sun and the lens flares (FUN_0018B5F0, main view; race_start.md 29).
bool RaceCourse::sun_behind_mirror() const {
    return !mirror_pass_.draws.empty() && sun_.at[0] >= kMirrorX && sun_.at[0] <= kMirrorX + kMirrorW && sun_.at[1] >= kMirrorY && sun_.at[1] <= kMirrorY + kMirrorH;
}

namespace {
// Picture w x h drawn as the parallelogram a, a + u, a + v.
void sun_quad(GsBatch& gs, const GpuTexture& target, const GpuTexture& tex, const double a[2], const double u[2], const double v[2], const float col[3], float alpha,
              float flags, const GpuTexture& depth) {
    GsVertex q[4];
    for (int k = 0; k < 4; ++k) {
        const double s = k & 1, t = k >> 1;
        q[k] = {static_cast<float>(a[0] + s * u[0] + t * v[0] + 0.5), static_cast<float>(a[1] + s * u[1] + t * v[1] + 0.5), static_cast<float>(s), static_cast<float>(t),
                col[0], col[1], col[2], alpha, flags};
    }
    gs.add_triangle(target, &tex, GsBlend::kAdd, {q[0], q[1], q[2]}, &depth);
    gs.add_triangle(target, &tex, GsBlend::kAdd, {q[1], q[3], q[2]}, &depth);
}
}  // namespace

void RaceCourse::emit_sun(GsBatch& gs) const {
    if (!sun_.ok || !sun_.shown || !sun_tex_[0].tex || sun_behind_mirror()) return;
    const double t = std::atan2(sun_.at[0] - 320.0, sun_.at[1] - 224.0), cs = std::cos(t), sn = std::sin(t);
    const double w = sun_tex_[0].w * sun_.disc[0], h = sun_tex_[0].h * sun_.disc[1] * kFocalAspect;
    const double u[2] = {w * cs, w * sn}, v[2] = {-h * sn, h * cs}, a[2] = {sun_.at[0] - 0.5 * (u[0] + v[0]), sun_.at[1] - 0.5 * (u[1] + v[1])};
    const float white[3] = {128, 128, 128};
    sun_quad(gs, color_, sun_tex_[0], a, u, v, white, 128.0f, 1.0f + 512.0f, depth_);
}

void RaceCourse::emit_flares(GsBatch& gs, const GpuTexture& fb) const {
    if (!sun_.ok || !sun_.shown || flares_.empty() || sun_behind_mirror()) return;
    // FUN_0018B290: no flares when the 16 x 16 pixels around the sun cross the left or the upper edge (unsigned compare); the other edges cut them.
    if (sun_.at[0] < 8.0 || sun_.at[1] < 8.0 || sun_.at[0] >= 648.0 || sun_.at[1] >= 456.0) return;
    const float at = static_cast<float>(sun_.at[0] + 16.0 + 1024.0 * (sun_.at[1] + 16.0));
    if (sun_tex_[1].tex) {
        const float white[3] = {128, 128, 128};
        const double w = sun_tex_[1].w * sun_.star, h = sun_tex_[1].h * sun_.star * kFocalAspect;
        static constexpr int kCos[4] = {1, 0, -1, 0}, kSin[4] = {0, 1, 0, -1};
        for (int k = 0; k < 4; ++k) {
            const double u[2] = {w * kCos[k], w * kSin[k]}, v[2] = {-h * kSin[k], h * kCos[k]};
            sun_quad(gs, fb, sun_tex_[1], sun_.at, u, v, white, at, 1.0f + 1024.0f + 2048.0f, depth_);
        }
    }
    for (size_t k = 0; k < 12; ++k) {
        const uint8_t* e = flares_.data() + 16 * k;   // {size, place, picture, colour}
        const GpuTexture* tex = le32(e + 8) < 3 ? &sun_tex_[2 + le32(e + 8)] : nullptr;
        if (!tex || !tex->tex) continue;
        const double s = lef(e), t = lef(e + 4), w = tex->w * s, h = tex->h * s * kFocalAspect;
        const double u[2] = {w, 0}, v[2] = {0, h};
        const double a[2] = {320.0 * t + sun_.at[0] * (1.0 - t) - 0.5 * w, 224.0 * t + sun_.at[1] * (1.0 - t) - 0.5 * h};
        const float col[3] = {static_cast<float>(e[12]), static_cast<float>(e[13]), static_cast<float>(e[14])};
        sun_quad(gs, fb, *tex, a, u, v, col, at, 1.0f + 1024.0f, depth_);
    }
}

void RaceCourse::set_glow(const RaceCamera& cam) {
    // Sun glow on the road (FUN_0018B5F0 for the 128 x 128 map, FUN_001621A0 adds the map to the frame; race_start.md 27): the picture sits
    // at the mirror image of the sun, turned toward the map centre and stretched. Nothing is drawn when the sun is behind the camera.
    if (!sun_.ok) return;
    double q[4];
    for (int c = 0; c < 4; ++c) {
        q[c] = cam.mvp[12 + c];
        for (int k = 0; k < 3; ++k) q[c] += (cam.eye[k] + (k == 1 ? -1.0e4 : 1.0e4) * sun_.dir[k]) * cam.mvp[k * 4 + c];
    }
    sun_.shown = q[3] > 0.0;
    for (int c = 0; sun_.shown && c < 2; ++c) sun_.at[c] = std::floor(q[c] / q[3] - 2048.0 + (c ? 224.0 : 320.0));
    double p[4];
    for (int c = 0; c < 4; ++c) {
        p[c] = cam.mvp[12 + c];
        for (int k = 0; k < 3; ++k) p[c] += (cam.eye[k] + 1.0e4 * sun_.dir[k]) * cam.mvp[k * 4 + c];
    }
    const bool on = p[3] > 0.0;
    float gu[4] = {0, 0, -1, road_mirror_ ? 2.0f : 1.0f}, gv[4] = {0, 0, -1, sun_.road_grey};   // outside of the picture
    if (on) {
        constexpr double kMap = 128.0, kMapAspect = 4.0 / 3.0;   // the map is a square picture of a 4 : 3 view
        const double ux = kMap / Renderer::kTargetW, uy = kMap / Renderer::kTargetH;   // map pixels per target pixel
        const double cx = std::floor((p[0] / p[3] - 2048.0) * ux + 0.5 * kMap), cy = std::floor((p[1] / p[3] - 2048.0) * ux * kMapAspect + 0.5 * kMap);
        const double t = std::atan2(cx - 0.5 * kMap, cy - 0.5 * kMap), cs = std::cos(t), sn = std::sin(t);
        const double sx = sun_.scale[0], sy = sun_.scale[1] * kFocalAspect * kMapAspect, half = 0.5 * sun_.side;
        // Map position of a target pixel centre: (px ux - 0.5, py uy - 0.5); the quad lies half a map pixel up and left of (cx, cy).
        gu[0] = static_cast<float>(cs * ux / sx);
        gu[1] = static_cast<float>(sn * uy / sx);
        gu[2] = static_cast<float>(half - (cs * cx + sn * cy) / sx);
        gv[0] = static_cast<float>(-sn * ux / sy);
        gv[1] = static_cast<float>(cs * uy / sy);
        gv[2] = static_cast<float>(half - (-sn * cx + cs * cy) / sy);
    }
    for (size_t i : road_draws_) {
        std::memcpy(all_draws_[i].cps.glowu, gu, sizeof gu);
        std::memcpy(all_draws_[i].cps.glowv, gv, sizeof gv);
    }
}

void RaceCourse::set_sub_view(ModelDraw& d, const SubView& sub) {
    d.cvs.scr[0] = sub.w;
    d.cvs.scr[1] = sub.h;
    d.cvs.scr[2] = 0.0f;
    d.cvs.scr[3] = sub.near;
    d.cps.glowu[3] = 0.0f;   // the sun glow belongs to the main view
    if (d.cull == ModelCull::kBack) d.cull = ModelCull::kFront;
    if (sub.fog[0] <= 0.0f) return;   // scene record not read
    d.cvs.fog[0] = sub.fog[0];
    d.cvs.fog[1] = sub.fog[1];
    if (d.blend != ModelBlend::kSubtract && d.cps.blend[0] < 1.5f) std::copy(sub.fog + 2, sub.fog + 5, d.cps.fogc);
}

// The course seen backwards from the seat, left and right exchanged.
void RaceCourse::update_mirror(const RaceCamera& cam, const double up0[3]) {
    mirror_pass_.draws.clear();
    if (!mirror_color_.tex) {
        std::string e;
        if (!r_->create_render_target(static_cast<int>(kMirrorW), static_cast<int>(kMirrorH), mirror_color_, e, true) ||
            !r_->create_depth_target(static_cast<int>(kMirrorW), static_cast<int>(kMirrorH), mirror_depth_, e, true)) {
            log_info("race course: mirror: %s", e.c_str());
            return;
        }
        mirror_pass_.color = &mirror_color_;
        mirror_pass_.depth = &mirror_depth_;
        std::copy(mirror_back_, mirror_back_ + 3, mirror_pass_.clear_rgba);
    }
    const SubView sub{kMirrorW, kMirrorH, kNear, mirror_fog_};
    if (mirror_all_draws_.empty()) {
        mirror_all_draws_.assign(all_draws_.begin() + static_cast<std::ptrdiff_t>(sky_draws_), all_draws_.end());
        for (ModelDraw& d : mirror_all_draws_) set_sub_view(d, sub);
    }
    double fw[3], rt[3], up[3], col[4][3];
    for (int i = 0; i < 3; ++i) fw[i] = cam.eye[i] - cam.target[i];
    normalise(fw);
    cross(up0, fw, rt);
    normalise(rt);
    cross(fw, rt, up);
    for (int i = 0; i < 3; ++i) {
        col[0][i] = 2048 * fw[i] + kMirrorFocal * rt[i];
        col[1][i] = 2048 * fw[i] - kMirrorFocal * kFocalAspect * up[i];
        col[2][i] = 0;
        col[3][i] = fw[i];
    }
    float course[16];
    for (int c = 0; c < 4; ++c) {
        for (int k = 0; k < 3; ++k) course[k * 4 + c] = static_cast<float>(col[c][k]);
        course[12 + c] = static_cast<float>(-dot(col[c], cam.eye));
    }
    mirror_view_ = modelxf::identity();
    for (int c = 0; c < 3; ++c) {
        const double* axis = c == 0 ? rt : c == 1 ? up : fw;
        const double sign = c == 1 ? -1.0 : 1.0;
        for (int k = 0; k < 3; ++k) mirror_view_.m[k][c] = static_cast<float>(sign * axis[k]);
        mirror_view_.m[3][c] = static_cast<float>(-sign * dot(axis, cam.eye));
    }
    const float hw = 0.5f * kMirrorW + 1.0f, hh = 0.5f * kMirrorH + 1.0f;
    sections_of_view(course, hw, hh, mirror_far_);
    for (size_t i = 0; i < mirror_all_draws_.size(); ++i) {
        Box b = boxes_[i];
        if (mirror_far_ > 0.0f) b.far = mirror_far_;
        if (!b.mirror || !box_shown(b, cam.eye, course, hw, hh)) continue;
        mirror_pass_.draws.push_back(mirror_all_draws_[i]);
        std::memcpy(mirror_pass_.draws.back().cvs.mvp, course, sizeof course);
        mirror_pass_.draws.back().cvs.light[7] = far_plane(b, course, b.far, nullptr);
    }
    add_banners(mirror_pass_, cam.eye, course, hw, hh, &sub);
    // No smoke, spray or lamp glows: PCSX2_ref shows none of them in the mirror.
}

// Drops on the lens (FUN_00382370, VU1 program 0x390590): fans that show the picture turned over, taken from a copy of 64 x 64 pixels.
// The program reads the copy as if it had 44.8 rows, and only the first 44 of them.
void RaceCourse::emit_lens(GsBatch& gs, const game::RaceLens::Drops& drops) {
    constexpr float kSide = 64.0f, kRows = 44.0f;
    if (std::none_of(drops.begin(), drops.end(), [](const game::LensDrop& d) { return d.on; })) return;
    if (!lens_.tex) {
        std::string e;
        if (!r_->create_render_target(static_cast<int>(kSide), static_cast<int>(kRows), lens_, e)) {
            log_info("race course: lens: %s", e.c_str());
            return;
        }
    }
    const float v1 = kRows / kSide;
    const GsVertex a[3] = {{0, 0, 0, 0, 128, 128, 128, 128, 32}, {kSide, 0, 1, 0, 128, 128, 128, 128, 32}, {0, kRows, 0, v1, 128, 128, 128, 128, 32}};
    const GsVertex b[3] = {{kSide, 0, 1, 0, 128, 128, 128, 128, 32}, {0, kRows, 0, v1, 128, 128, 128, 128, 32}, {kSide, kRows, 1, v1, 128, 128, 128, 128, 32}};
    gs.add_triangle(lens_, &color_, GsBlend::kNormal, a);
    gs.add_triangle(lens_, &color_, GsBlend::kNormal, b);
    for (const game::LensDrop& d : drops) {
        if (!d.on) continue;
        const float cx = d.pos[0] + 320.0f, cy = d.pos[1] + 224.0f, r = d.drawn_radius(), fade = d.alpha();
        // The texture is opaque (255), vertex alpha 0x80 = 1.0.
        const auto vertex = [&](float x, float y, float sx, float sy, float alpha) {
            const float u = std::max(0.0f, 0.1f * sx) / kSide, v = std::max(0.0f, 0.1f * sy) / kRows;
            return GsVertex{x + 0.5f, y + 0.5f, u, v, 136, 136, 136, (std::floor(alpha * fade) + 0.01f) * 128.0f / 255.0f, 1};
        };
        const GsVertex mid = vertex(cx, cy, cx, cy, 64.0f);
        GsVertex rim[17];
        for (int i = 0; i <= 16; ++i) {
            const float t = game::RaceLens::kTurn * static_cast<float>(16 - i), dx = std::sin(t), dy = std::cos(t);
            int k = (i == 0 ? 0 : 17 - i) - d.phase;
            if (k < 0) k += 16;
            const bool tail = k >= 7 && k <= 12;   // the side away from the direction of travel
            const float lag = tail ? 0.05f : 0.0f;
            rim[i] = vertex(cx + r * dx - lag * d.vel[0], cy + r * dy - lag * d.vel[1], cx - 100.0f * dx, cy - 100.0f * dy, tail ? 48.0f : 128.0f);
        }
        for (int i = 0; i < 16; ++i) {
            const GsVertex t[3] = {mid, rim[i], rim[i + 1]};
            gs.add_triangle(color_, &lens_, GsBlend::kNormal, t);
        }
    }
}

// Copied over the finished picture, before the dials.
void RaceCourse::emit_mirror(GsBatch& gs, const GpuTexture& fb) const {
    if (mirror_pass_.draws.empty()) return;
    constexpr float flags = 32.0f + 256.0f, x0 = kMirrorX, x1 = kMirrorX + kMirrorW;
    const float y0 = kMirrorY - (field_phase_odd() ? 1.0f : 0.0f), y1 = y0 + kMirrorH;
    const GsVertex a[3] = {{x0, y0, 0, 0, 128, 128, 128, 128, flags}, {x1, y0, 1, 0, 128, 128, 128, 128, flags}, {x0, y1, 0, 1, 128, 128, 128, 128, flags}};
    const GsVertex b[3] = {{x1, y0, 1, 0, 128, 128, 128, 128, flags}, {x0, y1, 0, 1, 128, 128, 128, 128, flags}, {x1, y1, 1, 1, 128, 128, 128, 128, flags}};
    gs.add_triangle(fb, &mirror_color_, GsBlend::kNormal, a);
    gs.add_triangle(fb, &mirror_color_, GsBlend::kNormal, b);
}

void RaceCourse::update_env(const RaceCamera& cam) {
    if (env_all_draws_.empty()) return;
    // Mirrored camera: right = up0 x forward.
    const auto matrix = [](const double fw[3], double f, const double eye[3], float out[16]) {
        const double up0[3] = {0, 1, 0};
        double rt[3], up[3], col[4][3];
        cross(up0, fw, rt);
        normalise(rt);
        cross(fw, rt, up);
        for (int i = 0; i < 3; ++i) {
            col[0][i] = 2048 * fw[i] + f * rt[i];
            col[1][i] = 2048 * fw[i] - f * up[i];
            col[2][i] = 0;
            col[3][i] = fw[i];
        }
        for (int c = 0; c < 4; ++c) {
            for (int r = 0; r < 3; ++r) out[r * 4 + c] = static_cast<float>(col[c][r]);
            out[12 + c] = static_cast<float>(-dot(col[c], eye));
        }
    };
    const double* const at = split_ ? other_car_ + 12 : cam.car + 12;   // a half of VS BATTLE shows the other car only: its surroundings (SEEN)
    const double eye[3] = {at[0], at[1] + kEnvEyeUp, at[2]};
    double fw[3] = {cam.eye[0] - eye[0], cam.eye[1] - kEnvTargetDown - eye[1], cam.eye[2] - eye[2]};
    normalise(fw);
    double back[3] = {-cam.mvp[3], -cam.mvp[7], -cam.mvp[11]};
    normalise(back);
    const double origin[3] = {0, 0, 0};
    float course[16], sky[16];
    matrix(fw, kEnvFocal, eye, course);
    matrix(back, kEnvSkyFocal, origin, sky);
    sky[14] = static_cast<float>(kSkyTransZ);
    env_pass_.draws.clear();
    sections_of_view(course, kEnvSize * 0.5f + 1.0f, kEnvSize * 0.5f + 1.0f, env_draw_);
    for (size_t i = 0; i < env_all_draws_.size(); ++i) {
        const bool is_sky = i < rv_sky_.size();
        if (!is_sky) {
            Box b = boxes_[i - rv_sky_.size()];
            b.far = b.env_far;
            if (!b.env || !box_shown(b, cam.eye, course, kEnvSize * 0.5f + 1.0f, kEnvSize * 0.5f + 1.0f)) continue;
        }
        env_pass_.draws.push_back(env_all_draws_[i]);
        std::memcpy(env_pass_.draws.back().cvs.mvp, is_sky ? sky : course, sizeof course);
        if (!is_sky) env_pass_.draws.back().cvs.light[7] = far_plane(boxes_[i - rv_sky_.size()], course, boxes_[i - rv_sky_.size()].env_far, nullptr);
        if (!is_sky && boxes_[i - rv_sky_.size()].lit) light_draw(env_pass_.draws.back(), nullptr);
    }
    const SubView sub{static_cast<float>(kEnvSize), static_cast<float>(kEnvSize), kEnvNear, env_fog_};
    add_banners(env_pass_, cam.eye, course, kEnvSize * 0.5f + 1.0f, kEnvSize * 0.5f + 1.0f, &sub);

    // Sun glare (VU1 program 0x11A0): colour = light x (R . V)^(2^glare_squares) per vertex, R = L - 2 (L . N) N, V = forward of the main camera; the half sphere faces
    // the camera, so its axes are -right, -up and back.
    const double fwd[3] = {-back[0], -back[1], -back[2]}, up0[3] = {0, 1, 0};
    double rt[3], up[3];
    cross(fwd, up0, rt);
    normalise(rt);
    cross(rt, fwd, up);
    const double L[3] = {sun_.dir[0], -sun_.dir[1], sun_.dir[2]};   // sun_.dir is the mirror image
    const double lx = -dot(L, rt), ly = -dot(L, up), lz = dot(L, back), lv = -lz;
    for (GlareVertex& g : glare_) {
        const double d = lx * g.n[0] + ly * g.n[1] + lz * g.n[2];
        double s = d > 0.0 ? std::max(0.0, lv + 2.0 * d * g.n[2]) : 0.0;   // N . V = -n.z
        s *= std::min(1.0, 1000.0 * std::max(d, 0.0));
        for (int k = 0; k < sun_.glare_squares; ++k) s *= s;
        g.c = static_cast<float>(std::min(1.0, sun_level_ * sun_.glare * s));
    }
}

// The sun reaches the car as far as the road under it is brighter than the ambient light; the light from above follows the road.
void RaceCourse::set_other_car(const double pos[3], const float rot[9], float head) {
    for (int i = 0; i < 3; ++i) {
        for (int r = 0; r < 3; ++r) other_car_[4 * r + i] = rot[3 * r + i];
        other_car_[12 + i] = pos[i];
    }
    other_head_ = head;
}

// The second light of a car, dark in a test run: the headlights of the other car (GUESS), level and fading are a FIT.
float RaceCourse::headlight_glow(const float lit[3], const float lamp[3], const float forward[3], float head, float from[3]) {
    float len = 0.0f, ahead = 0.0f;
    for (int i = 0; i < 3; ++i) {
        from[i] = lamp[i] - lit[i];
        len += from[i] * from[i];
        ahead -= from[i] * forward[i];
    }
    len = std::max(std::sqrt(len), 0.1f);
    for (int i = 0; i < 3; ++i) from[i] /= len;
    return kHeadlightOnCar * head * std::clamp(2.0f * ahead / len, 0.0f, 1.0f) * std::min(1.0f, kHeadlightReach / len);
}

void RaceCourse::set_car_light(garage::Garage3D& g, const float* shade, float glow, const float* from) {
    const float road = shade ? (shade[0] + shade[1] + shade[2]) / 3.0f : 1.0f;
    ModelDrawSpec::RaceLight l = car_light_;
    l.col[0] *= std::max(0.0f, road - l.amb);
    l.col[2] *= road;
    if (from) {
        l.col[1] = glow;
        std::copy(from, from + 3, l.dir[1]);
    }
    sun_level_ = l.col[0];
    g.set_race_light(l);
}

void RaceCourse::attach_car(Renderer& r, garage::Garage3D& g, GsBatch& gs) {
    if (!loaded_ || car_built_ || !g.loaded()) return;
    g.ensure_env(gs);
    set_car_light(g, nullptr);
    garage::Garage3D::RaceView v;
    const RaceCamera& c = start_cam_;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) v.car.m[i][j] = static_cast<float>(c.car[i * 4 + j]);
    // View (world -> camera, y down, z = depth) from the course matrix: clip.x = 2048 d + fx x_c, clip.y = 2048 d + fy y_c, w = d.
    v.fx = static_cast<float>(kFocalX);
    v.fy = static_cast<float>(kFocalX * kFocalAspect);
    for (int r = 0; r < 4; ++r) {
        const double w = c.mvp[r * 4 + 3];
        v.view.m[r][0] = static_cast<float>((c.mvp[r * 4 + 0] - 2048.0 * w) / v.fx);
        v.view.m[r][1] = static_cast<float>((c.mvp[r * 4 + 1] - 2048.0 * w) / v.fy);
        v.view.m[r][2] = static_cast<float>(w);
        v.view.m[r][3] = r == 3 ? 1.0f : 0.0f;
    }
    v.near = kNear;
    // Rear-view picture = the reflection map of the car (oracle: FBP 280, 128 x 128, sampled as TBP 8960 by the env passes).
    if (!env_color_.tex) {
        std::string e;
        if (!r.create_render_target(kEnvSize, kEnvSize, env_color_, e) ||
            !r.create_depth_target(kEnvSize, kEnvSize, env_depth_, e)) {
            log_info("race course: env target: %s", e.c_str());
            return;
        }
    }
    if (rain_ && sun_.ok && !road_draws_.empty() && !road_color_.tex) {
        std::string e;
        if (!r.create_render_target(kGlowSize, kGlowSize, road_color_, e) || !r.create_depth_target(kGlowSize, kGlowSize, road_depth_, e)) {
            log_info("race course: target of the wet road: %s", e.c_str());
            return;
        }
        for (size_t i : road_draws_) all_draws_[i].mask = road_color_.tex;
    }
    road_pass_ = ModelPass{};
    road_pass_.color = &road_color_;
    road_pass_.depth = &road_depth_;
    std::fill_n(road_pass_.clear_rgba, 4, 1.0f);
    env_pass_ = pass_;
    env_pass_.color = &env_color_;
    env_pass_.depth = &env_depth_;
    std::copy(env_back_, env_back_ + 3, env_pass_.clear_rgba);   // seen where the map has no sky
    env_all_draws_ = rv_sky_;
    env_all_draws_.insert(env_all_draws_.end(), all_draws_.begin() + static_cast<std::ptrdiff_t>(sky_draws_), all_draws_.end());
    for (size_t i = 0; i < rv_sky_.size(); ++i) env_all_draws_[i].cull = ModelCull::kNone;
    static constexpr float kNoFog[5] = {};
    for (size_t i = 0; i < env_all_draws_.size(); ++i)
        set_sub_view(env_all_draws_[i], {static_cast<float>(kEnvSize), static_cast<float>(kEnvSize), kEnvNear, i < rv_sky_.size() ? kNoFog : env_fog_});
    update_env(c);
    v.env = &env_color_;
    car_pass_ = ModelPass{};
    car_pass_.color = &color_;
    car_pass_.depth = &depth_;
    car_pass_.clear_color = false;
    car_pass_.clear_depth = false;
    g.race_draws(v, car_pass_.draws);
    car_built_ = true;
    log_info("race course: car drawn by the GARAGE renderer, %zu draws", car_pass_.draws.size());
}

void RaceCourse::update_car_pose(garage::Garage3D& g, const double pos[3], const float rot[9], const float cam_q[4],
                                 const float wheel_spin[4], const garage::Garage3D::CarLamps& lamps, const float* ground, const float* shade,
                                 const std::vector<game::SmokeParticle>* smoke,
                                 float steer_vis, const float* wheel_susp,
                                 const game::RaceSkidMarks* skids, int64_t display_tick,
                                 const float* wheel_omega, const game::RaceFlame::Particles* flames, const game::ViewState& view) {
    if (!loaded_ || !car_built_ || !g.loaded()) return;
    RaceCamera cam = start_cam_;
    double up0[3] = {0, 1, 0};
    for (int i = 0; i < 3; ++i) {
        cam.car[0 + i] = rot[i];
        cam.car[4 + i] = rot[3 + i];
        cam.car[8 + i] = rot[6 + i];
        cam.car[12 + i] = pos[i];
    }

    // Chase camera (FUN_00138E70 / FUN_001378A0, verified against the oracle to 3e-5 m, race_camera_model.md):
    //   W      = P - hub_drop * U                        (mean wheel hub)
    //   target = W + R_car * (0, 1.3, 0)
    //   eye    = W + R_car * pivot + R_filt * (eye_local - pivot),  pivot = (0.75, 1.8, 0), eye_local = (-back, up + 0.3118759, 0)
    // R_car from the body rows, R_filt from the filtered quaternion cam_q (0.07 * q_car + 0.93 * q_prev).
    const double* f = &cam.car[0];
    const double* uc = &cam.car[4];
    const double* rc = &cam.car[8];
    const double qx = cam_q[0], qy = cam_q[1], qz = cam_q[2], qw = cam_q[3];
    const double Rf[3][3] = {{1 - 2 * (qy * qy + qz * qz), 2 * (qx * qy - qz * qw), 2 * (qx * qz + qy * qw)},
                             {2 * (qx * qy + qz * qw), 1 - 2 * (qx * qx + qz * qz), 2 * (qy * qz - qx * qw)},
                             {2 * (qx * qz - qy * qw), 2 * (qy * qz + qx * qw), 1 - 2 * (qx * qx + qy * qy)}};
    constexpr double kPivot[3] = {0.75, 1.8, 0.0};
    const double el[3] = {-cam.follow_back, cam.follow_up + kBodyAboveMeanHub, 0.0};
    const double dl[3] = {el[0] - kPivot[0], el[1] - kPivot[1], el[2] - kPivot[2]};
    double eye[3], tgt[3];
    for (int i = 0; i < 3; ++i) {
        const double W = pos[i] - cam.hub_drop * uc[i];
        tgt[i] = W + kCameraTargetAboveHubs * uc[i];
        eye[i] = W + kPivot[0] * f[i] + kPivot[1] * uc[i] + kPivot[2] * rc[i] + Rf[i][0] * dl[0] + Rf[i][1] * dl[1] + Rf[i][2] * dl[2];
    }
    if (view.seat()) {
        double frame[9];
        for (int i = 0; i < 9; ++i) frame[i] = rot[i];
        game::seat_camera(cam.seat, view, pos, frame, eye, tgt);
        for (int i = 0; i < 3; ++i) up0[i] = uc[i];   // rolls with the car
    }
    if (shot_.on) {
        for (int i = 0; i < 3; ++i) {
            eye[i] = shot_.eye[i];
            tgt[i] = shot_.target[i];
        }
        cam.focal = shot_.focal;
    }
    double fw[3] = {tgt[0] - eye[0], tgt[1] - eye[1], tgt[2] - eye[2]};
    normalise(fw);
    double rt[3], up[3];
    cross(fw, up0, rt);
    normalise(rt);
    cross(rt, fw, up);
    if (shot_.on && shot_.roll != 0.0) {   // GUESS: direction of the turn
        const double c = std::cos(shot_.roll), s = std::sin(shot_.roll);
        for (int i = 0; i < 3; ++i) {
            const double a = rt[i], b = up[i];
            rt[i] = c * a + s * b;
            up[i] = c * b - s * a;
        }
    }
    const double focal = cam.focal > 0.0 ? cam.focal : kFocalX;
    const double fx = focal, fy = focal * kFocalAspect;
    double col[4][3];
    for (int i = 0; i < 3; ++i) {
        col[0][i] = 2048 * fw[i] + fx * rt[i];
        col[1][i] = 2048 * fw[i] - fy * up[i];
        col[2][i] = 0;
        col[3][i] = fw[i];
    }
    for (int c = 0; c < 4; ++c) {
        for (int r = 0; r < 3; ++r) cam.mvp[r * 4 + c] = col[c][r];
        cam.mvp[12 + c] = -dot(col[c], eye);
    }
    for (int i = 0; i < 3; ++i) {
        cam.eye[i] = eye[i];
        cam.target[i] = tgt[i];
    }
    if (display_tick >= 0) {
        move_banners(display_tick);
        change_pictures(display_tick);
    }
    set_headlights(cam.car, lamps);
    road_mirror_ = road_color_.tex && ground && !view.seat();   // GUESS: from the seat the road mirrors no car
    set_camera(cam);
    float glow = 0.0f, from[3] = {1.0f, 0.0f, 0.0f};
    if (other_head_ > 0.0f) {
        const float own[3] = {static_cast<float>(pos[0]), static_cast<float>(pos[1]), static_cast<float>(pos[2])};
        float at[3], ahead[3];
        for (int i = 0; i < 3; ++i) {
            at[i] = static_cast<float>(other_car_[12 + i]);
            ahead[i] = static_cast<float>(other_car_[i]);
        }
        glow = headlight_glow(own, at, ahead, other_head_, from);
    }
    set_car_light(g, shade, glow, from);
    if (view.seat() && !split_) env_pass_.draws.clear();   // the car is not seen; in VS BATTLE the other one uses the map
    else update_env(cam);

    garage::Garage3D::RaceView v;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) v.car.m[i][j] = static_cast<float>(cam.car[i * 4 + j]);
    v.fx = static_cast<float>(fx);
    v.fy = static_cast<float>(fy);
    for (int r = 0; r < 4; ++r) {
        const double w = cam.mvp[r * 4 + 3];
        v.view.m[r][0] = static_cast<float>((cam.mvp[r * 4 + 0] - 2048.0 * w) / v.fx);
        v.view.m[r][1] = static_cast<float>((cam.mvp[r * 4 + 1] - 2048.0 * w) / v.fy);
        v.view.m[r][2] = static_cast<float>(w);
        v.view.m[r][3] = r == 3 ? 1.0f : 0.0f;
    }
    v.near = kNear;
    v.env = env_color_.tex ? &env_color_ : nullptr;
    for (int w = 0; w < 4; ++w) {
        v.wheel_spin[w] = wheel_spin[w];
        if (wheel_omega) v.wheel_omega[w] = wheel_omega[w];
        if (wheel_susp) v.wheel_susp[w] = wheel_susp[w];
    }
    v.steer_angle = steer_vis;
    v.lamps = lamps;
    std::copy(window_rgb_, window_rgb_ + 3, v.window_rgb);
    v.window_refl = window_refl_;
    v.window_near = window_near_;
    if (draw_ > 0.0f) v.draw = draw_;
    v.window_far = window_far_;
    v.fog_near = car_fog_[0];
    v.fog_far = car_fog_[1];
    std::copy(car_fog_ + 2, car_fog_ + 5, v.fog_col);
    if (ground) {
        v.have_ground = true;
        for (int i = 0; i < 12; ++i) v.ground[i / 3][i % 3] = ground[i];
    }
    if (shade) {
        // FUN_00182FB0: strength of the shadow from the brightness of the road (the weights are in this order in the game), stronger with the
        // lamps on.
        const bool dark = lamps.night || wet_;
        v.shadow_alpha = std::clamp(0.587f * shade[0] + 0.114f * shade[1] + 0.29f * shade[2], dark ? 0.7f : 0.5f, dark ? 1.0f : 0.9f);
    }
    if (lamps.night) lamp_shadows(v);
    last_race_view_ = v;
    has_last_view_ = true;
    road_pass_.draws.clear();
    if (road_mirror_) {
        garage::Garage3D::RaceView m = v;
        const float scale = static_cast<float>(kGlowSize) / Renderer::kTargetW;
        m.fx = v.fx * scale;
        m.fy = v.fy * scale * 4.0f / 3.0f;   // see set_glow
        m.width = m.height = static_cast<float>(kGlowSize);
        g.race_reflection(m, road_pass_.draws);
        for (ModelDraw& d : road_pass_.draws) fit_target(d, m);
    }

    std::vector<game::SmokeParticle> parts;
    if (smoke) parts = *smoke;
    if (flames) {
        for (int p = 0; p < game::RaceFlame::kPipes; ++p) {
            float n[3];
            if (!g.exhaust_local(p, n)) continue;
            // FUN_00371E70: the flame starts 5 cm further out, seen from the body origin.
            const float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            for (game::SmokeParticle s : (*flames)[p]) {
                if (s.life <= 0.0f) continue;
                float l[3];
                for (int i = 0; i < 3; ++i) l[i] = n[i] + (len > 0.0f ? 0.05f * n[i] / len : 0.0f) + s.pos[i];
                for (int i = 0; i < 3; ++i) s.pos[i] = static_cast<float>(pos[i]) + l[0] * rot[i] + l[1] * rot[3 + i] + l[2] * rot[6 + i];
                parts.push_back(s);
            }
        }
    }
    car_pass_.draws.clear();
    ghost_pass_.draws.clear();
    mirror_pass_.draws.clear();
    if (mirror_wanted_ && view.driver && !view.back) update_mirror(cam, up0);
    const FxTarget to{&car_pass_, &street_vb_, &street_ib_, &smoke_vb_, &smoke_ib_};
    draw_street_lamps(v, to);
    draw_spectators(v);
    cones_.draw_numbers(*r_, v, car_pass_);
    if (skids && !skids->empty()) build_skid_marks(v, *skids, display_tick);
    if (!view.seat()) g.race_draws(v, car_pass_.draws);   // the car is not seen from the seat
    cars_end_ = car_pass_.draws.size();
    draw_petals(v, display_tick);
    if (!parts.empty() && smoke_tex_.tex) build_smoke(v, parts, to);
    draw_air(v, display_tick);
    draw_screen(weather_.shade(), 0.0f);   // the game makes its objects in the order snow, shade, mist, rain and draws them so
    draw_weather(v, display_tick);
    draw_screen(0.0f, weather_.flash());
}

void RaceCourse::append_rival_car(garage::Garage3D& rival_g, const double pos[3], const float rot[9], const float wheel_spin[4],
                                  const garage::Garage3D::CarLamps& lamps, const float* ground, const float* shade,
                                  float steer_vis, const float* wheel_susp, const float* wheel_omega, const float* ghost_box) {
    if (!loaded_ || !has_last_view_ || !rival_g.loaded()) return;
    garage::Garage3D::RaceView v = last_race_view_;
    if (ghost_box) {
        // FUN_0013AE20 only cuts the triangles at the near plane when a corner of the box is before it (SEEN); nothing is left of a car
        // that is behind it as a whole.
        bool ahead = false;
        for (int c = 0; c < 8; ++c) {
            float depth = v.view.m[3][2];
            for (int i = 0; i < 3; ++i) {
                double at = pos[i];
                for (int k = 0; k < 3; ++k) at += ghost_box[(c >> k & 1) ? 3 + k : k] * rot[3 * k + i];
                depth += static_cast<float>(at) * v.view.m[i][2];
            }
            ahead = ahead || depth >= v.near;
        }
        if (!ahead) return;
        std::string e;
        if (!ghost_under_.tex && r_ && !r_->create_render_target(Renderer::kTargetW, Renderer::kTargetH, ghost_under_, e)) return;
    }
    v.car = modelxf::identity();
    for (int i = 0; i < 3; ++i) {
        v.car.m[0][i] = rot[i];
        v.car.m[1][i] = rot[3 + i];
        v.car.m[2][i] = rot[6 + i];
        v.car.m[3][i] = static_cast<float>(pos[i]);
    }
    for (int w = 0; w < 4; ++w) {
        v.wheel_spin[w] = wheel_spin[w];
        v.wheel_omega[w] = wheel_omega ? wheel_omega[w] : 0.0f;
        v.wheel_susp[w] = wheel_susp ? wheel_susp[w] : 0.0f;
    }
    v.steer_angle = steer_vis;
    v.lamps = lamps;
    v.lamp_shadows.clear();
    if (ground) {
        v.have_ground = true;
        for (int i = 0; i < 12; ++i) v.ground[i / 3][i % 3] = ground[i];
    } else {
        v.have_ground = false;
    }
    if (shade) {
        const bool dark = lamps.night || wet_;
        v.shadow_alpha = std::clamp(0.587f * shade[0] + 0.114f * shade[1] + 0.29f * shade[2], dark ? 0.7f : 0.5f, dark ? 1.0f : 0.9f);
    }
    if (lamps.night) lamp_shadows(v);
    float glow = 0.0f, from[3] = {1.0f, 0.0f, 0.0f};
    if (last_race_view_.lamps.head > 0.0f) glow = headlight_glow(v.car.m[3], last_race_view_.car.m[3], last_race_view_.car.m[0], last_race_view_.lamps.head, from);
    set_car_light(rival_g, shade, glow, from);
    // The shadow of a ghost is drawn on every row, only the car itself is half through (SEEN).
    // Before the smoke, the weather and the other effects that lie over all cars.
    std::vector<ModelDraw> solid;
    if (ghost_box) rival_g.race_draws(v, ghost_pass_.draws, &solid);
    else rival_g.race_draws(v, solid);
    cars_end_ = std::min(cars_end_, car_pass_.draws.size());
    car_pass_.draws.insert(car_pass_.draws.begin() + static_cast<std::ptrdiff_t>(cars_end_), solid.begin(), solid.end());
    cars_end_ += solid.size();
    if (mirror_pass_.draws.empty() || ghost_box) return;
    v.view = mirror_view_;
    v.fx = static_cast<float>(kMirrorFocal);
    v.fy = static_cast<float>(kMirrorFocal * kFocalAspect);
    v.width = kMirrorW;
    v.height = kMirrorH;
    if (mirror_far_ > 0.0f) v.draw = mirror_far_;
    const float depth = v.car.m[3][0] * v.view.m[0][2] + v.car.m[3][1] * v.view.m[1][2] + v.car.m[3][2] * v.view.m[2][2] + v.view.m[3][2];
    if (depth < kMirrorNear || (mirror_far_ > 0.0f && depth > mirror_far_)) return;
    const size_t first = mirror_pass_.draws.size();
    rival_g.race_draws(v, mirror_pass_.draws);
    for (size_t i = first; i < mirror_pass_.draws.size(); ++i) {
        ModelDraw& d = mirror_pass_.draws[i];
        fit_target(d, v);
        if (d.cull == ModelCull::kBack) d.cull = ModelCull::kFront;
        else if (d.cull == ModelCull::kFront) d.cull = ModelCull::kBack;
    }
}

// Tyre skid marks (SLPM_660.22 FUN_00371cf0 / 0037b1d0, desc 0x003CB550): dark ribbon quads on the asphalt surface,
// drawn after the course road and before the car shadow/body (Z test, no Z write, normal alpha blend).
void RaceCourse::build_skid_marks(const garage::Garage3D::RaceView& v, const game::RaceSkidMarks& skids,
                                  int64_t display_tick) {
    if (!r_) return;
    const float* V = &v.view.m[0][0];
    const float depth[3] = {V[2], V[6], V[10]};
    const float depth_t = v.view.m[3][2];
    const game::RaceFxParams& fx = game::race_fx();
    const float hw = 0.5f * fx.skid_width;
    std::vector<ModelVertex> verts;
    std::vector<uint32_t> idx;
    auto node_alpha = [display_tick, &fx](const game::SkidNode& n) -> uint8_t {
        const int life = display_tick >= 0 ? (fx.skid_life - static_cast<int>(display_tick - n.tick)) : n.life;
        if (life <= 0) return 0;
        const float fade = (life < fx.skid_fade)
                               ? std::max(0.0f, static_cast<float>(life) / static_cast<float>(fx.skid_fade))
                               : 1.0f;
        const float a = n.alpha * fade;
        return static_cast<uint8_t>(std::min(255.0f, std::ceil(a * 255.0f / 128.0f)));
    };
    for (int w = 0; w < 4; ++w) {
        const auto& q = skids.wheel(w);
        if (q.size() < 2) continue;
        for (size_t i = 1; i < q.size(); ++i) {
            const game::SkidNode& p0 = q[i - 1];
            const game::SkidNode& p1 = q[i];
            if (p1.start) continue;
            // Sync with the kDisplayLag-delayed car snapshot so skid marks never protrude ahead of the rendered tyres.
            if (display_tick >= 0 && (p0.tick > display_tick || p1.tick > display_tick)) continue;
            const float d0 = p0.pos[0] * depth[0] + p0.pos[1] * depth[1] + p0.pos[2] * depth[2] + depth_t;
            const float d1 = p1.pos[0] * depth[0] + p1.pos[1] * depth[1] + p1.pos[2] * depth[2] + depth_t;
            if (d0 < kNear || d1 < kNear) continue;
            if (std::min(d0, d1) > fx.skid_far) continue;   // FUN_0037AC00
            const uint8_t a0 = node_alpha(p0);
            const uint8_t a1 = node_alpha(p1);
            if (a0 == 0 && a1 == 0) continue;
            const uint32_t base = static_cast<uint32_t>(verts.size());
            const game::SkidNode* ns[2] = {&p0, &p1};
            const uint8_t as[2] = {a0, a1};
            for (int e = 0; e < 2; ++e) {
                for (int side = -1; side <= 1; side += 2) {
                    ModelVertex mv{};
                    for (int c = 0; c < 3; ++c) mv.pos[c] = ns[e]->pos[c] + static_cast<float>(side) * hw * ns[e]->right[c];
                    // One picture per segment: u along the mark (the tread grooves), v across it.
                    mv.uv[0] = static_cast<float>(e);
                    mv.uv[1] = side < 0 ? 0.0f : 1.0f;
                    mv.col[0] = mv.col[1] = mv.col[2] = 128;
                    mv.col[3] = as[e];
                    mv.spare = 1.0f;
                    verts.push_back(mv);
                }
            }
            const uint32_t quad[6] = {0, 1, 2, 1, 3, 2};
            for (uint32_t t : quad) idx.push_back(base + t);
        }
    }
    r_->release_buffer(skid_vb_);
    r_->release_buffer(skid_ib_);
    if (idx.empty()) return;
    std::string err;
    if (!r_->create_static_buffer(verts.data(), static_cast<uint32_t>(verts.size() * sizeof(ModelVertex)), BufferUsage::kVertex, skid_vb_, err) ||
        !r_->create_static_buffer(idx.data(), static_cast<uint32_t>(idx.size() * sizeof(uint32_t)), BufferUsage::kIndex, skid_ib_, err)) {
        log_info("race course: skid buffers: %s", err.c_str());
        return;
    }
    modelxf::Mat4 proj{};
    proj.m[0][0] = v.fx;
    proj.m[1][1] = v.fy;
    proj.m[2][0] = modelxf::kCentreGs;
    proj.m[2][1] = modelxf::kCentreGs;
    proj.m[2][2] = 0.0f;
    proj.m[2][3] = 1.0f;
    proj.m[3][2] = v.near * 1048576.0f;
    ModelDrawSpec spec;
    spec.screen = modelxf::mul(v.view, proj);
    spec.mv = v.view;
    spec.rot = modelxf::identity();
    spec.env = false;
    spec.cull = ModelCull::kNone;
    ModelDraw d;
    d.vb = skid_vb_;
    d.ib = skid_ib_;
    d.first_index = 0;
    d.index_count = static_cast<uint32_t>(idx.size());
    d.tex = skid_tex_.tex;
    d.blend = ModelBlend::kNormal;
    d.depth = ModelDepth::kTestOnly;
    d.cull = ModelCull::kNone;
    d.sampler = 1;
    const float mat[4] = {1, 1, 1, 1};
    fill_model_uniforms(d.vs, spec, 1.0f, mat, modelxf::kFamUnlitVcol, 255.0f, false, 0.0f);
    d.ps.flags[0] = 1.0f;
    car_pass_.draws.push_back(d);
}

// FUN_001885A0: the three nearest lamps above the car within 18 m, one per post; FUN_00182FB0: the shadow fades out toward 18 m.
void RaceCourse::lamp_shadows(garage::Garage3D::RaceView& v) const {
    constexpr float kReach = 18.0f, kSamePost = 1.0f;
    const float* at = v.car.m[3];
    struct Near {
        std::array<float, 3> pos;
        float dist;
    };
    std::vector<Near> near;
    for (const auto& l : shadow_lamps_) {
        const float d = std::hypot(l[0] - at[0], l[2] - at[2]);
        if (l[1] < at[1] || d > kReach) continue;
        if (std::any_of(near.begin(), near.end(), [&](const Near& n) { return std::hypot(n.pos[0] - l[0], n.pos[2] - l[2]) < kSamePost; })) continue;
        near.insert(std::find_if(near.begin(), near.end(), [&](const Near& n) { return n.dist > d; }), {l, d});
        if (near.size() > 3) near.pop_back();
    }
    for (const Near& n : near) {
        garage::Garage3D::RaceView::LampShadow s{};
        for (int i = 0; i < 3; ++i) s.dir[i] = at[i] - n.pos[i];
        s.alpha = std::max(0.0f, kReach - std::hypot(s.dir[0], s.dir[1], s.dir[2])) / kReach;
        v.lamp_shadows.push_back(s);
    }
}

void RaceCourse::draw_street_lamps(const garage::Garage3D::RaceView& v, const FxTarget& to) {
    if (!r_ || street_lamps_.empty()) return;
    std::vector<ModelVertex> verts;
    std::vector<uint32_t> idx;
    size_t pic = 0;
    float eye[3];
    for (int i = 0; i < 3; ++i) eye[i] = -(v.view.m[3][0] * v.view.m[i][0] + v.view.m[3][1] * v.view.m[i][1] + v.view.m[3][2] * v.view.m[i][2]);
    for (const StreetLamp& l : street_lamps_) {
        float c[3];
        for (int k = 0; k < 3; ++k) c[k] = l.pos[0] * v.view.m[0][k] + l.pos[1] * v.view.m[1][k] + l.pos[2] * v.view.m[2][k] + v.view.m[3][k];
        const float h = 0.5f * l.size, reach = 0.528f * v.width / v.fx * c[2] + h;   // a little more than half of the picture
        // GUESS: 1 m in front of the lamp, so that its own housing does not hide the glow.
        const float shift = std::min(1.0f, 0.5f * c[2]), near = 1.0f - shift / std::max(c[2], kLampNear);
        if (c[2] < kLampNear || c[2] > kLampFar || std::fabs(c[0]) > reach || std::fabs(c[1]) > reach) continue;
        if (l.pic >= pics_.size() || !pics_[l.pic].tex) continue;
        pic = l.pic;   // one picture in every package
        const uint32_t base = static_cast<uint32_t>(verts.size());
        for (int k = 0; k < 4; ++k) {
            const float x = (k & 1) ? h : -h, y = (k & 2) ? h : -h;
            ModelVertex mv{};
            for (int i = 0; i < 3; ++i) mv.pos[i] = eye[i] + near * (l.pos[i] + x * v.view.m[i][0] + y * v.view.m[i][1] - eye[i]);
            mv.uv[0] = (k & 1) ? 1.0f : 0.0f;
            mv.uv[1] = (k & 2) ? 1.0f : 0.0f;
            // The colour counts 128 as full light (255). FIT: PCSX2_ref shows twice the light of the plain value at every distance.
            for (int i = 0; i < 3; ++i) mv.col[i] = static_cast<uint8_t>(std::clamp(l.col[i] * 255.0f / 128.0f, 0.0f, 255.0f));
            mv.col[3] = 255;
            mv.spare = 1.0f;
            verts.push_back(mv);
        }
        for (uint32_t t : {0u, 1u, 2u, 1u, 3u, 2u}) idx.push_back(base + t);
    }
    r_->release_buffer(*to.lamp_vb);
    r_->release_buffer(*to.lamp_ib);
    if (idx.empty()) return;
    std::string err;
    if (!r_->create_static_buffer(verts.data(), static_cast<uint32_t>(verts.size() * sizeof(ModelVertex)), BufferUsage::kVertex, *to.lamp_vb, err) ||
        !r_->create_static_buffer(idx.data(), static_cast<uint32_t>(idx.size() * sizeof(uint32_t)), BufferUsage::kIndex, *to.lamp_ib, err)) {
        log_info("race course: street lamps: %s", err.c_str());
        return;
    }
    modelxf::Mat4 proj{};
    proj.m[0][0] = v.fx;
    proj.m[1][1] = v.fy;
    proj.m[2][0] = proj.m[2][1] = modelxf::kCentreGs;
    proj.m[2][3] = 1.0f;
    proj.m[3][2] = v.near * 1048576.0f;
    ModelDrawSpec spec;
    spec.screen = modelxf::mul(v.view, proj);
    spec.mv = v.view;
    spec.rot = modelxf::identity();
    spec.env = false;
    ModelDraw d;
    d.vb = *to.lamp_vb;
    d.ib = *to.lamp_ib;
    d.index_count = static_cast<uint32_t>(idx.size());
    d.tex = pics_[pic].tex;
    d.blend = ModelBlend::kPremul;   // shader path with the integer steps of the GS, for a raw alpha: Cs As + Cd
    d.depth = ModelDepth::kTestOnly;
    d.cull = ModelCull::kNone;
    d.sampler = 1;
    const float mat[4] = {1, 1, 1, 1};
    fill_model_uniforms(d.vs, spec, 1.0f, mat, modelxf::kFamUnlitVcol, 255.0f, false, 0.0f);
    fit_target(d, v);
    d.ps.flags[0] = 1.0f;
    d.ps.flags[2] = 2.0f;
    // The course fog dims the glow with the distance (FOGCOL 0 for added pictures).
    if (v.fog_far > v.fog_near) {
        d.vs.fog[0] = v.fog_far;
        d.vs.fog[1] = 255.0f / (v.fog_far - v.fog_near);
        d.vs.fog[2] = 1.0f;
    }
    car_pass_.draws.push_back(d);
}

// Spectators (battle races only): upright camera-facing alpha-tested billboards from class package part 2.
void RaceCourse::draw_spectators(const garage::Garage3D::RaceView& v) {
    if (!r_ || !spectators_on_ || spectators_.empty()) return;
    struct SpecRun {
        size_t pic;
        uint32_t first;
        uint32_t count;
    };
    std::vector<ModelVertex> verts;
    std::vector<uint32_t> idx;
    std::vector<SpecRun> runs;
    const float right[3] = {v.view.m[0][0], v.view.m[1][0], v.view.m[2][0]};
    const float rlen = std::hypot(right[0], right[2]);
    const float rx = rlen > 1e-5f ? right[0] / rlen : 1.0f;
    const float rz = rlen > 1e-5f ? right[2] / rlen : 0.0f;
    for (const StreetLamp& s : spectators_) {
        if (s.pic >= pics_.size() || !pics_[s.pic].tex || s.size <= 0.0f) continue;
        float c[3];
        for (int k = 0; k < 3; ++k) c[k] = s.pos[0] * v.view.m[0][k] + s.pos[1] * v.view.m[1][k] + s.pos[2] * v.view.m[2][k] + v.view.m[3][k];
        const float h = 0.5f * s.size;
        if (c[2] < kLampNear || c[2] > kLampFar) continue;
        const uint32_t base = static_cast<uint32_t>(verts.size());
        const uint32_t first_idx = static_cast<uint32_t>(idx.size());
        for (int k = 0; k < 4; ++k) {
            const float sx = (k & 1) ? h : -h;
            const float sy = (k & 2) ? -h : h;
            ModelVertex mv{};
            mv.pos[0] = s.pos[0] + sx * rx;
            mv.pos[1] = s.pos[1] + sy + h;   // the place is on the ground
            mv.pos[2] = s.pos[2] + sx * rz;
            mv.uv[0] = (k & 1) ? 0.0f : 1.0f;
            mv.uv[1] = (k & 2) ? 1.0f : 0.0f;
            for (int i = 0; i < 3; ++i) mv.col[i] = static_cast<uint8_t>(std::clamp(s.col[i], 0.0f, 255.0f));
            mv.col[3] = 255;
            mv.spare = 1.0f;
            verts.push_back(mv);
        }
        for (uint32_t t : {0u, 1u, 2u, 1u, 3u, 2u}) idx.push_back(base + t);
        if (!runs.empty() && runs.back().pic == s.pic) {
            runs.back().count += 6;
        } else {
            runs.push_back({s.pic, first_idx, 6});
        }
    }
    r_->release_buffer(spectator_vb_);
    r_->release_buffer(spectator_ib_);
    if (idx.empty()) return;
    std::string err;
    if (!r_->create_static_buffer(verts.data(), static_cast<uint32_t>(verts.size() * sizeof(ModelVertex)), BufferUsage::kVertex, spectator_vb_, err) ||
        !r_->create_static_buffer(idx.data(), static_cast<uint32_t>(idx.size() * sizeof(uint32_t)), BufferUsage::kIndex, spectator_ib_, err)) {
        log_info("race course: spectators: %s", err.c_str());
        return;
    }
    modelxf::Mat4 proj{};
    proj.m[0][0] = v.fx;
    proj.m[1][1] = v.fy;
    proj.m[2][0] = proj.m[2][1] = modelxf::kCentreGs;
    proj.m[2][3] = 1.0f;
    proj.m[3][2] = v.near * 1048576.0f;
    ModelDrawSpec spec;
    spec.screen = modelxf::mul(v.view, proj);
    spec.mv = v.view;
    spec.rot = modelxf::identity();
    spec.env = false;
    ModelDraw d;
    d.vb = spectator_vb_;
    d.ib = spectator_ib_;
    d.blend = ModelBlend::kNormal;
    d.depth = ModelDepth::kWrite;
    d.cull = ModelCull::kNone;
    d.sampler = 1;
    const float mat[4] = {1, 1, 1, 1};
    fill_model_uniforms(d.vs, spec, 1.0f, mat, modelxf::kFamUnlitVcol, 255.0f, false, 0.0f);
    fit_target(d, v);
    d.ps.flags[0] = 1.0f;
    d.ps.flags[1] = 63.0f;
    if (v.fog_far > v.fog_near) {
        d.vs.fog[0] = v.fog_far;
        d.vs.fog[1] = 255.0f / (v.fog_far - v.fog_near);
        d.vs.fog[2] = 1.0f;
        std::copy(v.fog_col, v.fog_col + 3, d.ps.fogc);
    }
    for (const SpecRun& run : runs) {
        d.tex = pics_[run.pic].tex;
        d.first_index = run.first;
        d.index_count = run.count;
        car_pass_.draws.push_back(d);
    }
}

void RaceCourse::step_weather(const float eye[3], const float dir[3], int64_t tick) {
    if (weather_tick_ < 0 || tick < weather_tick_ || tick > weather_tick_ + 8) weather_tick_ = tick - 1;
    for (; weather_tick_ < tick; ++weather_tick_) {
        weather_.step(eye, dir);
        if (weather_.thunder() > 0) audio::sound().thunder(weather_.thunder());
    }
}

// Rain streaks are GS lines (one pixel of the 640 x 224 field), the mist puffs are GS sprites with a picture (VU1 program 0x38BC10 at 0x1888,
// draw type 4): upright squares, in the order of the game, left out when a corner lies outside of the guard band.
void RaceCourse::draw_weather(const garage::Garage3D::RaceView& v, int64_t tick) {
    if (!r_ || !weather_.any() || !weather_tex_.tex) return;
    float eye[3];
    for (int i = 0; i < 3; ++i) eye[i] = -(v.view.m[3][0] * v.view.m[i][0] + v.view.m[3][1] * v.view.m[i][1] + v.view.m[3][2] * v.view.m[i][2]);
    const float right[3] = {v.view.m[0][0], v.view.m[1][0], v.view.m[2][0]}, down[3] = {v.view.m[0][1], v.view.m[1][1], v.view.m[2][1]};
    const float dir[3] = {v.view.m[0][2], v.view.m[1][2], v.view.m[2][2]};
    step_weather(eye, dir, tick);
    const auto depth = [&](const float p[3]) { return (p[0] - eye[0]) * dir[0] + (p[1] - eye[1]) * dir[1] + (p[2] - eye[2]) * dir[2]; };
    std::vector<ModelVertex> verts;
    std::vector<uint32_t> idx;
    const auto quad = [&](const float p[4][3], const uint8_t* col, float alpha) {
        const uint32_t base = static_cast<uint32_t>(verts.size());
        for (int k = 0; k < 4; ++k) {
            ModelVertex mv{};
            for (int i = 0; i < 3; ++i) mv.pos[i] = p[k][i], mv.col[i] = static_cast<uint8_t>(col[i] * 128 / 255);   // no picture
            mv.uv[0] = static_cast<float>(k & 1);
            mv.uv[1] = static_cast<float>(k >> 1);
            mv.col[3] = static_cast<uint8_t>(std::clamp(alpha, 0.0f, 255.0f));
            mv.spare = 1.0f;
            verts.push_back(mv);
        }
        for (uint32_t t : {0u, 1u, 2u, 1u, 3u, 2u}) idx.push_back(base + t);
    };
    // Mist (FUN_003843B0): the original draws it into a 64 x 56 picture (views 9 and 10) with whole steps of the GS, and adds
    // that picture, enlarged, to the frame. Its depth buffer is a small copy of the frame's one; here every puff gets a cell of
    // its own at the same resolution, and the enlarged cell is added at the distance of the puff.
    mist_verts_.clear();
    if (mist_tex_.tex && mist_target_.tex && mist_sum_.tex) {
        const float fx = v.fx / kMistScale, fy = v.fy / kMistScale * (6.0f / 7.0f);   // 0.9125 of the main view, 0.782 of view 9
        int cell_x = 0, cell_y = 0, row_h = 0;
        for (const game::WeatherPuff& s : weather_.mist()) {
            const float d = depth(s.pos);
            if (d < kNear) continue;
            float x = 0.0f, y = 0.0f;
            for (int i = 0; i < 3; ++i) x += (s.pos[i] - eye[i]) * right[i], y += (s.pos[i] - eye[i]) * down[i];
            const float h = 0.5f * s.size;
            if ((std::fabs(x) + h) * fx > kGuardX * d || (std::fabs(y) + h) * fy > kGuardY * d) continue;
            // Pixels of the small picture; the GS samples at whole coordinates, the target at + 0.5.
            const float x0 = (x - h) * fx / d + 0.5f * kMistW + 0.5f, x1 = (x + h) * fx / d + 0.5f * kMistW + 0.5f;
            const float y0 = (y - h) * fy / d + 0.5f * kMistH + 0.5f, y1 = (y + h) * fy / d + 0.5f * kMistH + 0.5f;
            if (x1 <= 0.0f || x0 >= kMistW || y1 <= 0.0f || y0 >= kMistH) continue;
            // The cell: the visible part with one free pixel around it for the bilinear filter.
            const int ix0 = static_cast<int>(std::floor(std::max(x0, 0.0f))) - 1, ix1 = static_cast<int>(std::ceil(std::min(x1, static_cast<float>(kMistW)))) + 1;
            const int iy0 = static_cast<int>(std::floor(std::max(y0, 0.0f))) - 1, iy1 = static_cast<int>(std::ceil(std::min(y1, static_cast<float>(kMistH)))) + 1;
            if (cell_x + ix1 - ix0 > kMistAtlasW) cell_x = 0, cell_y += row_h, row_h = 0;
            if (cell_y + iy1 - iy0 > kMistAtlasH) break;
            const float ox = static_cast<float>(cell_x - ix0), oy = static_cast<float>(cell_y - iy0);
            cell_x += ix1 - ix0;
            row_h = std::max(row_h, iy1 - iy0);
            const float cx0 = std::max(x0, static_cast<float>(ix0)), cx1 = std::min(x1, static_cast<float>(ix1));
            const float cy0 = std::max(y0, static_cast<float>(iy0)), cy1 = std::min(y1, static_cast<float>(iy1));
            GsVertex q[4];
            const uint32_t base = static_cast<uint32_t>(verts.size());
            for (int k = 0; k < 4; ++k) {
                const float px = (k & 1) ? cx1 : cx0, py = (k & 2) ? cy1 : cy0;
                q[k] = {ox + px, oy + py, (px - x0) / (x1 - x0), (py - y0) / (y1 - y0), 128, 128, 128, std::trunc(s.alpha), 1};
                // The enlarged cell in the frame: 10 x 8 pixels per pixel of the small picture.
                const float tx = std::clamp((k & 1) ? ix1 - 0.5f : ix0 + 0.5f, 0.0f, static_cast<float>(kMistW));
                const float ty = std::clamp((k & 2) ? iy1 - 0.5f : iy0 + 0.5f, 0.0f, static_cast<float>(kMistH));
                const float sx = (tx - 0.5f * kMistW) * Renderer::kTargetW / kMistW * d / v.fx, sy = (ty - 0.5f * kMistH) * Renderer::kTargetH / kMistH * d / v.fy;
                ModelVertex mv{};
                for (int i = 0; i < 3; ++i) mv.pos[i] = eye[i] + d * dir[i] + sx * right[i] + sy * down[i], mv.col[i] = 128;
                mv.col[3] = 256 / kMistGain;   // the shader takes 255 as 1.0
                mv.uv[0] = (ox + tx) / kMistAtlasW;
                mv.uv[1] = (oy + ty) / kMistAtlasH;
                mv.spare = 1.0f;
                verts.push_back(mv);
            }
            for (uint32_t k : {0u, 1u, 2u, 1u, 3u, 2u}) mist_verts_.push_back(q[k]), idx.push_back(base + k);
        }
    }
    const uint32_t mist_count = static_cast<uint32_t>(idx.size());
    for (const game::WeatherStreak& s : weather_.streaks()) {
        const float da = depth(s.a), db = depth(s.b);
        if (da < kNear || db < kNear) continue;
        float p[4][3];
        for (int i = 0; i < 3; ++i) {
            p[0][i] = s.a[i] - 0.5f * da / v.fx * right[i];
            p[1][i] = s.a[i] + 0.5f * da / v.fx * right[i];
            p[2][i] = s.b[i] - 0.5f * db / v.fx * right[i];
            p[3][i] = s.b[i] + 0.5f * db / v.fx * right[i];
        }
        quad(p, weather_.rain_col(), s.alpha);
    }
    r_->release_buffer(weather_vb_);
    r_->release_buffer(weather_ib_);
    if (idx.empty()) return;
    std::string err;
    if (!r_->create_static_buffer(verts.data(), static_cast<uint32_t>(verts.size() * sizeof(ModelVertex)), BufferUsage::kVertex, weather_vb_, err) ||
        !r_->create_static_buffer(idx.data(), static_cast<uint32_t>(idx.size() * sizeof(uint32_t)), BufferUsage::kIndex, weather_ib_, err)) {
        log_info("race course: weather: %s", err.c_str());
        return;
    }
    modelxf::Mat4 proj{};
    proj.m[0][0] = v.fx;
    proj.m[1][1] = v.fy;
    proj.m[2][0] = proj.m[2][1] = modelxf::kCentreGs;
    proj.m[2][3] = 1.0f;
    proj.m[3][2] = v.near * 1048576.0f;
    ModelDrawSpec spec;
    spec.screen = modelxf::mul(v.view, proj);
    spec.mv = v.view;
    spec.rot = modelxf::identity();
    spec.env = false;
    ModelDraw d;
    d.vb = weather_vb_;
    d.ib = weather_ib_;
    d.tex = weather_tex_.tex;
    d.blend = ModelBlend::kNormal;
    d.depth = ModelDepth::kTestOnly;
    d.cull = ModelCull::kNone;
    d.sampler = 1;
    const float mat[4] = {1, 1, 1, 1};
    fill_model_uniforms(d.vs, spec, 1.0f, mat, modelxf::kFamUnlitVcol, 255.0f, false, 0.0f);
    d.ps.flags[0] = 1.0f;
    if (mist_count > 0) {
        ModelDraw m = d;
        m.index_count = mist_count;
        m.tex = mist_sum_.tex;
        m.blend = ModelBlend::kAdd;   // ALPHA 0x48 with colour 128, no fog
        car_pass_.draws.push_back(m);
    }
    d.first_index = mist_count;
    d.index_count = static_cast<uint32_t>(idx.size()) - mist_count;
    if (d.index_count > 0) car_pass_.draws.push_back(d);
}

// Petals: turned diamonds in the picture plane, opaque where the picture has alpha 0x40 or more (TEST 0x5040B), with fog.
void RaceCourse::draw_petals(const garage::Garage3D::RaceView& v, int64_t tick) {
    if (!r_ || !petals_.any() || !petal_tex_.tex) return;
    if (petal_tick_ < 0 || tick < petal_tick_ || tick > petal_tick_ + 8) petal_tick_ = tick - 1;
    for (; petal_tick_ < tick; ++petal_tick_) petals_.step();
    float eye[3];
    for (int i = 0; i < 3; ++i) eye[i] = -(v.view.m[3][0] * v.view.m[i][0] + v.view.m[3][1] * v.view.m[i][1] + v.view.m[3][2] * v.view.m[i][2]);
    const float right[3] = {v.view.m[0][0], v.view.m[1][0], v.view.m[2][0]}, down[3] = {v.view.m[0][1], v.view.m[1][1], v.view.m[2][1]};
    const float dir[3] = {v.view.m[0][2], v.view.m[1][2], v.view.m[2][2]};
    std::vector<ModelVertex> verts;
    std::vector<uint32_t> idx;
    petals_.visit(eye, dir, [&](const game::Petal& s, const float p[3]) {
        if ((p[0] - eye[0]) * dir[0] + (p[1] - eye[1]) * dir[1] + (p[2] - eye[2]) * dir[2] < kNear) return;
        float a[2], b[2];
        game::RacePetals::axes(s, a, b);
        const uint32_t base = static_cast<uint32_t>(verts.size());
        for (int k = 0; k < 4; ++k) {
            const float sa = (k & 1) ? 1.0f : -1.0f, sb = (k & 2) ? 1.0f : -1.0f;
            const float x = sa * a[0] + sb * b[0], y = sa * a[1] + sb * b[1];
            ModelVertex mv{};
            for (int i = 0; i < 3; ++i) mv.pos[i] = p[i] + x * right[i] + y * down[i], mv.col[i] = petals_.col()[i];
            mv.uv[0] = static_cast<float>(k >> 1);
            mv.uv[1] = static_cast<float>(k & 1);
            mv.col[3] = static_cast<uint8_t>(std::min(255, (petals_.alpha() * 255 + 127) / 128));   // the shader scales it by 128 / 255
            mv.spare = 1.0f;
            verts.push_back(mv);
        }
        for (uint32_t t : {0u, 1u, 2u, 1u, 3u, 2u}) idx.push_back(base + t);
    });
    r_->release_buffer(petal_vb_);
    r_->release_buffer(petal_ib_);
    if (idx.empty()) return;
    std::string err;
    if (!r_->create_static_buffer(verts.data(), static_cast<uint32_t>(verts.size() * sizeof(ModelVertex)), BufferUsage::kVertex, petal_vb_, err) ||
        !r_->create_static_buffer(idx.data(), static_cast<uint32_t>(idx.size() * sizeof(uint32_t)), BufferUsage::kIndex, petal_ib_, err)) {
        log_info("race course: petals: %s", err.c_str());
        return;
    }
    modelxf::Mat4 proj{};
    proj.m[0][0] = v.fx;
    proj.m[1][1] = v.fy;
    proj.m[2][0] = proj.m[2][1] = modelxf::kCentreGs;
    proj.m[2][3] = 1.0f;
    proj.m[3][2] = v.near * 1048576.0f;
    ModelDrawSpec spec;
    spec.screen = modelxf::mul(v.view, proj);
    spec.mv = v.view;
    spec.rot = modelxf::identity();
    spec.env = false;
    ModelDraw d;
    d.vb = petal_vb_;
    d.ib = petal_ib_;
    d.index_count = static_cast<uint32_t>(idx.size());
    d.tex = petal_tex_.tex;
    d.blend = ModelBlend::kOpaque;
    d.depth = ModelDepth::kWrite;
    d.cull = ModelCull::kNone;
    d.sampler = 1;
    const float mat[4] = {1, 1, 1, 1};
    fill_model_uniforms(d.vs, spec, 1.0f, mat, modelxf::kFamUnlitVcol, 255.0f, false, 0.0f);
    d.ps.flags[0] = 1.0f;
    d.ps.flags[1] = 63.0f;
    if (v.fog_far > v.fog_near) {
        d.vs.fog[0] = v.fog_far;
        d.vs.fog[1] = 255.0f / (v.fog_far - v.fog_near);
        d.vs.fog[2] = 1.0f;
        std::copy(v.fog_col, v.fog_col + 3, d.ps.fogc);
    }
    car_pass_.draws.push_back(d);
}

// Moths and leaves: opaque where the alpha is 0x40 or more (TEST 0x5040B), so the lamps cut the moths off sharply. Clouds of mist: normal
// blending without depth writes, in the order of the game. All of them have the course fog.
void RaceCourse::draw_air(const garage::Garage3D::RaceView& v, int64_t tick) {
    if (!r_ || (!air_.any() && weather_.snow().empty())) return;
    float eye[3];
    for (int i = 0; i < 3; ++i) eye[i] = -(v.view.m[3][0] * v.view.m[i][0] + v.view.m[3][1] * v.view.m[i][1] + v.view.m[3][2] * v.view.m[i][2]);
    const float right[3] = {v.view.m[0][0], v.view.m[1][0], v.view.m[2][0]}, down[3] = {v.view.m[0][1], v.view.m[1][1], v.view.m[2][1]};
    const float dir[3] = {v.view.m[0][2], v.view.m[1][2], v.view.m[2][2]};
    if (air_tick_ < 0 || tick < air_tick_ || tick > air_tick_ + 8) air_tick_ = tick - 1;
    for (; air_tick_ < tick; ++air_tick_) air_.step(eye, v.car.m);
    if (weather_.any()) step_weather(eye, dir, tick);
    std::vector<game::AirSprite> snow(weather_.snow().size());
    for (size_t n = 0; n < snow.size(); ++n) {
        const game::WeatherPuff& s = weather_.snow()[n];
        std::copy(s.pos, s.pos + 3, snow[n].pos);
        for (int i = 0; i < 3; ++i) snow[n].col[i] = weather_.snow_col()[i];
        snow[n].size = s.size;
        snow[n].alpha = s.alpha;
        snow[n].cs = 1.0f;
        snow[n].sn = s.sn;
    }
    std::vector<ModelVertex> verts;
    std::vector<uint32_t> idx;
    uint32_t first[6] = {};
    const auto add = [&](const std::vector<game::AirSprite>& list, size_t from, size_t to, bool leaf) {
        for (size_t n = from; n < to; ++n) {
            const game::AirSprite& s = list[n];
            float d = 0.0f;
            for (int i = 0; i < 3; ++i) d += (s.pos[i] - eye[i]) * dir[i];
            const float va = std::ceil(s.alpha * 255.0f / 128.0f);   // the shader scales it by 128 / 255
            if (d < kNear || va < 1.0f) continue;
            // The first row of the picture is on the left (VU program 0x2860).
            float a[2] = {s.size * s.cs, s.size * s.sn}, b[2] = {-s.size * s.sn, s.size * s.cs};
            if (leaf) {
                game::Petal t{};
                t.size = s.size;
                for (int k = 0; k < 2; ++k) t.angle[k] = s.angle[k];
                game::RacePetals::axes(t, a, b);
            }
            const uint32_t base = static_cast<uint32_t>(verts.size());
            for (int k = 0; k < 4; ++k) {
                const float sa = (k & 1) ? 1.0f : -1.0f, sb = (k & 2) ? 1.0f : -1.0f;
                const float x = sa * a[0] + sb * b[0], y = sa * a[1] + sb * b[1];
                ModelVertex mv{};
                for (int i = 0; i < 3; ++i) {
                    mv.pos[i] = s.pos[i] + x * right[i] + y * down[i];
                    mv.col[i] = static_cast<uint8_t>(std::clamp(s.col[i], 0.0f, 255.0f));
                }
                mv.uv[0] = static_cast<float>(k >> 1);
                mv.uv[1] = static_cast<float>(k & 1);
                mv.col[3] = static_cast<uint8_t>(std::min(255.0f, va));
                mv.spare = 1.0f;
                verts.push_back(mv);
            }
            // The VU program leaves out a triangle with a corner outside of its guard band (mist close to the camera).
            bool out[4];
            for (int k = 0; k < 4; ++k) {
                float x = 0.0f, y = 0.0f;
                for (int i = 0; i < 3; ++i) {
                    x += (verts[base + k].pos[i] - eye[i]) * right[i];
                    y += (verts[base + k].pos[i] - eye[i]) * down[i];
                }
                out[k] = std::fabs(x * v.fx) > kGuardX * d || std::fabs(y * v.fy) > kGuardY * d;
            }
            if (!out[0] && !out[1] && !out[2])
                for (uint32_t t : {0u, 1u, 2u}) idx.push_back(base + t);
            if (!out[1] && !out[2] && !out[3])
                for (uint32_t t : {1u, 3u, 2u}) idx.push_back(base + t);
        }
    };
    const size_t half = air_.leaves().size() / 2;
    add(air_.moths(), 0, air_.moths().size(), false);
    first[1] = static_cast<uint32_t>(idx.size());
    add(air_.leaves(), 0, half, true);
    first[2] = static_cast<uint32_t>(idx.size());
    add(air_.leaves(), half, air_.leaves().size(), true);
    first[3] = static_cast<uint32_t>(idx.size());
    add(air_.clouds(), 0, air_.clouds().size(), false);
    first[4] = static_cast<uint32_t>(idx.size());
    add(snow, 0, snow.size(), false);
    first[5] = static_cast<uint32_t>(idx.size());
    r_->release_buffer(air_vb_);
    r_->release_buffer(air_ib_);
    if (idx.empty()) return;
    std::string err;
    if (!r_->create_static_buffer(verts.data(), static_cast<uint32_t>(verts.size() * sizeof(ModelVertex)), BufferUsage::kVertex, air_vb_, err) ||
        !r_->create_static_buffer(idx.data(), static_cast<uint32_t>(idx.size() * sizeof(uint32_t)), BufferUsage::kIndex, air_ib_, err)) {
        log_info("race course: moths, leaves, mist: %s", err.c_str());
        return;
    }
    modelxf::Mat4 proj{};
    proj.m[0][0] = v.fx;
    proj.m[1][1] = v.fy;
    proj.m[2][0] = proj.m[2][1] = modelxf::kCentreGs;
    proj.m[2][3] = 1.0f;
    proj.m[3][2] = v.near * 1048576.0f;
    ModelDrawSpec spec;
    spec.screen = modelxf::mul(v.view, proj);
    spec.mv = v.view;
    spec.rot = modelxf::identity();
    spec.env = false;
    for (int k = 0; k < 5; ++k) {
        if (first[k + 1] == first[k] || !air_tex_[k].tex) continue;
        const bool mist = k == 3;
        ModelDraw d;
        d.vb = air_vb_;
        d.ib = air_ib_;
        d.first_index = first[k];
        d.index_count = first[k + 1] - first[k];
        d.tex = air_tex_[k].tex;
        d.blend = mist ? ModelBlend::kNormal : ModelBlend::kOpaque;
        d.depth = mist ? ModelDepth::kTestOnly : ModelDepth::kWrite;
        d.cull = ModelCull::kNone;
        d.sampler = 1;
        const float mat[4] = {1, 1, 1, 1};
        fill_model_uniforms(d.vs, spec, 1.0f, mat, modelxf::kFamUnlitVcol, 255.0f, false, 0.0f);
        d.ps.flags[0] = 1.0f;
        if (!mist) d.ps.flags[1] = 63.0f;
        if (v.fog_far > v.fog_near) {
            d.vs.fog[0] = v.fog_far;
            d.vs.fog[1] = 255.0f / (v.fog_far - v.fog_near);
            d.vs.fog[2] = 1.0f;
            std::copy(v.fog_col, v.fog_col + 3, d.ps.fogc);
        }
        car_pass_.draws.push_back(d);
    }
}

// What the weather does to the whole picture: the shade of the storms, before the mist and the rain, and the lightning after all other objects.
//   shade     (Cd - colour) * factor
//   lightning three sprites, FUN_00381BB0: (Cd - 16) * f everywhere (ALPHA 0xA1), then 255 * f more in the sky and
//             beyond the far plane (the second one puts f into the alpha of these pixels, the third one adds white with ALPHA 0x58).
void RaceCourse::draw_screen(float shade, float flash) {
    shade /= 128.0f;
    flash /= 128.0f;
    if (!r_ || (shade <= 0.0f && flash <= 0.0f)) return;
    if (!screen_ib_) {
        ModelVertex q[8]{};
        for (int k = 0; k < 8; ++k) {   // near and far, in GS pixels; a little more than the target
            q[k].pos[0] = modelxf::kCentreGs + (k & 1 ? 1000.0f : -1000.0f);
            q[k].pos[1] = modelxf::kCentreGs + (k & 2 ? 1000.0f : -1000.0f);
            q[k].pos[2] = k < 4 ? 1048575.0f : 0.0f;
        }
        const uint32_t idx[12] = {0, 1, 2, 1, 3, 2, 4, 5, 6, 5, 7, 6};
        std::string err;
        if (!r_->create_static_buffer(q, sizeof q, BufferUsage::kVertex, screen_vb_, err) ||
            !r_->create_static_buffer(idx, sizeof idx, BufferUsage::kIndex, screen_ib_, err)) {
            log_info("race course: shade: %s", err.c_str());
            return;
        }
    }
    ModelDrawSpec spec;
    spec.screen = spec.mv = spec.rot = modelxf::identity();
    spec.env = false;
    const float mat[4] = {1, 1, 1, 1};
    const auto add = [&](bool sky, ModelBlend blend, const float col[3], float f) {
        ModelDraw d;
        d.vb = screen_vb_;
        d.ib = screen_ib_;
        d.first_index = sky ? 6 : 0;
        d.index_count = 6;
        d.tex = weather_tex_.tex;
        d.blend = blend;
        d.depth = ModelDepth::kTestOnly;
        d.cull = ModelCull::kNone;
        // The Z of the game goes from 0x7FFF (FIT) at 1 m to 0 at the draw distance; the second sprite has Z 0x10 and ZTST GREATER.
        const float back = draw_distance_ > 1.0f ? 1.0f / draw_distance_ + (1.0f - 1.0f / draw_distance_) * 16.0f / 32767.0f : 0.0f;
        spec.screen.m[3][2] = sky ? kNear * 1048576.0f * back : 0.0f;
        fill_model_uniforms(d.vs, spec, 1.0f, mat, modelxf::kFamUnlitVcol, 255.0f, false, 0.0f);
        d.ps.flags[3] = 1.0f;
        // The GS drops the fraction, the target rounds.
        for (int i = 0; i < 3; ++i) d.ps.fogc[i] = (col[i] * f + (blend == ModelBlend::kSubScale ? 0.498f : -0.498f)) / 255.0f;
        d.ps.fogc[3] = blend == ModelBlend::kSubScale ? f : 1.0f;
        car_pass_.draws.push_back(d);
    };
    if (shade > 0.0f) {
        const uint8_t* s = weather_.shade_col();
        const float col[3] = {static_cast<float>(s[0]), static_cast<float>(s[1]), static_cast<float>(s[2])};
        add(false, ModelBlend::kSubScale, col, shade);
    }
    if (flash > 0.0f) {
        static constexpr float kDark[3] = {16, 16, 16}, kWhite[3] = {255, 255, 255};
        add(false, ModelBlend::kSubScale, kDark, flash);
        add(true, ModelBlend::kAdd, kWhite, flash);
    }
}

// Smoke billboards (fx3): one camera-facing quad per live particle, side = size (GUESS: fitted on the oracle frame), rotated by the
// particle angle; GS state of the oracle draws: TME, TFX = MODULATE, ABE with ALPHA 0x44 (Cs As + Cd (1 - As)), Z test, no Z write.
void RaceCourse::build_smoke(const garage::Garage3D::RaceView& v, const std::vector<game::SmokeParticle>& smoke, const FxTarget& to) {
    if (!r_) return;
    const float* V = &v.view.m[0][0];
    const float right[3] = {V[0], V[4], V[8]};   // camera x (right) in world: column 0 of the row-vector view matrix
    const float down[3] = {V[1], V[5], V[9]};    // camera y (down)
    const float depth[3] = {V[2], V[6], V[10]};
    struct Item {
        float d;
        size_t i;
    };
    std::vector<Item> order;
    order.reserve(smoke.size());
    for (size_t i = 0; i < smoke.size(); ++i) {
        const float* p = smoke[i].pos;
        order.push_back({p[0] * depth[0] + p[1] * depth[1] + p[2] * depth[2] + v.view.m[3][2], i});
    }
    // Smoke far to near. The flames come after all of it, in their own order: the game draws its effect objects one after the other
    // (FUN_00373F00: 0 = smoke and dust, 1..4 = flames of the pipes) and does not sort between them.
    std::stable_sort(order.begin(), order.end(), [&](const Item& a, const Item& b) {
        const bool fa = smoke[a.i].type >= 20, fb = smoke[b.i].type >= 20;
        if (fa != fb) return fb;
        return !fa && a.d > b.d;
    });
    auto tex_for = [&](uint8_t type) -> GpuTextureObj* {
        if (type == 20 || type == 21) return flame_tex_[type - 20].tex;
        if (type == 1) return spray_tex_.tex;
        if (type == 3 || type == 4) return stir_tex_[type - 3].tex;
        if (type == 10 || type == 11) return mud_tex_[type - 10].tex;
        if (type >= 5 && type <= 9 && dirt_tex_.tex) return dirt_tex_.tex;
        return smoke_tex_.tex;
    };
    struct FxRun {
        GpuTextureObj* tex;
        uint32_t first;
        uint32_t count;
        float premul;   // ps.flags[2]: 0 = smoke, 1 / 2 = flame with ALPHA 0x44 / 0x48, -1 = opaque (leaves)
    };
    std::vector<FxRun> runs;
    std::vector<ModelVertex> verts;
    std::vector<uint32_t> idx;
    verts.reserve(order.size() * 4);
    for (const Item& it : order) {
        if (it.d < kNear) continue;
        const game::SmokeParticle& s = smoke[it.i];
        const float h = 0.5f * game::RaceSmoke::size(s) * kSmokeSide;
        const float a = game::RaceSmoke::alpha(s);
        // The descriptor alpha goes above 128: the vertex byte holds half of it, the material doubles it again (mat below).
        const uint8_t va = static_cast<uint8_t>(std::min(255.0f, std::ceil(a * 255.0f / 256.0f)));
        if (va == 0) continue;
        GpuTextureObj* tx = tex_for(s.type);
        if (!tx) continue;
        const float cs = std::cos(s.rot), sn = std::sin(s.rot);
        const uint32_t base = static_cast<uint32_t>(verts.size());
        const uint32_t first_idx = static_cast<uint32_t>(idx.size());
        uint8_t rgb[3] = {128, 128, 128};
        game::RaceSmoke::color(s, rgb);
        static const float cx[4] = {-1, 1, -1, 1}, cy[4] = {-1, -1, 1, 1};
        for (int k = 0; k < 4; ++k) {
            const bool up = game::RaceSmoke::upright(s);
            // The turned picture is mirrored left to right (seen in PCSX2_ref on the exhaust flame and the dust).
            const float ox = -h * (cs * cx[k] - sn * cy[k]), oy = h * (sn * cx[k] + cs * cy[k]);
            ModelVertex mv{};
            for (int c = 0; c < 3; ++c) mv.pos[c] = s.pos[c] + (up ? 0.5f * h * cx[k] * right[c] + (c == 1 && cy[k] < 0 ? h : 0.0f) : ox * right[c] + oy * down[c]);
            mv.uv[0] = cx[k] < 0 ? 0.0f : 1.0f;
            mv.uv[1] = cy[k] < 0 ? 0.0f : 1.0f;
            mv.col[0] = rgb[0];
            mv.col[1] = rgb[1];
            mv.col[2] = rgb[2];
            mv.col[3] = va;
            mv.spare = 1.0f;
            verts.push_back(mv);
        }
        const uint32_t q[6] = {0, 1, 2, 1, 3, 2};
        for (uint32_t t : q) idx.push_back(base + t);
        const float bl = game::RaceSmoke::opaque(s) ? -1.0f : game::RaceSmoke::additive(s) ? 2.0f : s.type < 20 ? 0.0f : 1.0f;
        if (!runs.empty() && runs.back().tex == tx && runs.back().premul == bl) {
            runs.back().count += 6;
        } else {
            runs.push_back({tx, first_idx, 6, bl});
        }
    }
    r_->release_buffer(*to.smoke_vb);
    r_->release_buffer(*to.smoke_ib);
    if (idx.empty()) return;
    std::string err;
    if (!r_->create_static_buffer(verts.data(), static_cast<uint32_t>(verts.size() * sizeof(ModelVertex)), BufferUsage::kVertex, *to.smoke_vb, err) ||
        !r_->create_static_buffer(idx.data(), static_cast<uint32_t>(idx.size() * sizeof(uint32_t)), BufferUsage::kIndex, *to.smoke_ib, err)) {
        log_info("race course: smoke buffers: %s", err.c_str());
        return;
    }
    modelxf::Mat4 proj{};
    proj.m[0][0] = v.fx;
    proj.m[1][1] = v.fy;
    proj.m[2][0] = modelxf::kCentreGs;
    proj.m[2][1] = modelxf::kCentreGs;
    proj.m[2][2] = 0.0f;
    proj.m[2][3] = 1.0f;
    proj.m[3][2] = v.near * 1048576.0f;
    ModelDrawSpec spec;
    spec.screen = modelxf::mul(v.view, proj);
    spec.mv = v.view;
    spec.rot = modelxf::identity();
    spec.env = false;
    spec.cull = ModelCull::kNone;
    ModelDraw d;
    d.vb = *to.smoke_vb;
    d.ib = *to.smoke_ib;
    d.depth = ModelDepth::kTestOnly;
    d.cull = ModelCull::kNone;
    d.sampler = 1;   // linear (TEX1 lin = 1)
    const float mat[4] = {1, 1, 1, 2};
    fill_model_uniforms(d.vs, spec, 1.0f, mat, modelxf::kFamUnlitVcol, 255.0f, false, 0.0f);
    fit_target(d, v);
    d.ps.flags[0] = 1.0f;
    for (const FxRun& run : runs) {
        d.tex = run.tex;
        const bool opaque = run.premul < 0.0f;
        d.blend = opaque ? ModelBlend::kOpaque : run.premul > 0.0f ? ModelBlend::kPremul : ModelBlend::kNormal;
        d.depth = opaque ? ModelDepth::kWrite : ModelDepth::kTestOnly;
        d.ps.flags[1] = opaque ? 63.0f : 0.0f;
        d.ps.flags[2] = std::max(0.0f, run.premul);
        if (v.fog_far > v.fog_near) {
            d.vs.fog[0] = v.fog_far;
            d.vs.fog[1] = 255.0f / (v.fog_far - v.fog_near);
            d.vs.fog[2] = 1.0f;
            for (int c = 0; c < 3; ++c) d.ps.fogc[c] = run.premul > 1.5f ? 0.0f : v.fog_col[c];   // added draws use FOGCOL 0
        }
        d.first_index = run.first;
        d.index_count = run.count;
        to.pass->draws.push_back(d);
    }
}

void RaceCourse::emit(GsBatch& gs) {
    if (!loaded_) return;
    if (!env_pass_.draws.empty()) {
        gs.add_model(env_pass_);
        // The map is darkened: colour x +0x40 / 128 of the scene record (FUN_00162350).
        const float S = static_cast<float>(kEnvSize), a = static_cast<float>(128.0 * (1.0 - sun_.map_keep));
        const GsVertex t1[3] = {{0, 0, 0, 0, 0, 0, 0, a, 0}, {S, 0, 0, 0, 0, 0, 0, a, 0}, {0, S, 0, 0, 0, 0, 0, a, 0}};
        const GsVertex t2[3] = {{S, 0, 0, 0, 0, 0, 0, a, 0}, {0, S, 0, 0, 0, 0, 0, a, 0}, {S, S, 0, 0, 0, 0, 0, a, 0}};
        gs.add_triangle(env_color_, nullptr, GsBlend::kNormal, t1);
        gs.add_triangle(env_color_, nullptr, GsBlend::kNormal, t2);
        // Sun glare, added. The half sphere also leaves alpha 1.0 in the disc it covers (the GS writes the source alpha).
        for (size_t i = 0; i + 2 < glare_.size(); i += 3) {
            GsVertex t[3];
            for (int k = 0; k < 3; ++k) {
                const GlareVertex& g = glare_[i + k];
                const float c = 255.0f * g.c;   // untextured: 255 = full
                t[k] = {g.x, g.y, 0, 0, c, c, c, 128, 0};
            }
            gs.add_triangle(env_color_, nullptr, GsBlend::kAdd, t);
        }
    }
    if (road_mirror_) gs.add_model(road_pass_);
    gs.add_model(pass_);
    emit_sun(gs);
    if (!mirror_pass_.draws.empty()) gs.add_model(mirror_pass_);
    if (!mist_verts_.empty()) {
        gs.clear_target(mist_target_, 0.0f, 0.0f, 0.0f, 1.0f);
        for (size_t i = 0; i + 2 < mist_verts_.size(); i += 3) {
            const GsVertex t[3] = {mist_verts_[i], mist_verts_[i + 1], mist_verts_[i + 2]};
            gs.add_triangle(mist_target_, &mist_tex_, GsBlend::kAdd, t);
        }
        const float w = static_cast<float>(kMistAtlasW), h = static_cast<float>(kMistAtlasH), c = 128.0f * kMistGain;
        // Each puff left its own alpha behind: back to 1.0 without a change of the colours.
        const GsVertex o[4] = {{0, 0, 0, 0, 0, 0, 0, 128, 0}, {w, 0, 0, 0, 0, 0, 0, 128, 0}, {0, h, 0, 0, 0, 0, 0, 128, 0}, {w, h, 0, 0, 0, 0, 0, 128, 0}};
        gs.add_triangle(mist_target_, nullptr, GsBlend::kAdd, {o[0], o[1], o[2]});
        gs.add_triangle(mist_target_, nullptr, GsBlend::kAdd, {o[1], o[3], o[2]});
        // A brighter copy: every puff added to the frame is rounded to whole levels, small fractions would add up otherwise.
        gs.clear_target(mist_sum_, 0.0f, 0.0f, 0.0f, 1.0f);
        const GsVertex q[4] = {{0, 0, 0, 0, c, c, c, 128, 1}, {w, 0, 1, 0, c, c, c, 128, 1}, {0, h, 0, 1, c, c, c, 128, 1}, {w, h, 1, 1, c, c, c, 128, 1}};
        gs.add_triangle(mist_sum_, &mist_target_, GsBlend::kNormal, {q[0], q[1], q[2]});
        gs.add_triangle(mist_sum_, &mist_target_, GsBlend::kNormal, {q[1], q[3], q[2]});
    }
    if (!car_pass_.draws.empty()) gs.add_model(car_pass_);
    if (!ghost_pass_.draws.empty()) {
        // The game draws a ghost on every second row only (SCANMSK 3), and the copy to the field takes the mean of two rows: half through.
        const auto copy = [&](const GpuTexture& to, const GpuTexture& from, float flags, float a) {
            const float w = static_cast<float>(Renderer::kTargetW), h = static_cast<float>(Renderer::kTargetH);
            const auto vtx = [&](float x, float y) { return GsVertex{x * w, y * h, x, y, 128, 128, 128, a, flags}; };
            const GsVertex t1[3] = {vtx(0, 0), vtx(1, 0), vtx(0, 1)}, t2[3] = {vtx(1, 0), vtx(0, 1), vtx(1, 1)};
            gs.add_triangle(to, &from, GsBlend::kNormal, t1);
            gs.add_triangle(to, &from, GsBlend::kNormal, t2);
        };
        copy(ghost_under_, color_, 32, 128.0f);   // opaque, alpha 1
        ghost_pass_.color = &color_;
        ghost_pass_.depth = &depth_;
        ghost_pass_.clear_color = ghost_pass_.clear_depth = false;
        gs.add_model(ghost_pass_);
        copy(color_, ghost_under_, 1, 128.0f * 128.0f / 255.0f * 0.5f);
    }
}

void RaceCourse::unload(Renderer& r) {
    cones_.unload(r);
    r.release_buffer(vb_);
    r.release_buffer(ib_);
    for (GpuTexture& t : pics_) r.release_texture(t);
    pics_.clear();
    for (GpuTexture& t : road_pics_) r.release_texture(t);
    road_pics_.clear();
    road_draws_.clear();
    all_draws_.clear();
    env_all_draws_.clear();
    boxes_.clear();
    sections_.clear();
    hides_.clear();
    banners_.clear();
    banner_draws_.clear();
    banner_rest_.clear();
    r.release_buffer(banner_vb_);
    r.release_buffer(banner_ib_);
    arrow_draws_.clear();
    gate_arrow_on_ = false;
    r.release_buffer(arrow_vb_);
    r.release_buffer(arrow_ib_);
    sun_ = SunGlow{};
    r.release_texture(headlight_tex_);
    r.release_texture(color_);
    r.release_texture(mirror_color_);
    r.release_texture(lens_);
    for (GpuTexture& t : sun_tex_) r.release_texture(t);
    r.release_texture(mirror_depth_);
    mirror_all_draws_.clear();
    mirror_pass_ = ModelPass{};
    r.release_texture(depth_);
    pass_ = ModelPass{};
    car_pass_ = ModelPass{};
    ghost_pass_ = ModelPass{};
    r.release_texture(ghost_under_);
    env_pass_ = ModelPass{};
    road_mirror_ = false;
    road_pass_ = ModelPass{};
    r.release_texture(env_color_);
    r.release_texture(road_color_);
    r.release_texture(road_depth_);
    r.release_texture(env_depth_);
    r.release_texture(smoke_tex_);
    r.release_texture(dirt_tex_);
    for (GpuTexture& t : stir_tex_) r.release_texture(t);
    r.release_texture(spray_tex_);
    for (GpuTexture& t : mud_tex_) r.release_texture(t);
    for (GpuTexture& t : flame_tex_) r.release_texture(t);
    r.release_texture(skid_tex_);
    r.release_buffer(smoke_vb_);
    r.release_buffer(smoke_ib_);
    r.release_texture(petal_tex_);
    r.release_buffer(petal_vb_);
    r.release_buffer(petal_ib_);
    for (GpuTexture& t : air_tex_) r.release_texture(t);
    r.release_buffer(air_vb_);
    r.release_buffer(air_ib_);
    r.release_texture(weather_tex_);
    r.release_texture(mist_tex_);
    r.release_texture(mist_target_);
    r.release_texture(mist_sum_);
    mist_verts_.clear();
    r.release_buffer(weather_vb_);
    r.release_buffer(weather_ib_);
    r.release_buffer(screen_vb_);
    r.release_buffer(screen_ib_);
    r.release_buffer(street_vb_);
    r.release_buffer(street_ib_);
    r.release_buffer(spectator_vb_);
    r.release_buffer(spectator_ib_);
    spectators_.clear();
    r.release_buffer(skid_vb_);
    r.release_buffer(skid_ib_);
    car_built_ = false;
    has_last_view_ = false;
    loaded_ = false;
}

}  // namespace race
