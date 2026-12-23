#include "audio/car_sound.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

#include "formats/car_db.h"

namespace {

constexpr int kPortRoad = 1;
constexpr int kPortCar = 3;
constexpr int kPortBlowOff = 5;
constexpr int kPortDirt = 6;
constexpr int kPortEngine = 7;
constexpr int kDefaultKey = 60;

// Every cue has a second entry for the view from the seat (FUN_001CB5E0): another port, or another program or key of the same bank.
struct Cue {
    int port, prog, key;
};
Cue place(bool seat, int port, int prog, int key) {
    if (!seat) return {port, prog, key};
    switch (port) {
        case kPortRoad: return {2, prog, key};
        case kPortCar: return {4, prog, key};
        case kPortEngine: return {9, prog, key};
        case kPortDirt: return {port, prog + 1, key};
        case kPortBlowOff: return {port, prog, key + 1};
        default: return {port, prog, key};
    }
}

constexpr size_t kLayerEntryBytes = 0x84u;
constexpr size_t kLayerTableBytes = 4u + 6u * kLayerEntryBytes;
constexpr uint32_t kCurveTableAddr = 0x3BE280u;
constexpr uint32_t kDirtTableAddr = 0x3BE2B8u;
constexpr uint32_t kDirtSeatTableAddr = 0x3BE5E8u;   // four layers in place of one
constexpr uint32_t kRoadCurveAddr = 0x3D5520u;

uint32_t read_u32(const uint8_t* p) {
    uint32_t v = 0u;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

int32_t read_s32(const uint8_t* p) {
    int32_t v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

int16_t read_s16(const uint8_t* p) {
    int16_t v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

float read_f32(const uint8_t* p) {
    float v = 0.0f;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

float dot3(const float a[3], const float b[3]) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

void cross3(const float a[3], const float b[3], float out[3]) {
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

float len3(const float v[3]) {
    return std::sqrt(dot3(v, v));
}

void norm3(const float v[3], float out[3]) {
    const float l = len3(v);
    if (l > 0.0f) {
        const float inv = 1.0f / l;
        out[0] = v[0] * inv;
        out[1] = v[1] * inv;
        out[2] = v[2] * inv;
    } else {
        out[0] = 0.0f;
        out[1] = 0.0f;
        out[2] = 0.0f;
    }
}

// n * f cut toward zero from the exact product. The game's float unit cuts, so 80 * 0.9f is 71 there; a rounded float product gives 72.
int cut(int n, float f) {
    return static_cast<int>(static_cast<double>(n) * static_cast<double>(f));
}

template <typename PointT>
float eval_curve(const std::vector<PointT>& pts, float x) {
    if (pts.empty()) return 0.0f;
    if (x <= pts.front().x) return pts.front().y;
    if (x >= pts.back().x) return pts.back().y;
    for (size_t i = 1; i < pts.size(); ++i) {
        if (x < pts[i].x) {
            const float dx = pts[i].x - pts[i - 1].x;
            if (dx == 0.0f) return pts[i - 1].y;
            const float t = (x - pts[i - 1].x) / dx;
            return pts[i - 1].y + (pts[i].y - pts[i - 1].y) * t;
        }
    }
    return pts.back().y;
}

}  // namespace

namespace audio {

bool CarSound::read_table(const IFileSource& game, uint32_t va, LayerTable& out, std::string& err) {
    std::array<uint8_t, kLayerTableBytes> buf{};
    if (!cardb::elf_read(game, va, buf.data(), buf.size(), err)) return false;

    out.master = static_cast<int>(read_u32(buf.data()));
    out.layers.clear();
    for (int i = 0; i < kLayers; ++i) {
        const uint8_t* entry = buf.data() + 4u + static_cast<size_t>(i) * kLayerEntryBytes;
        const int32_t key = read_s32(entry);
        if (key < 0) break;

        Layer layer;
        layer.key = static_cast<int>(key);
        for (size_t j = 0; j < 8u; ++j) {
            const uint8_t* p = entry + 4u + j * 8u;
            const float px = read_f32(p);
            if (px <= -1.0f) break;
            layer.volume.push_back({px, read_f32(p + 4u)});
        }
        for (size_t j = 0; j < 8u; ++j) {
            const uint8_t* p = entry + 0x44u + j * 8u;
            const float px = read_f32(p);
            if (px <= -1.0f) break;
            layer.bend.push_back({px, read_f32(p + 4u)});
        }
        out.layers.push_back(std::move(layer));
    }
    return true;
}

bool CarSound::load(const IFileSource& game, const BuildToc& toc, const CarSoundSetup& setup, std::string& err) {
    std::vector<uint8_t> db;
    if (!toc.read_entry(game, cardb::kCarDbToc, db, err)) return false;

    const size_t rec_off = static_cast<size_t>(setup.car_id) * cardb::kCarDbRecBytes;
    if (rec_off > db.size() || db.size() - rec_off < cardb::kCarDbRecBytes) {
        err = "car sound: car id out of range";
        return false;
    }

    const uint8_t* rec = db.data() + rec_off;
    const uint32_t displacement = read_u32(rec + 0x288u);
    const uint8_t eng_type = rec[0x2C4u];
    const uint32_t kind = read_u32(rec + 0x2E0u);
    blow_off_level_ = read_f32(rec + 0x3C8u);

    int eng_class = 0;
    if (displacement > 1499u || displacement == 0u || eng_type == 7u) {
        switch (eng_type) {
            case 0u:
            case 1u:
                eng_class = 3;
                break;
            case 2u:
                eng_class = 4;
                break;
            case 3u:
            case 4u:
                eng_class = 1;
                break;
            case 5u:
            case 6u:
                eng_class = 5;
                break;
            case 7u:
                eng_class = 2;
                break;
            default:
                eng_class = 0;
                break;
        }
    }

    int variant = 4;
    if (kind != 2u) {
        const float v = static_cast<float>(setup.part_levels[0] + setup.part_levels[1] + setup.part_levels[2]) / 3.0f + 0.05f;
        if (v < 1.0f) {
            variant = 0;
        } else if (v < 2.6f) {
            variant = 1;
        } else if (v < 4.1f) {
            variant = 2;
        } else if (v < 5.0f) {
            variant = 3;
        } else {
            variant = 4;
        }
    }

    const size_t n = static_cast<size_t>(eng_class * 5 + variant);
    size_t road_hdr = 0xB3Fu;
    size_t road_body = 0xB86u;
    if (setup.weather == 1 || setup.weather == 4) {
        road_hdr = 0xB40u;
        road_body = 0xB87u;
        road_bend_hi_ = 0x75A;
        road_bend_lo_ = 0x75A;
    } else if (setup.weather == 2 || setup.weather == 5) {
        road_hdr = 0xB41u;
        road_body = 0xB88u;
        road_bend_hi_ = 0x75A;
        road_bend_lo_ = 0x75A;
    } else {
        road_bend_hi_ = 0x1FFF;
        road_bend_lo_ = -0x2000;
    }

    // The banks of the seat: engines after the 30 of the other views, the rest right before those.
    if (!engine_seat_bank_.load(game, toc, 0xB61u + n, 0xBA8u + n, err)) return false;
    if (!car_seat_bank_.load(game, toc, 0xB3Au, 0xB81u, err)) return false;
    if (!road_seat_bank_.load(game, toc, road_hdr - 3u, road_body - 3u, err)) return false;
    outside_only_ = setup.outside_only;
    if (!engine_bank_.load(game, toc, 0xB43u + n, 0xB8Au + n, err)) return false;
    if (!car_bank_.load(game, toc, 0xB3Bu, 0xB82u, err)) return false;
    if (!blow_bank_.load(game, toc, 0xB42u, 0xB89u, err)) return false;
    if (!dirt_bank_.load(game, toc, 0xB39u, 0xB80u, err)) return false;
    if (!road_bank_.load(game, toc, road_hdr, road_body, err)) return false;

    uint8_t ptr_buf[4] = {};
    if (!cardb::elf_read(game, kCurveTableAddr + 8u * static_cast<uint32_t>(eng_class), ptr_buf, sizeof(ptr_buf), err)) {
        return false;
    }
    const uint32_t p1 = read_u32(ptr_buf);
    if (p1 == 0u) {
        err = "car sound: null engine curve table pointer";
        return false;
    }
    if (!cardb::elf_read(game, p1 + 4u * static_cast<uint32_t>(variant), ptr_buf, sizeof(ptr_buf), err)) {
        return false;
    }
    const uint32_t curve = read_u32(ptr_buf);
    if (curve == 0u) {
        err = "car sound: null engine curve pointer";
        return false;
    }

    if (!read_table(game, curve + 0x10u, load_table_, err)) return false;
    if (!read_table(game, curve + 0x32Cu, base_table_, err)) return false;
    if (!read_table(game, kDirtTableAddr, dirt_table_, err)) return false;
    if (!read_table(game, kDirtSeatTableAddr, dirt_seat_table_, err)) return false;

    std::array<uint8_t, 16u * 8u> rc_buf{};
    if (!cardb::elf_read(game, kRoadCurveAddr, rc_buf.data(), rc_buf.size(), err)) return false;
    road_curve_.clear();
    for (size_t i = 0; i < 16u; ++i) {
        const uint8_t* p = rc_buf.data() + i * 8u;
        const float kmh = read_f32(p);
        if (kmh < 0.0f) break;
        road_curve_.push_back({kmh, static_cast<float>(read_s16(p + 4u))});
    }
    return true;
}

void CarSound::attach(Synth& synth) {
    s_ = State{};
    synth.set_bank(kPortRoad, &road_bank_);
    synth.set_bank(kPortCar, &car_bank_);
    synth.set_bank(kPortBlowOff, &blow_bank_);
    synth.set_bank(kPortDirt, &dirt_bank_);
    synth.set_bank(kPortEngine, &engine_bank_);
    synth.set_bank(2, &road_seat_bank_);
    synth.set_bank(4, &car_seat_bank_);
    synth.set_bank(9, &engine_seat_bank_);
}

void CarSound::detach(Synth& synth) {
    synth.set_bank(kPortRoad, nullptr);
    synth.set_bank(kPortCar, nullptr);
    synth.set_bank(kPortBlowOff, nullptr);
    synth.set_bank(kPortDirt, nullptr);
    synth.set_bank(kPortEngine, nullptr);
    for (int port : {2, 4, 9}) synth.set_bank(port, nullptr);
}

// All sounds of the car end and start again from the other entries (FUN_001DD760, FUN_001CBBB0).
void CarSound::change_view(Synth& s, bool seat) {
    for (int port : {kPortRoad, 2, kPortCar, 4, kPortBlowOff, kPortDirt, kPortEngine, 9}) s.all_off(port);
    State n;
    n.throttle = s_.throttle;
    n.first = s_.first;
    n.boost_prev = s_.boost_prev;
    n.air_frames = s_.air_frames;
    s_ = n;
    seat_ = seat;
}

void CarSound::listen(const float pos[3], const Listener& cam) {
    const float to_car[3] = {pos[0] - cam.eye[0], pos[1] - cam.eye[1], pos[2] - cam.eye[2]};
    const float to_eye[3] = {-to_car[0], -to_car[1], -to_car[2]};
    const float look[3] = {cam.target[0] - cam.eye[0], cam.target[1] - cam.eye[1], cam.target[2] - cam.eye[2]};

    const float d = len3(to_eye);
    float a = std::clamp(1.0f - (d - 4.0f) / 128.0f, 0.0f, 1.0f);
    a = a * a;

    float dir_car[3] = {};
    float dir_eye[3] = {};
    float dir_look[3] = {};
    norm3(to_car, dir_car);
    norm3(to_eye, dir_eye);
    norm3(look, dir_look);

    if (dot3(dir_car, dir_look) < 0.0f) {
        a = a * a;
    }
    s_.heard.volume = static_cast<int>(a * 127.0f);

    float cross[3] = {};
    cross3(dir_car, dir_look, cross);
    const float q = dot3(cam.up, cross);
    s_.heard.pan = std::clamp(static_cast<int>(q * 64.0f + 64.0f), 0, 127) - 64;

    if (!s_.have_cam) {
        s_.heard.doppler = 0;
        s_.have_cam = true;
    } else {
        const float vpos[3] = {
            (pos[0] - s_.prev_pos[0]) * 60.0f,
            (pos[1] - s_.prev_pos[1]) * 60.0f,
            (pos[2] - s_.prev_pos[2]) * 60.0f,
        };
        const float veye[3] = {
            (cam.eye[0] - s_.prev_eye[0]) * 60.0f,
            (cam.eye[1] - s_.prev_eye[1]) * 60.0f,
            (cam.eye[2] - s_.prev_eye[2]) * 60.0f,
        };
        if (len3(vpos) > 150.0f || len3(veye) > 150.0f) {
            s_.heard.doppler = 0;
        } else {
            const float vs = dot3(vpos, dir_eye);
            const float vc = dot3(veye, dir_car);
            const float r = (170.0f + vc) / (170.0f - vs);
            s_.heard.doppler = std::clamp(static_cast<int>(r * 8192.0f - 8192.0f), -0x2000, 0x1FFF);
        }
    }

    for (int i = 0; i < 3; ++i) {
        s_.prev_eye[i] = cam.eye[i];
        s_.prev_pos[i] = pos[i];
    }
}

void CarSound::start(Synth& s, int port, int ch, int prog, int key) {
    const Cue c = place(seat_, port, prog, key);
    s.program(c.port, ch, c.prog);
    s.note_on(c.port, ch, c.key, 0x7F * s_.heard.volume / 127, static_cast<uint8_t>(c.prog));   // the distance counts here and again in set()
}

void CarSound::stop(Synth& s, int port, int ch, int prog, int key) {
    const Cue c = place(seat_, port, prog, key);
    s.note_off(c.port, ch, c.key, static_cast<uint8_t>(c.prog));
}

void CarSound::set(Synth& s, int port, int ch, int prog, int key, int velocity, int bend, bool doppler) {
    const Cue c = place(seat_, port, prog, key);
    const uint8_t id = static_cast<uint8_t>(c.prog);
    const int vel = std::min(127, (velocity * s_.heard.volume) / 127);
    const int pan = std::clamp(0x40 + s_.heard.pan, 0, 127);
    const int b = std::clamp(bend + (doppler ? s_.heard.doppler : 0), 0, 0x3FFF);
    s.voice_expression(c.port, ch, c.key, id, vel);
    s.voice_pan(c.port, ch, c.key, id, pan);
    s.voice_bend(c.port, ch, c.key, id, b);
}

void CarSound::play_layers(Synth& s, const LayerTable& t, LayerPlayer& p, int port, int ch, int prog,
                           float x, float gain, float scale, bool doppler) {
    const float xc = std::min(x, 8000.0f);
    bool any = false;
    for (size_t i = 0; i < t.layers.size() && i < static_cast<size_t>(kLayers); ++i) {
        const Layer& layer = t.layers[i];
        const int v = static_cast<int>(eval_curve(layer.volume, xc) * 127.0f);
        const int vel = cut(v, scale);
        const int bend_raw = static_cast<int>(eval_curve(layer.bend, xc));
        const int bend = static_cast<int>(static_cast<float>(bend_raw - 0x2000) * 0.75f) + 0x2000;
        if (v != 0) {
            any = true;
            if (p.on[i] == 0) {
                start(s, port, ch, prog, layer.key);
            }
            set(s, port, ch, prog, layer.key, vel, bend, doppler);
        } else if (p.on[i] != 0) {
            stop(s, port, ch, prog, layer.key);
        }
        p.on[i] = v;
    }
    if (any) {
        const int master = static_cast<int>(std::min(127.0f, static_cast<float>(t.master) * gain));
        s.control(place(seat_, port, prog, 0).port, ch, 7, std::min(127, (master * s_.heard.volume) / 127));
    }
}

void CarSound::engine(Synth& s, const game::CarPhysicsState& st, const game::CarSpec& spec) {
    const float x = (spec.redline_rpm > 0.0f) ? (st.rpm * 8000.0f / spec.redline_rpm) : 0.0f;
    float target = 0.0f;
    if (!(st.rev_cut || (st.shift_timer > 0.0f && st.old_gear != 0))) {
        target = (st.gear == -1) ? st.rev_throttle : st.throttle;
    }
    if (s_.first) {
        s_.throttle = target;
        s_.first = false;
    } else {
        s_.throttle += (target - s_.throttle) * 0.25f;
    }

    play_layers(s, base_table_, s_.base, kPortEngine, 1, 1, x, 1.0f, 0.55f, true);
    const float load_gain = (x / 8000.0f) * (s_.throttle * 0.7f + 0.3f);
    play_layers(s, load_table_, s_.load, kPortEngine, 0, 0, x, load_gain, 0.55f, true);
}

void CarSound::turbo(Synth& s, const game::CarPhysicsState& st, const game::CarSpec& spec) {
    if (!spec.turbo) return;

    constexpr int kCh = 5;
    constexpr int kProg = 10;
    const float b = st.boost_bar;
    const float prev = s_.boost_prev;

    if (s_.turbo_hold > 0) {
        --s_.turbo_hold;
    } else if (!s_.turbo_on && b > 1.0f && b > prev) {
        start(s, kPortCar, kCh, kProg, kDefaultKey);
        s_.turbo_hold = 32;
        s_.turbo_on = true;
    } else if (b < 1.2f) {
        if (s_.turbo_on) {
            stop(s, kPortCar, kCh, kProg, kDefaultKey);
            s_.turbo_on = false;
        }
    }

    if (!s_.turbo_on) {
        s_.turbo_bend = std::max(0, s_.turbo_bend - 127);
    } else {
        const float db = b - prev;
        if (s_.turbo_bend < 0x1FFF && db >= 0.0f) {
            s_.turbo_bend = std::min(0x1FFF, static_cast<int>(static_cast<float>(s_.turbo_bend) + db * 16.0f + 32.0f));
        }
        set(s, kPortCar, kCh, kProg, kDefaultKey, 13, s_.turbo_bend + 0x2000, true);
    }

    s_.boost_prev = b;
}

void CarSound::road(Synth& s, const game::CarPhysicsState& st) {
    const LayerTable& dirt = seat_ ? dirt_seat_table_ : dirt_table_;
    int n8 = 0;
    float sum = 0.0f;
    for (int i = 0; i < 4; ++i) {
        if (st.wheel_load[i] > 0.0f && st.wheel_kind[i] == 8u) {
            ++n8;
            sum += std::fabs(st.wheel_omega[i]);
        }
    }

    bool dirt_sounding = false;
    for (int on : s_.dirt.on) {
        if (on != 0) {
            dirt_sounding = true;
            break;
        }
    }

    if (n8 > 0) {
        s_.dirt_hold = 0;
    } else if (dirt_sounding && s_.dirt_hold < 8) {
        ++s_.dirt_hold;
        n8 = 1;
        sum = 0.0f;
        for (int i = 0; i < 4; ++i) sum += std::fabs(st.wheel_omega[i]) * 0.25f;
    }

    if (n8 == 0) {
        for (size_t i = 0; i < dirt.layers.size() && i < static_cast<size_t>(kLayers); ++i) {
            if (s_.dirt.on[i] != 0) {
                stop(s, kPortDirt, 3, 0, dirt.layers[i].key);
                s_.dirt.on[i] = 0;
            }
        }
        s_.dirt_smooth = 0.0f;

        const int v = std::min(127, static_cast<int>(eval_curve(road_curve_, st.speed_ms * 3.6f)));
        if (v != 0) {
            if (!s_.road_on) {
                start(s, kPortRoad, 3, 1, kDefaultKey);
                s_.road_on = true;
            }
            const int vel = cut(v, 0.9f);
            const int bend = road_bend_lo_ + (v * (road_bend_hi_ - road_bend_lo_)) / 127 + 0x2000;
            set(s, kPortRoad, 3, 1, kDefaultKey, vel, bend, false);
        } else if (s_.road_on) {
            stop(s, kPortRoad, 3, 1, kDefaultKey);
            s_.road_on = false;
        }
    } else {
        if (s_.road_on) {
            stop(s, kPortRoad, 3, 1, kDefaultKey);
            s_.road_on = false;
        }
        const float m = std::max(static_cast<float>(n8) / 4.0f, 0.3f);
        s_.dirt_smooth += (m - s_.dirt_smooth) * 0.5f;
        play_layers(s, dirt, s_.dirt, kPortDirt, 3, 0, sum / static_cast<float>(n8), s_.dirt_smooth, 1.0f, false);
    }
}

void CarSound::bumps(Synth& s, const game::CarPhysicsState& st) {
    const float kmh = st.speed_ms * 3.6f;
    int i = 0;
    for (int axle = 0; axle < 2; ++axle) {
        bool hit = (st.wheel_kind[i] == 4u);
        ++i;
        if (!hit) {
            hit = (st.wheel_kind[i] == 4u);
            ++i;
        }
        if (hit && !s_.bump[axle]) {
            const int prog = (axle == 0) ? 8 : 9;
            const int raw = static_cast<int>(std::min(127.0f, kmh * 127.0f / 128.0f));
            const int vel = cut(raw, 0.9f);
            start(s, kPortCar, 0, prog, kDefaultKey);
            set(s, kPortCar, 0, prog, kDefaultKey, vel, 0x2000, true);
        }
        s_.bump[axle] = hit;
    }
}

void CarSound::tyres(Synth& s, const game::CarPhysicsState& st) {
    int n8 = 0;
    int na = 0;
    float maxslip = 0.0f;
    float best_slip = 8.333f;
    float q = 0.0f;

    for (int i = 0; i < 4; ++i) {
        const float slip = st.wheel_slip_speed[i];
        if (slip > best_slip) {
            best_slip = slip;
            q = st.wheel_slip_x[i];
        }
        if (st.wheel_load[i] > 0.0f) {
            if (st.wheel_kind[i] == 8u) {
                ++n8;
            } else {
                ++na;
            }
            if (slip > maxslip) {
                maxslip = slip;
            }
        }
    }

    const bool want[3] = {
        na > 0 && maxslip > 6.111f,
        na > 0 && q > 0.5f,
        n8 > 0 && std::fabs(q) > 0.1f,
    };
    const bool any_want = want[0] || want[1] || want[2];

    if (any_want) {
        s_.skid_level = (q == 0.0f) ? 95 : 127;
        int target = 0;
        if (s_.skid_count < 15) {
            target = 0x1FFF - 30 * s_.skid_count;
        } else {
            target = (q > 0.5f) ? static_cast<int>(q * 8191.0f) : -static_cast<int>(q * 8191.0f);
        }
        target = std::clamp(target, -0x2000, 0x1FFF);
        ++s_.skid_count;
        s_.skid_bend += (target - s_.skid_bend) / 3;
    } else if (!s_.skid[0].on && !s_.skid[1].on && !s_.skid[2].on) {
        s_.skid_count = 0;
        s_.skid_level = 0;
        s_.skid_bend = 0;
    }

    struct SkidVoice {
        int port;
        int ch;
        int prog;
        int key;
        float gain;
        bool surface_present;
    };
    const SkidVoice voices[3] = {
        {kPortRoad, 1, 0, 60, (na > 0) ? (0.425f + 0.425f * static_cast<float>(na) / 4.0f) : 0.0f, na > 0},
        {kPortRoad, 2, 0, 61, (na > 0) ? (0.275f + 0.275f * static_cast<float>(na) / 4.0f) : 0.0f, na > 0},
        {kPortDirt, 1, 2, 60, (n8 > 0) ? (1.0f + static_cast<float>(n8) / 4.0f) : 0.0f, n8 > 0},
    };

    for (int i = 0; i < 3; ++i) {
        const SkidVoice& vc = voices[i];
        State::Skid& sk = s_.skid[i];
        const int raw_vel = static_cast<int>(static_cast<float>(s_.skid_level) * vc.gain);   // above 127 off the road: set() limits it
        const int vel = cut(raw_vel, 0.9f);

        if (!vc.surface_present) {
            if (sk.on) {
                stop(s, vc.port, vc.ch, vc.prog, vc.key);
                sk.on = false;
            }
        } else if (want[i]) {
            if (!sk.on) {
                start(s, vc.port, vc.ch, vc.prog, vc.key);
                sk.on = true;
                sk.frames = 0;
            }
            ++sk.frames;
            sk.off = 0;
            set(s, vc.port, vc.ch, vc.prog, vc.key, vel, s_.skid_bend + 0x2000, true);
        } else if (sk.on) {
            if (sk.off == 0) {
                sk.release = std::clamp((sk.frames * 10) / 60, 10, 25);
            }
            if (sk.off < sk.release) {
                const int target_bend = std::min(sk.off << 7, 0x3FFF);
                const int bend = s_.skid_bend + (target_bend - s_.skid_bend) / 2 + 0x2000;
                set(s, vc.port, vc.ch, vc.prog, vc.key, vel, bend, true);
                ++sk.off;
            } else {
                stop(s, vc.port, vc.ch, vc.prog, vc.key);
                sk.on = false;
            }
        }
    }
}

void CarSound::hits(Synth& s, const game::CarPhysicsState& st) {
    bool any_contact = false;
    for (int i = 0; i < 4; ++i) {
        if (st.wheel_load[i] > 0.0f) {
            any_contact = true;
            break;
        }
    }

    int landed = 0;
    if (!any_contact) {
        ++s_.air_frames;
    } else {
        landed = (s_.air_frames >= 10) ? s_.air_frames : 0;
        s_.air_frames = 0;
    }

    if (s_.hit_wait > 0) {
        --s_.hit_wait;
        return;
    }

    const int count = std::clamp(st.wall_hit_count, 0, 4);
    const float kmh = st.speed_ms * 3.6f;
    float max_imp = 0.0f;
    for (int k = 0; k < count; ++k) {
        if (st.wall_hits[k].impulse > max_imp) {
            max_imp = st.wall_hits[k].impulse;
        }
    }

    const float imp = max_imp * kmh / 120.0f;
    const int base = static_cast<int>(std::min(1.0f, imp / 4500.0f) * 95.0f + 32.0f);
    const int vel = cut(base, 0.9f);

    if (count > 0 && imp > 10.0f) {
        if (!s_.scrape_on) {
            start(s, kPortCar, 4, 7, kDefaultKey);
            s_.scrape_on = true;
        }
        set(s, kPortCar, 4, 7, kDefaultKey, vel, 0x2000, true);
        s_.hit_wait = 4;
        s_.scrape_off = 0;

        if (imp > 500.0f) {
            const int k = static_cast<int>(std::min(2.0f, imp / 3000.0f));
            start(s, kPortCar, 0, 3 + k, kDefaultKey);
            set(s, kPortCar, 0, 3 + k, kDefaultKey, vel, 0x2000, true);
            s_.hit_wait = (k + 1) * 8;
        }
    } else if (s_.scrape_on && ++s_.scrape_off > 2) {
        stop(s, kPortCar, 4, 7, kDefaultKey);
        s_.scrape_on = false;
    }

    if (landed > 0) {
        const int land_raw = static_cast<int>(std::min(1.0f, static_cast<float>(landed) / 60.0f) * 127.0f);
        const int land_vel = cut(land_raw, 0.9f);
        start(s, kPortCar, 0, 6, kDefaultKey);
        set(s, kPortCar, 0, 6, kDefaultKey, land_vel, 0x2000, true);
    }
}

void CarSound::blow_off(Synth& s, const game::CarPhysicsState& st, const game::CarSpec& spec) {
    if (!spec.turbo || spec.turbo_alt || st.gear == 0) return;

    float thr = (st.gear == -1) ? st.rev_throttle : st.throttle;
    if (st.gear > 1 && st.shift_timer != 0.0f) {
        thr = 0.0f;
    }

    const float base = (spec.idle_frac != 0.0f) ? (spec.boost_time_inv * (st.rpm_frac / spec.idle_frac)) : 0.0f;
    bool blow = (spec.boost_max * blow_off_level_) < ((base - 1.0f) * (1.0f - thr) * 1.6f);
    if (st.gear < st.old_gear && st.throttle == 0.0f) {
        blow = false;
    }

    if (blow) {
        if (s_.blow_hold == 0) {
            stop(s, kPortBlowOff, 0, 0, kDefaultKey);
            start(s, kPortBlowOff, 0, 0, kDefaultKey);
            set(s, kPortBlowOff, 0, 0, kDefaultKey, 114, 0x2000, true);
        }
        s_.blow_hold = 32;
    } else if (s_.blow_hold > 0) {
        --s_.blow_hold;
    }
}

void CarSound::flame(Synth& s, const game::CarPhysicsState& st) {
    if (st.flame_scale > 0.0f) {
        const int raw = std::min(127, static_cast<int>(st.flame_scale * 31.75f + 95.25f));
        const int vel = cut(raw, 0.9f);
        start(s, kPortCar, 0, 2, kDefaultKey);
        set(s, kPortCar, 0, 2, kDefaultKey, vel, 0x2000, true);
    }
}

void CarSound::step(Synth& synth, const game::CarPhysicsState& st, const game::CarSpec& spec, const Listener& cam) {
    const float pos[3] = {
        static_cast<float>(st.pos[0]),
        static_cast<float>(st.pos[1]),
        static_cast<float>(st.pos[2]),
    };
    if (const bool seat = cam.seat && !outside_only_; seat != seat_) change_view(synth, seat);
    listen(pos, cam);
    engine(synth, st, spec);
    turbo(synth, st, spec);
    road(synth, st);
    bumps(synth, st);
    tyres(synth, st);
    hits(synth, st);
    blow_off(synth, st, spec);
    flame(synth, st);
}

}  // namespace audio
