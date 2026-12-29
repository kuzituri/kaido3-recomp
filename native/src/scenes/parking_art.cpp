#include "scenes/parking_art.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "formats/car_db.h"
#include "formats/toc.h"
#include "platform/log.h"
#include "scenes/car_pages_art.h"
#include "scenes/info_text.h"
#include "scenes/parts_art.h"
#include "scenes/parts_state.h"
#include "scenes/test_run_art.h"

namespace garage {
namespace {

// Packages for GO PASS (0x0B) and Parking Area (0x09) (go_pass.md 1-2, parking.md 2-3, 5).
constexpr uint32_t kTocHeader = 19301;
constexpr uint32_t kTocHelp = 19241;
constexpr uint32_t kTocNotice = 19306;
constexpr uint32_t kTocPopup = 19307;
constexpr uint32_t kTocGpNames = 19386;     // a8
constexpr uint32_t kTocGpFrame = 19387;     // a9
constexpr uint32_t kTocGpMap = 19388;       // aa
constexpr uint32_t kTocGpMenu = 19389;      // ab
constexpr uint32_t kTocGpCatType = 19436;   // ac: CATEGORY RACE type list
constexpr uint32_t kTocGpPractice = 19537;  // 13b: TA ATTACK / CA ATTACK sub-menu
constexpr uint32_t kTocGpTyreSide = 19670;  // TIRE EXCHANGE side menu
constexpr uint32_t kTocGpTyreBg = 19671;    // TIRE EXCHANGE list background
constexpr uint32_t kTocGpTyreBar = 19672;   // TIRE EXCHANGE fitted tyres bar

constexpr uint32_t kTocPkFrame = 19543;     // 12b
constexpr uint32_t kTocPkMap = 19524;       // 12c
constexpr uint32_t kTocPkCourse = 19525;    // 12d
constexpr uint32_t kTocPkCard = 19526;      // 12e
constexpr uint32_t kTocPkAreaBar = 19527;   // 12f
constexpr uint32_t kTocPkSponsor = 19528;   // 130
constexpr uint32_t kTocPkTeam = 19530;      // 132
constexpr uint32_t kTocPkEmblem = 19531;    // 133
constexpr uint32_t kTocPkSub = 19532;       // 134
constexpr uint32_t kTocPkMark = 19536;      // 139
constexpr uint32_t kTocPkTalk = 19445;      // ad

constexpr uint32_t kLoadList[] = {
    19386, 19387, 19388, 19389, 19436, 19537, 19670, 19671, 19672, 19580,
    19543, 19524, 19525, 19526, 19527, 19528, 19529, 19533, 19530, 19531, 19532, 19536, 19445,
    19306, 19307,
};

// Sequences (parking.md 2, 3, 5).
constexpr int kSeqBlink = 0;
constexpr int kSeqArrows = 0x2B;
constexpr int kSeqGpNamesIn = 0x90, kSeqGpNamesRight = 0x92, kSeqGpNamesLeft = 0x93;
constexpr int kSeqGpFrameIn = 0x94, kSeqGpFrameLoop = 0x95;
constexpr int kSeqGpMapIn = 0x96, kSeqGpMapMark = 0x98;
constexpr int kSeqGpMenuIn = 0x99, kSeqGpMenuOut = 0x9B;
constexpr int kSeqGpCatTypeIn = 0x103, kSeqGpCatTypeOut = 0x104;
constexpr int kSeqGpPracticeIn = 0x1D1, kSeqGpPracticeOut = 0x1D2;
constexpr int kSeqGpTyreSideIn = 0x2FE, kSeqGpTyreSideOut = 0x2FF;
constexpr int kPropY = 3;
constexpr double kGpTitleLift = -16.0;
constexpr int kSeqGpTitleUp = 0x303, kSeqGpTitleDown = 0x304;   // the title and its label make room for the three rows
constexpr int kSeqGpTyreBgIn = 0x300, kSeqGpTyreBgLoop = 0x301;
constexpr int kSeqGpTyreBarIn = 0x302;
constexpr int kSeqSpareRowsIn = 0x20C;
constexpr int kSeqNoticeIn = 0x8;
constexpr uint32_t kNoticeText = 17;

constexpr uint32_t kMsgTwo = 0x35F, kMsgTa = 0x3A3, kMsgCa = 0x369, kMsgAttack = 0x361;   // TA / CA ATTACK (19537)

constexpr int kSeqPkFrameIn = 0x1B3, kSeqPkFrameLoop = 0x1B4;
constexpr int kSeqPkMapIn = 0x1B5, kSeqPkAreaBlink = 0x1B6;
constexpr int kSeqPkCourseIn = 0x1B7;
constexpr double kCardX0 = 320.0, kCardX1 = 624.0;   // the cards slide inside the place of the card
constexpr int kSeqPkCardIn = 0x1B8, kSeqPkCardRight = 0x1B9, kSeqPkCardLeft = 0x1BA;
constexpr int kSeqPkTeamIn = 0x1BF;
constexpr int kSeqPkMarkIn = 0x1C1;
constexpr int kSeqPkSubIn = 0x1C3, kSeqPkSubOut = 0x1C4;
constexpr uint32_t kTocPkData = 19529, kTocPkProfile = 19533;
constexpr int kSeqPkDataIn = 0x1BD, kSeqPkDataOut = 0x1BE, kSeqPkProfileIn = 0x1C5, kSeqPkProfileOut = 0x1C6;
constexpr int kSeqPkTalkIn = 0x12F, kSeqPkTalkOut = 0x130;
constexpr int kSeqPopupOpen = 0xA, kSeqPopupClose = 0xB;

constexpr int kPropX = 2, kPropAlpha = 15, kPropBank = 23;
constexpr double kDisabledAlpha = 0.3;
constexpr int kHelpFont = 1, kLabelFont = 2;
constexpr float kNear = 0.5f;
constexpr uint32_t kTocBeam = 2867, kEnvBlocks = 64;   // beam of the headlights; more than a pack has pictures
constexpr int kHelpX = 24, kHelpY = 393;
constexpr float kPiF = 3.14159265358979323846f;

uint32_t le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}
float lef32(const uint8_t* p) {
    const uint32_t u = le32(p);
    float f = 0.0f;
    std::memcpy(&f, &u, 4);
    return f;
}

uint32_t battle_badge_frame(int kind) {
    static constexpr uint32_t kFrames[8] = {8, 4, 9, 6, 7, 10, 5, 0xB};
    return (kind >= 0 && kind < 8) ? kFrames[kind] : 8u;
}

uint32_t mark_banner_frame(int mark) {
    // parking.md 3.2: frame by mark 2..0xF.
    static constexpr uint32_t kFrames[14] = {0xD, 0, 8, 0xC, 9, 10, 0xB, 1, 5, 6, 7, 4, 3, 2};
    return (mark >= 2 && mark <= 0xF) ? kFrames[mark - 2] : 0u;
}

uint32_t pin_frame_for_mark(int mark, int wins, bool leader_beaten) {
    // parking.md 2: class-0 pin frame by rival mark byte (+0x17D).
    switch (mark) {
    case 1: return leader_beaten ? 0u : 1u;
    case 2: return wins == 0 ? 1u : 0u;
    case 3: return 5u;
    case 4: return 4u;
    case 5: return 2u;
    case 6: case 7: case 0xA: case 0xB: case 0xC: case 0xD: case 0xE: case 0xF: return 7u;
    case 8: return 3u;
    case 9: return 6u;
    default: return 0u;
    }
}

uint32_t mark_frame_for_rival(int mark) {
    // parking.md 2: marks 3, 6, 7, 9..0xF use mark frame 0x15, else default 0x14.
    if (mark == 3 || mark == 6 || mark == 7 || (mark >= 9 && mark <= 0xF)) return 0x15u;
    return 0x14u;
}


std::vector<uint32_t> ascii_codes(const std::string& s) {
    std::vector<uint32_t> out;
    out.reserve(s.size());
    for (char ch : s) {
        if (ch == ' ') out.push_back(0);
        else if (ch >= '0' && ch <= '9') out.push_back(static_cast<uint32_t>(ch - '0') + 1u);
        else if (ch >= 'A' && ch <= 'Z') out.push_back(static_cast<uint32_t>(ch - 'A') + 11u);
        else if (ch == ',') out.push_back(21u);   // cell of the atlas 19072, as in HomeArt::cp_text
        else out.push_back(static_cast<uint32_t>(ch));
    }
    return out;
}

std::string format_cp(uint32_t cp_k) {
    const uint64_t val = static_cast<uint64_t>(cp_k) * 1000u;
    std::string raw = std::to_string(val);
    std::string with_commas;
    for (size_t i = 0; i < raw.size(); ++i) {
        if (i > 0 && (raw.size() - i) % 3 == 0) with_commas.push_back(',');
        with_commas.push_back(raw[i]);
    }
    return with_commas;
}

std::vector<uint32_t> cp_codes(uint32_t cp_k) {
    std::vector<uint32_t> out = ascii_codes(format_cp(cp_k));
    out.push_back(33u);   // "CP"
    return out;
}

}  // namespace

// A message in the font and with the line breaks its box asks for, where the walker put the box.
void ParkingArt::put_text(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, const TestRunArt::Boxes& boxes, uint32_t part, uint32_t msg_id) {
    const auto it = boxes.find(part);
    if (it == boxes.end()) return;
    const home::HomeArt::Box b = kit.box(pkid, part);
    InfoText::put(kit, cx, pkid, part, it->second.first - b.x, it->second.second - b.y, InfoText::message(kit, msg_id), InfoText::font_of(kit, pkid, part));
}

void ParkingArt::draw_help(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t msg_id, bool dim_shortcuts) {
    kit.help_panel(cx, msg_id ? home::HomeArt::HelpBar::kOpen : home::HomeArt::HelpBar::kClosed);
    if (dim_shortcuts) cx.ov[{kTocHelp, 0}][kPropBank] = 1;
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    if (!msg_id) return;
    int pen = kHelpX;
    for (uint32_t code : kit.msg(msg_id)) {
        kit.emit_glyph(cx, kit.cell_texture(kHelpFont, code, 0), pen, kHelpY, 128);
        pen += code < 130 ? 11 : 22;
    }
}

void ParkingArt::draw_text_line(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid,
                    const TestRunArt::Boxes& boxes, uint32_t part, const std::vector<uint32_t>& codes,
                    int font, int tint) {
    const auto it = boxes.find(part);
    if (it == boxes.end()) return;
    home::HomeArt::Box b = kit.box(pkid, part);
    b.x = static_cast<int>(it->second.first);
    b.y = static_cast<int>(it->second.second);
    std::vector<int> advs;
    for (uint32_t c : codes) advs.push_back(kit.adv(c));
    kit.line(cx, codes, advs, b, 32, 16, 0, font, 0, tint);
}

// The rows are those of RIVAL INFORMATION (InfoArt::profile), in packages of their own.
void ParkingArt::rival_sheet(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const ParkingState& st, const saveio::SaveData& save,
                             const RivalTable& rivals, int id) const {
    constexpr int kBlue = 4, kRed = 3;
    constexpr uint32_t kMsgCar = 0x16, kMsgGrade = 0x142, kMsgWay = 0x335, kMsgTeam = 0x8F9, kMsgDashes = 0x371, kMsgProfile = 0x124E;
    const bool data = st.state == ParkingState::State::kData, closing = st.exit_at >= 0;
    const uint32_t pk = data ? kTocPkData : kTocPkProfile;
    const int64_t L = cx.L, t = std::max<int64_t>(L - (closing ? st.exit_at : st.first), 0);
    const RivalTable::Rival& r = rivals.rival(id);
    const auto& car = rivals.car(r.car);
    if (stats_id_ != id) {
        std::string err;
        stats_ = {};
        const auto record = rivals.record(id);
        if (!kit.game_ || !game::car_stats(*kit.game_, static_cast<uint32_t>(r.car), record.data(), stats_, err)) stats_ = {};
        stats_id_ = id;
    }
    const bool open = !closing && L >= st.input_from();
    kit.play_seq(cx, pk, data ? (closing ? kSeqPkDataOut : kSeqPkDataIn) : (closing ? kSeqPkProfileOut : kSeqPkProfileIn), t, false);
    if (data) {
        cx.frame_ov[{pk, 17}] = static_cast<uint32_t>(stats_.drive_icon);
        cx.frame_ov[{pk, 18}] = car.turbo != 0 ? 7u : 6u;
    } else {
        cx.frame_ov[{pk, 23}] = static_cast<uint32_t>(stats_.drive_icon + 3);
        cx.frame_ov[{pk, 22}] = car.turbo != 0 ? 10u : 9u;
        cx.ov[{pk, 51}][kPropAlpha] = open && st.text_steps >= 2 ? kit.seqs_.at(kSeqArrows).value(2, kPropAlpha, std::max<int64_t>(L - st.blink_origin, 0) % 120, 1.0) : 0.0;
        if (r.team < 0) cx.ov[{pk, 44}][kPropAlpha] = 0.0;   // GUESS: the emblem of cars and people stands for a team
        if (st.text <= 0) cx.ov[{pk, 1}][kPropAlpha] = 0.0;
        if (st.text >= st.text_steps - 1) cx.ov[{pk, 0}][kPropAlpha] = 0.0;
    }
    kit.walk(cx, pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!open) return;

    TestRunArt::Boxes boxes;
    TestRunArt::collect_boxes(kit, pk, -1, 0.0, 0.0, boxes);
    const auto narrow = [&](uint32_t part, uint32_t mid, int bank) {
        const auto it = boxes.find(part);
        if (it == boxes.end()) return;
        home::HomeArt::Box b = kit.box(pk, part);
        b.x = static_cast<int>(it->second.first);
        b.y = static_cast<int>(it->second.second);
        const std::vector<uint32_t> codes = kit.msg(mid);
        kit.line(cx, codes, std::vector<int>(codes.size(), 10), b, 24, 16, 0, 3, bank);
    };
    const auto put = [&](uint32_t part, const InfoText::Glyphs& g, double dy = 0.0) {
        const auto it = boxes.find(part);
        if (it == boxes.end()) return;
        const home::HomeArt::Box b = kit.box(pk, part);
        InfoText::put(kit, cx, pk, part, it->second.first - b.x, it->second.second - b.y + dy, g, InfoText::font_of(kit, pk, part));
    };
    const auto msg = [&](uint32_t mid, const std::vector<TextArg>& a = {}, int bank = 0) { return InfoText::message(kit, mid, a, bank); };
    const uint32_t car_id = static_cast<uint32_t>(r.car), way = kMsgWay + (r.uphill ? 1u : 0u);
    const uint32_t name = data ? 0u : 18u;
    narrow(name, car.maker, 0);
    narrow(data ? 1u : 20u, kMsgCar + car_id, 0);
    narrow(data ? 2u : 19u, kMsgGrade + car_id, kBlue);
    const uint32_t label = data ? 4u : 14u, value = data ? 9u : 10u;
    const uint32_t labels[4] = {0xE5D, 0xE1C, 0xE20, 0xE21};
    for (uint32_t i = 0; i < 4; ++i) put(label + i, msg(labels[i], {}, kBlue));
    if (car.secret == 2) {
        const uint32_t hidden[4] = {0x307, 0x306, 0x308, 0x309};
        for (uint32_t i = 0; i < 4; ++i) put(value + i, msg(hidden[i]));
    } else {
        put(value, msg(0x2F6, {stats_.cc, 0}));
        put(value + 1, msg(0x2F5, {stats_.weight_kg, 0}));
        put(value + 2, msg(0x2F8, {stats_.ps, 0, 0, stats_.ps_rpm, 0}));
        put(value + 3, msg(0x2F9, {stats_.torque_x10 / 10, stats_.torque_x10 % 10, 0, 0, stats_.torque_rpm, 0}));
    }
    const InfoText::Glyphs record = msg(0xE62, {kRed, 0, std::min(RivalTable::wins(save, id), 999), data ? 1 : 5, kBlue, 0, std::min(RivalTable::losses(save, id), 999)});
    if (data) {
        put(3, msg(0xE42, {}, kBlue));
        // The numbers take two places here, not three (measured on the reference; no message of its own was found).
        InfoText::Glyphs shorter = record;
        for (size_t i = shorter.size() - 1, last = shorter.size(); i > 0; --i) {
            const auto blank = [&](size_t k) { return k < shorter.size() && (shorter[k] & 0xFFFF) == 0; };
            if (!blank(i)) last = i;
            else if (blank(i - 1) && last == i + 1) shorter.erase(shorter.begin() + static_cast<std::ptrdiff_t>(i)), last = 0;
        }
        put(8, shorter);
        put(13, msg(0x333 + (r.uphill ? 1u : 0u)));
        return;
    }
    put(2, msg(0xE5E, {}, kBlue));
    put(4, msg(0x35F, {kit.msg(RivalTable::course_name_message(r.course)), kit.msg(way)}));
    put(3, msg(0xE5F, {}, kBlue));
    put(5, msg(way));
    put(6, msg(0xE60, {}, kBlue));
    put(8, record);
    put(7, msg(0xE61, {}, kBlue));
    put(9, msg(r.team < 0 ? kMsgDashes : kMsgTeam + static_cast<uint32_t>(r.team)));
    const size_t from = cx.out->size();
    put(50, msg(kMsgProfile + static_cast<uint32_t>(id)), -22.0 * st.text);
    InfoText::cut(*cx.out, from, 296.0, 384.0);
}

// ------------------------------------------------------------------ Parking3D (parking.md 4)
modelxf::Mat4 Parking3D::look_at(const float eye[3], const float target[3]) {
    // Row-vector view matrix in the garage convention (x right, y down, z forward).
    float fx = target[0] - eye[0], fy = target[1] - eye[1], fz = target[2] - eye[2];
    const float fl = std::sqrt(fx * fx + fy * fy + fz * fz);
    if (fl > 1e-6f) { fx /= fl; fy /= fl; fz /= fl; }
    // right = forward x up (world up = (0,1,0), right-handed world) -> (-fz, 0, fx)
    float rx = -fz, ry = 0.0f, rz = fx;
    const float rl = std::sqrt(rx * rx + ry * ry + rz * rz);
    if (rl > 1e-6f) { rx /= rl; ry /= rl; rz /= rl; }
    // down = forward x right (so screen y points down)
    const float dx = fy * rz - fz * ry;
    const float dy = fz * rx - fx * rz;
    const float dz = fx * ry - fy * rx;
    modelxf::Mat4 v = modelxf::identity();
    v.m[0][0] = rx;  v.m[1][0] = ry;  v.m[2][0] = rz;
    v.m[0][1] = dx;  v.m[1][1] = dy;  v.m[2][1] = dz;
    v.m[0][2] = fx;  v.m[1][2] = fy;  v.m[2][2] = fz;
    v.m[3][0] = -(eye[0] * rx + eye[1] * ry + eye[2] * rz);
    v.m[3][1] = -(eye[0] * dx + eye[1] * dy + eye[2] * dz);
    v.m[3][2] = -(eye[0] * fx + eye[1] * fy + eye[2] * fz);
    return v;
}

modelxf::Mat4 Parking3D::proj_from_lens(float f6, float f7) {
    // Field of view = atan2(f7, f6) from top to bottom: 39.64 degrees for (50, 41.421). SEEN: the lamp post of gp1 is where this puts it.
    const float fy = static_cast<float>(modelxf::kTargetH) * 0.5f / std::tan(0.5f * std::atan2(f7, std::max(f6, 1e-4f)));
    const float fx = fy / 0.9125f;  // same aspect ratio rule as model_xform.h
    modelxf::Mat4 p{};
    p.m[0][0] = fx;
    p.m[1][1] = fy;
    p.m[2][0] = modelxf::kCentreGs;
    p.m[2][1] = modelxf::kCentreGs;
    p.m[2][2] = 0.0f;
    p.m[2][3] = 1.0f;
    p.m[3][2] = kNear * 1048576.0f;   // depth = near / w, as the cars and the course program write it
    return p;
}

// Pictures smaller than the size in their TEX0 are parts of a sheet: CLAMP repeats the region of the picture ((v & mask) | place), and the
// texture coordinates count in sheets. Filling the whole sheet with the picture gives the same texels with a plain repeat.
static void tile_picture(modelpkg::TexBlock& t) {
    const uint32_t w = 1u << ((t.tex0 >> 26) & 15), h = 1u << ((t.tex0 >> 30) & 15), pw = t.width, ph = t.height;
    if (!t.has_pixels || pw == 0 || ph == 0 || w > 1024 || h > 1024 || w < pw || h < ph || (w == pw && h == ph) || t.rgba.size() < size_t{4} * pw * ph) return;
    std::vector<uint8_t> sheet(size_t{4} * w * h);
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x) std::memcpy(&sheet[4 * (size_t{y} * w + x)], &t.rgba[4 * (size_t{y % ph} * pw + x % pw)], 4);
    t.rgba = std::move(sheet);
    t.width = static_cast<decltype(t.width)>(w);
    t.height = static_cast<decltype(t.height)>(h);
}

bool Parking3D::load_env(Renderer& r, const BuildToc& toc, const IFileSource& game,
                         int group, int night, int weather, int area, std::string& err) {
    const uint32_t id = parking_env_toc(group, night, weather, area);
    if (env_loaded_ && env_toc_ == id) return true;
    unload(r);
    if (!map_color_.tex) {
        std::string e;
        if (!r.create_render_target(kMapSize, kMapSize, map_color_, e) || !r.create_depth_target(kMapSize, kMapSize, map_depth_, e)) log_info("parking: no reflection map: %s", e.c_str());
    }
    std::vector<uint8_t> raw;
    if (!beam_tex_.tex) {
        std::string e;
        if (!toc.read_entry(game, kTocBeam, raw, e) || raw.size() < 0x40 + 64 * 64 * 4 || !r.create_texture(64, 64, raw.data() + 0x40, beam_tex_, e))
            log_info("parking: no headlight beam: %s", e.c_str());
        raw.clear();
    }
    if (!toc.read_entry(game, id, raw, err)) return false;
    if (raw.size() < 4 + 7 * 4) {
        err = "parking env pack too small";
        return false;
    }
    const uint32_t count = le32(raw.data());
    if (count < 7 || raw.size() < 4 + static_cast<size_t>(count) * 4) {
        err = "parking env pack bad count";
        return false;
    }
    const auto sub_slice = [&](size_t i, size_t& off, size_t& sz) -> bool {
        if (i >= count) return false;
        off = le32(raw.data() + 4 + i * 4);
        const size_t next = (i + 1 < count) ? le32(raw.data() + 4 + (i + 1) * 4) : raw.size();
        if (off >= raw.size() || next < off || next > raw.size()) return false;
        sz = next - off;
        return true;
    };

    // Sub-entry 4: 6 cameras x 32 bytes (eye xyz, target xyz, f6, f7).
    size_t cam_off = 0, cam_sz = 0;
    if (sub_slice(4, cam_off, cam_sz) && cam_sz >= kParkingSlots * 32) {
        for (int i = 0; i < kParkingSlots; ++i) {
            const uint8_t* p = raw.data() + cam_off + static_cast<size_t>(i) * 32;
            cams_[i].eye[0] = lef32(p + 0);
            cams_[i].eye[1] = lef32(p + 4);
            cams_[i].eye[2] = lef32(p + 8);
            cams_[i].target[0] = lef32(p + 12);
            cams_[i].target[1] = lef32(p + 16);
            cams_[i].target[2] = lef32(p + 20);
            cams_[i].f6 = lef32(p + 24);
            cams_[i].f7 = lef32(p + 28);
        }
    }

    // Sub-entry 6: 6 car places x 24 bytes (pos xyz, colour rgb).
    size_t plc_off = 0, plc_sz = 0;
    if (sub_slice(6, plc_off, plc_sz) && plc_sz >= kParkingSlots * 24) {
        for (int i = 0; i < kParkingSlots; ++i) {
            const uint8_t* p = raw.data() + plc_off + static_cast<size_t>(i) * 24;
            places_[i].pos[0] = lef32(p + 0);
            places_[i].pos[1] = lef32(p + 4);
            places_[i].pos[2] = lef32(p + 8);
            places_[i].rgb[0] = lef32(p + 12);
            places_[i].rgb[1] = lef32(p + 16);
            places_[i].rgb[2] = lef32(p + 20);
        }
    }

    // Sub-entry 5: direction to the light, then three colours: ambient, light, light from above (order as in the scene record of a course).
    size_t l_off = 0, l_sz = 0;
    light_ = ModelDrawSpec::RaceLight{};
    if (sub_slice(5, l_off, l_sz) && l_sz >= 48) {
        const uint8_t* p = raw.data() + l_off;
        float len = 0.0f;
        for (int i = 0; i < 3; ++i) len += lef32(p + 4 * i) * lef32(p + 4 * i);
        len = std::sqrt(std::max(len, 1e-6f));
        const auto level = [&](size_t o) { return (lef32(p + o) + lef32(p + o + 4) + lef32(p + o + 8)) / 3.0f; };
        for (int i = 0; i < 3; ++i) {
            light_.dir[0][i] = lef32(p + 4 * i) / len;
            light_.dir[1][i] = -light_.dir[0][i];
        }
        light_.dir[2][1] = 1.0f;
        light_.amb = level(12);
        light_.col[0] = level(24);
        light_.col[2] = level(36);
    }

    // The cars have a light of their own (0x364500): table of scenes at 0x3CA880, 0x34 bytes per area.
    {
        const uint32_t scene = group < 4 ? static_cast<uint32_t>(group * 12 + night * 6 + weather) : group == 4 ? 0x30u : 0x31u;
        uint8_t ptr[4], rec[0x34];
        std::string e;
        if (cardb::elf_read(game, 0x3CA880 + 4 * scene, ptr, 4, e) && cardb::elf_read(game, le32(ptr) + 0x34 * static_cast<uint32_t>(area), rec, sizeof rec, e)) {
            float len = 0.0f;
            for (int i = 0; i < 3; ++i) len += lef32(rec + 12 + 4 * i) * lef32(rec + 12 + 4 * i);
            len = std::sqrt(std::max(len, 1e-6f));
            const auto level = [&](size_t o) { return static_cast<float>(rec[o] + rec[o + 1] + rec[o + 2]) / (3.0f * 255.0f); };
            for (int i = 0; i < 3; ++i) {
                light_.dir[0][i] = lef32(rec + 12 + 4 * i) / len;
                light_.dir[1][i] = -light_.dir[0][i];
            }
            light_.amb = level(0x28);
            light_.col[0] = level(0x2C);
            light_.col[2] = level(0x30);
            scene_light_ = light_.col[0];
            map_keep_ = static_cast<float>(std::min(le32(rec), 128u)) / 128.0f;
            for (uint32_t k = 0; k < 2; ++k) {   // draw distance, -, colour, fog from / to
                uint8_t w[20];
                if (!cardb::elf_read(game, le32(ptr) + 0x10C + 20 * k, w, sizeof w, e)) break;
                fog_[k].draw = lef32(w);
                for (int c = 0; c < 3; ++c) fog_[k].col[c] = w[10 - c];
                fog_[k].near = lef32(w + 12);
                fog_[k].far = std::max(lef32(w + 16), 1.1f * fog_[k].draw);
            }
            uint8_t glare[8];
            if (cardb::elf_read(game, le32(ptr) + 0x104, glare, 8, e)) {
                glare_ = lef32(glare + 4);
                glare_squares_ = 0;   // as in RaceCourse: the program squares while 2 + 4 + 8 + .. stays below the exponent
                for (int left = static_cast<int>(le32(glare)) - 2, step = 4; left > 0 && step < 1 << 16; step *= 2, ++glare_squares_) left -= step;
            }
        } else {
            log_info("parking: no light of the cars: %s", e.c_str());
        }
    }

    if (glare_mesh_.empty()) {   // half sphere of the glare (RaceCourse, race_start.md 28)
        std::vector<uint8_t> d;
        std::string e;
        modelpkg::Package pkg;
        if (toc.read_entry(game, 2857, d, e) && modelpkg::parse_package(d, pkg, e)) {
            constexpr double kRadius = 10.0, kFocal = 1000.0, kHalf = 0.5 * kMapSize;
            const double dist = std::hypot(kRadius * kFocal / kHalf, kRadius);
            std::vector<uint32_t> tris;
            for (const modelpkg::Mesh& me : pkg.model.meshes)
                for (const modelpkg::SubPart& sp : me.subs)
                    for (const modelpkg::Batch& b : sp.batches) {
                        modelpkg::strip_to_list(b, tris, false);
                        for (uint32_t t : tris) {
                            const modelpkg::Vertex& p = b.verts[t];
                            const double q = kFocal / (dist - p.pos[2]);
                            glare_mesh_.push_back({static_cast<float>(kHalf - p.pos[0] * q), static_cast<float>(kHalf + p.pos[1] * q),
                                                   {p.nrm16[0] / 32768.0f, p.nrm16[1] / 32768.0f, p.nrm16[2] / 32768.0f}});
                        }
                    }
        }
    }

    // Sub-entry 2: groups of lamps, as in the class packages of a course (RaceCourse, race_courses.md 7).
    lamps_.clear();
    size_t lp_off = 0, lp_sz = 0;
    if (sub_slice(2, lp_off, lp_sz) && lp_sz > 0x10) {
        size_t p = lp_off + 0x10;
        const size_t end = lp_off + lp_sz;
        for (uint32_t n = le32(raw.data() + lp_off); n > 0 && p + 0x60 <= end; --n) {
            const uint32_t flags = le32(raw.data() + p), pic = le32(raw.data() + p + 4) >> 16, places = le32(raw.data() + p + 0x30);
            p += 0x60;
            for (uint32_t k = 0; k < places && p + 0x30 <= end; ++k, p += 0x30) {
                if ((flags & 0x201) != 0x201) continue;
                Lamp l{};
                for (int i = 0; i < 3; ++i) {
                    l.pos[i] = lef32(raw.data() + p + 4 * i);
                    l.col[i] = lef32(raw.data() + p + 0x10 + 4 * i);
                }
                l.size = lef32(raw.data() + p + 12);
                l.pic = pic;
                lamps_.push_back(l);
            }
        }
    }

    // Sub-entry 0 (model "0IVX") + sub-entry 1 (TIM2 textures).
    size_t m_off = 0, m_sz = 0, t_off = 0, t_sz = 0;
    env_has_model_ = false;
    if (sub_slice(0, m_off, m_sz) && sub_slice(1, t_off, t_sz) && m_sz > 16) {
        std::vector<uint8_t> synth;
        // Wrap as 2-chunk package so modelpkg::parse_package reads model + textures.
        const uint32_t hdr_sz = 12;
        synth.resize(hdr_sz + m_sz + t_sz);
        const uint32_t c0 = hdr_sz;
        const uint32_t c1 = hdr_sz + static_cast<uint32_t>(m_sz);
        const uint32_t n = 2;
        std::memcpy(synth.data() + 0, &n, 4);
        std::memcpy(synth.data() + 4, &c0, 4);
        std::memcpy(synth.data() + 8, &c1, 4);
        std::memcpy(synth.data() + c0, raw.data() + m_off, m_sz);
        std::memcpy(synth.data() + c1, raw.data() + t_off, t_sz);
        modelpkg::Package pkg;
        std::string merr;
        if (modelpkg::parse_package(synth, pkg, merr)) {
            for (modelpkg::TexBlock& t : pkg.textures.blocks) tile_picture(t);
            carmat::PaintTable paint;
            carmat::Runtime rt;
            env_has_model_ = env_model_.build(r, pkg, 0.0f, paint, rt, merr);
            if (!env_has_model_) log_info("parking: env model %u build failed: %s", id, merr.c_str());
        } else {
            log_info("parking: env model %u parse failed: %s", id, merr.c_str());
        }
    }

    env_loaded_ = true;
    env_toc_ = id;
    return true;
}

void Parking3D::load_area_cars(Renderer& r, const BuildToc& toc, const IFileSource& game,
                               const saveio::SaveData& save, const RivalTable& rivals, int area) {
    std::array<int, kParkingSlots> ids{};
    for (int s = 0; s < kParkingSlots; ++s) ids[static_cast<size_t>(s)] = parked_rival_at(save, area, s);
    if (loaded_area_ == area && loaded_ids_ == ids) return;
    unload_cars(r);
    loaded_area_ = area;
    loaded_ids_ = ids;
    for (int s = 0; s < kParkingSlots; ++s) {
        const int rid = ids[static_cast<size_t>(s)];
        if (rid < 0) continue;
        saveio::SaveData sv = save;
        const auto rec = rivals.record(rid);
        if (sv.sys.size() >= 0x3880 + rec.size()) std::copy(rec.begin(), rec.end(), sv.sys.begin() + 0x3880);
        sv.select_car(-1);
        std::string err;
        if (cars_[s].load(r, game, sv, err)) {
            car_ok_[s] = true;
            beam_reach_[s] = 0.7f + 0.1f * static_cast<float>(std::min<int>(rec.size() > 0x3D ? rec[0x3D] : 0, 3));
        } else {
            log_info("parking: rival %d car slot %d load failed: %s", rid, s, err.c_str());
        }
    }
    (void)toc;
}

void Parking3D::unload_cars(Renderer& r) {
    for (int s = 0; s < kParkingSlots; ++s) {
        if (car_ok_[s]) {
            cars_[s].unload(r);
            car_ok_[s] = false;
        }
    }
    loaded_area_ = -1;
}

void Parking3D::unload(Renderer& r) {
    if (env_has_model_) {
        env_model_.release(r);
        env_has_model_ = false;
    }
    if (map_color_.tex) {
        r.release_texture(map_color_);
        r.release_texture(map_depth_);
        r.release_texture(beam_tex_);
        beam_tex_ = {};
        map_color_ = map_depth_ = {};
    }
    unload_cars(r);
    env_loaded_ = false;
    env_toc_ = 0;
}

// Byte 3 of the header word +8 says where a part is drawn: bit 0 the main view, bit 3 the reflection map of the cars.
void Parking3D::env_draws(ModelPass& pass, const ModelDrawSpec& spec, const TextureBanks& banks, bool map) const {
    const uint32_t view = map ? 0x08000000u : 0x01000000u;
    for (const ModelGpu::SubDraw& sub : env_model_.subs()) {
        if (!(sub.mat.place & view)) continue;
        const size_t first = pass.draws.size();
        env_model_.append(pass, spec, sub, banks);
        const Fog& fog = fog_[map ? 1 : 0];
        for (size_t k = first; k < pass.draws.size() && fog.far > fog.near; ++k) {
            ModelDraw& d = pass.draws[k];
            d.vs.fog[0] = fog.far;
            d.vs.fog[1] = 255.0f / (fog.far - fog.near);
            d.vs.fog[2] = 1.0f;
            for (int c = 0; c < 3; ++c) d.ps.fogc[c] = spec.sub_alpha && d.blend == ModelBlend::kSubAlpha ? 0.0f : fog.col[c];
        }
        // Trees and bushes (flag 0x10 is off): TEST GEQUAL 0x40 (the pictures hold 0x80 as 255).
        if (!(sub.mat.flags & 0x10))
            for (size_t k = first; k < pass.draws.size(); ++k) pass.draws[k].ps.flags[1] = 127.0f;
    }
}

// RaceCourse::update_env: colour = light x (R . V)^(2^squares), V = forward of the main camera.
void Parking3D::draw_glare(GsBatch& gs, const float fw[3]) const {
    const float* l = light_.dir[0];
    float rt[3] = {-fw[2], 0.0f, fw[0]};
    const float n = std::max(std::hypot(rt[0], rt[2]), 1e-6f);
    for (float& x : rt) x /= n;
    const float up[3] = {rt[1] * fw[2] - rt[2] * fw[1], rt[2] * fw[0] - rt[0] * fw[2], rt[0] * fw[1] - rt[1] * fw[0]};
    const auto dot = [&](const float* a) { return l[0] * a[0] + l[1] * a[1] + l[2] * a[2]; };
    const float lx = -dot(rt), ly = -dot(up), lv = dot(fw);
    for (size_t i = 0; i + 2 < glare_mesh_.size(); i += 3) {
        GsVertex t[3];
        for (size_t k = 0; k < 3; ++k) {
            const GlareVertex& g = glare_mesh_[i + k];
            const float d = lx * g.n[0] + ly * g.n[1] - lv * g.n[2];
            float s = d > 0.0f ? std::max(0.0f, lv + 2.0f * d * g.n[2]) * std::min(1.0f, 1000.0f * d) : 0.0f;
            for (int j = 0; j < glare_squares_; ++j) s *= s;
            const float c = 255.0f * std::min(1.0f, scene_light_ * glare_ * s);
            t[k] = {g.x, g.y, 0, 0, c, c, c, 128, 0};
        }
        gs.add_triangle(map_color_, nullptr, GsBlend::kAdd, t);
    }
}

void Parking3D::draw_lamps(GsBatch& gs, const GpuTexture& target, const modelxf::Mat4& view, float fx, float fy) const {
    for (const Lamp& l : lamps_) {
        const GpuTexture* t = env_model_.block_texture(l.pic);
        float c[3];
        for (int k = 0; k < 3; ++k) c[k] = l.pos[0] * view.m[0][k] + l.pos[1] * view.m[1][k] + l.pos[2] * view.m[2][k] + view.m[3][k];
        if (!t || !t->tex || c[2] < 1.0f) continue;
        const float x = 0.5f * modelxf::kTargetW + fx * c[0] / c[2], y = 0.5f * modelxf::kTargetH + fy * c[1] / c[2];
        const float w = 0.5f * l.size * fx / c[2], h = 0.5f * l.size * fy / c[2];
        const auto v = [&](float sx, float sy) { return GsVertex{x + sx * w, y + sy * h, 0.5f + 0.5f * sx, 0.5f + 0.5f * sy, 2.0f * l.col[0], 2.0f * l.col[1], 2.0f * l.col[2], 255.0f, 1.0f}; };   // the glow of a race lamp: colour 128 = full light, alpha of the disc
        const GsVertex a[3] = {v(-1, -1), v(1, -1), v(-1, 1)}, b[3] = {v(1, -1), v(1, 1), v(-1, 1)};
        gs.add_triangle(target, t, GsBlend::kAdd, a);
        gs.add_triangle(target, t, GsBlend::kAdd, b);
    }
}

// Headlights of the car the camera looks at, or of the nearest one when it looks at an empty slot (SEEN pe5): the ground and all other opaque parts go through the program of the course objects, which
// lays the beam over them (RaceCourse::set_headlights).
void Parking3D::light_ground(ModelPass& pass, const ParkingState& st) const {
    if (!beam_tex_.tex || !st.night) return;
    const int seen = std::clamp(st.cam_slot, 0, kParkingSlots - 1);
    int slot = seen;
    for (int d = 1; d < kParkingSlots && !car_ok_[slot]; ++d) {
        if (seen + d < kParkingSlots && car_ok_[seen + d]) slot = seen + d;   // the row goes on to the right of the picture
        else if (seen - d >= 0 && car_ok_[seen - d]) slot = seen - d;
    }
    const modelxf::Mat4 car = car_matrix(slot);
    const float reach = car_ok_[slot] ? beam_reach_[slot] : 1.0f;
    const float cs = std::cos(0.05f), sn = std::sin(0.05f), len = 1.0f / reach, wide = 1.0f / (0.6f * reach);
    float light[16] = {};
    for (int i = 0; i < 3; ++i) {
        const float at = car.m[3][i] + 2.0f * (cs * car.m[0][i] + sn * car.m[1][i]);
        const float axis[3] = {-wide * car.m[2][i], sn * car.m[0][i] + cs * car.m[1][i], len * (cs * car.m[0][i] - sn * car.m[1][i])};
        for (int c = 0; c < 3; ++c) {
            light[4 * i + c] = axis[c];
            light[12 + c] -= axis[c] * at;
        }
    }
    light[3] = car_ok_[slot] ? 1.0f : 0.0f;
    for (ModelDraw& d : pass.draws) {
        if (d.program != 0 || d.blend != ModelBlend::kOpaque || d.depth != ModelDepth::kWrite || !d.tex) continue;
        const GpuTexture* t = nullptr;
        for (uint32_t b = 0; b < kEnvBlocks && !t; ++b) {
            const GpuTexture* x = env_model_.block_texture(b);
            if (x && x->tex == d.tex) t = x;
        }
        if (!t) continue;
        const bool full = d.vs.family[1] > 200.0f;
        const float aref = d.ps.flags[1];
        d.cvs = CourseVsUniform{};
        d.cps = CoursePsUniform{};
        std::copy(d.vs.screen, d.vs.screen + 16, d.cvs.mvp);
        for (int r = 0; r < 4; ++r) d.cvs.mvp[4 * r + 2] = 0.0f;
        d.cvs.scr[0] = modelxf::kTargetW;
        d.cvs.scr[1] = modelxf::kTargetH;
        d.cvs.scr[2] = field_phase_odd() ? -0.5f : 0.0f;
        d.cvs.scr[3] = kNear;
        d.cvs.fog[3] = full ? 1.0f : 0.0f;
        std::copy(light, light + 16, d.cvs.light);
        d.cps.flags[0] = 1.0f;
        d.cps.flags[1] = aref;
        d.cps.pic[0] = d.cps.pic[2] = d.cps.tsize[0] = static_cast<float>(t->w);
        d.cps.pic[1] = d.cps.pic[3] = d.cps.tsize[1] = static_cast<float>(t->h);
        d.light = beam_tex_.tex;
        d.program = 1;
    }
}

modelxf::Mat4 Parking3D::car_matrix(int slot) const {
    modelxf::Mat4 m = modelxf::mul(modelxf::rz(cars_[slot].rake()), modelxf::ry(0.5f * kPiF));   // the front faces the camera (SEEN gp1)
    for (int i = 0; i < 3; ++i) m.m[3][i] = places_[slot].pos[i];
    m.m[3][1] += cars_[slot].ride_height();   // the place is on the ground, the matrix is that of the body
    return m;
}

void Parking3D::emit(GsBatch& gs, const GpuTexture& target, const GpuTexture& depth,
                     const ParkingState& st, int64_t L) {
    // Interpolate camera between cam_prev_slot and cam_slot over 10 frames (curve OPEN in parking.md 4).
    const Camera& c1 = camera(st.cam_slot);
    Camera cam = c1;
    if (st.cam_move_at >= 0) {
        const Camera& c0 = camera(st.cam_prev_slot);
        const float t = std::clamp(static_cast<float>(L - st.cam_move_at) / static_cast<float>(ParkingState::kCamMoveFrames), 0.0f, 1.0f);
        for (int i = 0; i < 3; ++i) {
            cam.eye[i] = c0.eye[i] + (c1.eye[i] - c0.eye[i]) * t;
            cam.target[i] = c0.target[i] + (c1.target[i] - c0.target[i]) * t;
        }
        cam.f6 = c0.f6 + (c1.f6 - c0.f6) * t;
        cam.f7 = c0.f7 + (c1.f7 - c0.f7) * t;
    }

    const modelxf::Mat4 view = look_at(cam.eye, cam.target);
    const modelxf::Mat4 proj = proj_from_lens(cam.f6, cam.f7);

    ModelPass& env_pass = env_pass_;   // the batch keeps a pointer to the pass until the frame is drawn
    env_pass = ModelPass{};
    env_pass.color = &target;
    env_pass.depth = &depth;
    env_pass.clear_color = true;
    env_pass.clear_depth = true;
    env_pass.clear_rgba[0] = st.night ? 0.03f : 0.12f;
    env_pass.clear_rgba[1] = st.night ? 0.04f : 0.14f;
    env_pass.clear_rgba[2] = st.night ? 0.07f : 0.18f;
    env_pass.clear_rgba[3] = 1.0f;

    if (env_has_model_) {
        ModelDrawSpec spec;
        spec.mv = view;
        spec.screen = modelxf::mul(view, proj);
        spec.rot = modelxf::identity();
        spec.cull = ModelCull::kBack;
        spec.env = false;
        TextureBanks banks;
        banks.bank[0] = &env_model_;
        spec.sub_alpha = true;
        env_draws(env_pass, spec, banks, false);
        light_ground(env_pass, st);
    }
    gs.add_model(env_pass);

    draw_lamps(gs, target, view, proj.m[0][0], proj.m[1][1]);

    // Reflection map of the car the camera looks at, as in a race (race_start.md 28): the surroundings from above the body toward the eye.
    if (env_has_model_ && map_color_.tex) {
        const float* at = places_[std::clamp(st.cam_slot, 0, kParkingSlots - 1)].pos;
        const float from[3] = {at[0], at[1] + 0.5f, at[2]}, to[3] = {cam.eye[0], cam.eye[1] - 1.57f, cam.eye[2]};
        ModelPass& map = map_pass_;
        map = ModelPass{};
        map.color = &map_color_;
        map.depth = &map_depth_;
        map.clear_depth = true;
        std::copy(env_pass.clear_rgba, env_pass.clear_rgba + 4, map.clear_rgba);
        ModelDrawSpec spec;
        modelxf::Mat4 p{};
        p.m[0][0] = p.m[1][1] = 32.0f * modelxf::kTargetW / kMapSize;   // focal length 32 px of the map, in pixels of the main picture
        p.m[1][1] = 32.0f * modelxf::kTargetH / kMapSize;
        p.m[2][0] = p.m[2][1] = modelxf::kCentreGs;
        p.m[2][2] = proj.m[2][2];
        p.m[2][3] = 1.0f;
        p.m[3][2] = proj.m[3][2];
        spec.mv = look_at(from, to);
        for (int i = 0; i < 4; ++i) spec.mv.m[i][0] = -spec.mv.m[i][0];   // mirrored
        spec.screen = modelxf::mul(spec.mv, p);
        spec.rot = modelxf::identity();
        spec.cull = ModelCull::kBack;
        spec.env = false;
        spec.sub_alpha = true;
        TextureBanks banks;
        banks.bank[0] = &env_model_;
        env_draws(map, spec, banks, true);
        gs.add_model(map);
        {   // darkened, then the glare of the light added (FUN_00162350)
            const float w = kMapSize;
            const auto v = [&](float x, float y) { GsVertex q{}; q.x = x; q.y = y; q.a = 128.0f * (1.0f - map_keep_); return q; };
            const GsVertex t0[3] = {v(0, 0), v(w, 0), v(0, w)}, t1[3] = {v(w, 0), v(w, w), v(0, w)};
            gs.add_triangle(map_color_, nullptr, GsBlend::kNormal, t0);
            gs.add_triangle(map_color_, nullptr, GsBlend::kNormal, t1);
            const float fwd[3] = {view.m[0][2], view.m[1][2], view.m[2][2]};
            draw_glare(gs, fwd);
        }
    }

    // Draw all occupied cars at their fixed places (parking.md 4).
    const float fx = proj.m[0][0], fy = proj.m[1][1];
    for (int s = 0; s < kParkingSlots; ++s) {
        if (!car_ok_[s]) continue;
        const CarPlace& pl = places_[s];
        Garage3D::RaceView rv;
        rv.car = car_matrix(s);
        rv.view = view;
        rv.fx = fx;
        rv.fy = fy;
        rv.near = kNear;
        rv.width = modelxf::kTargetW;
        rv.height = modelxf::kTargetH;
        rv.draw = fog_[0].draw;
        rv.lamps.night = (st.night != 0);
        rv.lamps.head = st.night ? 1.0f : 0.0f;
        rv.lamps.tail = 0.0f;   // a parked car has only its headlights on (SEEN gp3: the small front lamps, same lens slot, are dark)
        rv.lamps.brake = 0.0f;
        // The three nearest lamps give the shadows of the night, as in a race (RaceCourse::lamp_shadows).
        std::vector<std::pair<float, const Lamp*>> near;
        for (const Lamp& l : lamps_) near.push_back({std::hypot(l.pos[0] - pl.pos[0], l.pos[2] - pl.pos[2]), &l});
        std::sort(near.begin(), near.end());
        for (size_t i = 0; i < std::min<size_t>(near.size(), 3); ++i) {
            constexpr float kReach = 18.0f;
            Garage3D::RaceView::LampShadow sh{};
            for (int k = 0; k < 3; ++k) sh.dir[k] = pl.pos[k] - near[i].second->pos[k];
            sh.alpha = (kReach - std::hypot(sh.dir[0], sh.dir[1], sh.dir[2])) / kReach;
            if (st.night != 0 && sh.alpha > 0.0f) rv.lamp_shadows.push_back(sh);
        }
        ModelPass& car_pass = car_pass_[s];
        car_pass = ModelPass{};
        car_pass.color = &target;
        car_pass.depth = &depth;
        car_pass.clear_color = false;
        car_pass.clear_depth = false;
        ModelDrawSpec::RaceLight light = light_;   // darkened by the place as the road does it in a race
        const float place = (pl.rgb[0] + pl.rgb[1] + pl.rgb[2]) / 3.0f;
        light.col[0] *= std::max(0.0f, place - light.amb);
        light.col[2] *= place;
        cars_[s].set_race_light(light);
        cars_[s].set_env_gain(std::min(place, 1.0f));   // GUESS: the map is as dark as the place
        if (map_color_.tex) rv.env = &map_color_;
        std::fill(rv.window_rgb, rv.window_rgb + 3, 0.1f);   // FIT
        cars_[s].ensure_env(gs);
        cars_[s].race_draws(rv, car_pass.draws);
        gs.add_model(car_pass);
    }
}

// ------------------------------------------------------------------ ParkingArt
bool ParkingArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : kLoadList) {
        if (kit.pk_.count(id) != 0) continue;
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "parking package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

void ParkingArt::draw_go_pass(const home::HomeArt& kit, int64_t L, const GoPassState& st,
                              const GpuTexture& fb, std::vector<GsDraw>& out, const GsDraw* film,
                              const saveio::SaveData* save, const partslib::PartsData* parts) const {
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.first = st.first;
    cx.fb = &fb;
    cx.out = &out;

    const bool on_tyre_list = (st.page == GoPassState::Page::kTyreList || st.page == GoPassState::Page::kTyreDone);
    const int64_t c = std::max<int64_t>(L - st.first, 0);
    const uint32_t cur = static_cast<uint32_t>(std::clamp(st.course, 0, kGoPassCourseCount - 1));

    if (!on_tyre_list) {
        // 19387 frame over film (0x94 once per visit, 0x95 looping).
        const int64_t fc = std::max<int64_t>(L - st.frame_first, 0);
        kit.play_seq(cx, kTocGpFrame, kSeqGpFrameIn, st.fresh_entry ? fc : kSeqGpFrameIn, false);
        kit.play_seq(cx, kTocGpFrame, kSeqGpFrameLoop, fc, true);
        if (film != nullptr) {   // the ground (shape 16), the film, then the cover that fades away (15) and the plates
            home::HomeArt::Ctx base = cx;
            for (uint32_t p = 0; p < 16; ++p) base.ov[{kTocGpFrame, p}][kPropAlpha] = 0.0;
            kit.walk(base, kTocGpFrame, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
            out.push_back(*film);
            cx.ov[{kTocGpFrame, 16}][kPropAlpha] = 0.0;
        }
        kit.walk(cx, kTocGpFrame, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    }

    const bool on_course = (st.page == GoPassState::Page::kCourse);

    if (on_course) {
        const int64_t mc = (st.course_step != 0 && st.course_move >= 0) ? (L - st.course_move) : kLenGpMove;
        const bool moving = mc < kLenGpMove;
        const uint32_t prev = static_cast<uint32_t>(std::clamp(st.course_prev, 0, kGoPassCourseCount - 1));
        const uint32_t shown = moving ? prev : cur;

        // 19388 map (0x96 in, 0x98 pulse).
        const bool open = L >= st.input_from();
        const int64_t mark_t = std::max<int64_t>(st.input_from(), st.course_move >= 0 ? st.course_move + kLenGpMove : 0);
        kit.play_seq(cx, kTocGpMap, kSeqGpMapIn, c, false);
        kit.play_seq(cx, kTocGpMap, kSeqGpMapMark, std::max<int64_t>(L - mark_t, 0), true);
        for (uint32_t i = 0; i < static_cast<uint32_t>(kGoPassCourseCount); ++i) {
            if (i != cur || !open || moving) cx.ov[{kTocGpMap, i}][kPropAlpha] = 0.0;
        }
        kit.walk(cx, kTocGpMap, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

        // 19386 names, length/height, sign plate, arrows.
        kit.play_seq(cx, kTocGpNames, kSeqGpNamesIn, c, false);
        if (moving) kit.play_seq(cx, kTocGpNames, st.course_step > 0 ? kSeqGpNamesRight : kSeqGpNamesLeft, mc, false);
        const uint32_t base[3] = {19, 0, 40};
        for (uint32_t i = 0; i < 3; ++i) {
            cx.frame_ov[{kTocGpNames, 2 + 2 * i}] = base[i] + shown;
            cx.frame_ov[{kTocGpNames, 3 + 2 * i}] = base[i] + cur;
        }
        const double arrow_a = open ? kit.seqs_.at(kSeqArrows).value(2, kPropAlpha, std::max<int64_t>(L - st.blink_origin, 0) % 120, 1.0) : 0.0;
        cx.ov[{kTocGpNames, 8}][kPropAlpha] = arrow_a;
        kit.walk(cx, kTocGpNames, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

        kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        kit.cp_text(cx);
        draw_help(kit, cx, 0xE7Eu, true);
    } else if (st.page == GoPassState::Page::kCategoryType) {
        // State 2: 19386 held (in on fresh entry from screen 2) + 19436 type list (layout section 1).
        kit.play_seq(cx, kTocGpNames, kSeqGpNamesIn, st.fresh_entry ? c : kLenGpNamesIn, false);
        const uint32_t base[3] = {19, 0, 40};
        for (uint32_t i = 0; i < 3; ++i) {
            cx.frame_ov[{kTocGpNames, 2 + 2 * i}] = base[i] + cur;
            cx.frame_ov[{kTocGpNames, 3 + 2 * i}] = base[i] + cur;
        }
        cx.ov[{kTocGpNames, 8}][kPropAlpha] = 0.0;
        kit.walk(cx, kTocGpNames, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

        const bool leaving = st.exit_at >= 0;
        kit.play_seq(cx, kTocGpCatType, leaving ? kSeqGpCatTypeOut : kSeqGpCatTypeIn, leaving ? (L - st.exit_at) : c, false);
        // GYMKHANA (bit 1) is always enabled in the original; PADDOCK (4) is not drawn.
        const uint32_t draw_mask = st.category_type_mask | (1u << 1);
        for (uint32_t i = 0; i < 4; ++i) {
            if (((draw_mask >> i) & 1u) == 0) cx.ov[{kTocGpCatType, 2u + i}][kPropAlpha] = kDisabledAlpha;
            cx.ov[{kTocGpCatType, 6u + i}][kPropAlpha] = 0.0;
        }
        const bool open = !leaving && L >= st.input_from();
        const int type_cur = std::clamp(st.category_type, 0, 3);
        if (open) {
            const int64_t bk = std::max<int64_t>(L - st.blink_origin, 0) % kBlinkPeriod;
            cx.ov[{kTocGpCatType, 6u + static_cast<uint32_t>(type_cur)}][kPropAlpha] =
                kit.seqs_.at(kSeqBlink).value(0, kPropAlpha, bk, 1.0);
        }
        kit.walk(cx, kTocGpCatType, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (open || st.fade_out_at >= 0) {
            TestRunArt::Boxes tboxes;
            TestRunArt::collect_boxes(kit, kTocGpCatType, -1, 0.0, 0.0, tboxes);
            TestRunArt::text_at(kit, cx, kTocGpCatType, tboxes, 14, 0xED2u + static_cast<uint32_t>(type_cur), kLabelFont);
        }
        kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        kit.cp_text(cx);
        draw_help(kit, cx, 0xED7u + static_cast<uint32_t>(type_cur), false);
    } else if (st.page == GoPassState::Page::kPractice) {
        // State 3: 19386 held + 19389 label bar + 19537 TA ATTACK / CA ATTACK.
        kit.play_seq(cx, kTocGpNames, kSeqGpNamesIn, kLenGpNamesIn, false);
        const uint32_t base[3] = {19, 0, 40};
        for (uint32_t i = 0; i < 3; ++i) {
            cx.frame_ov[{kTocGpNames, 2 + 2 * i}] = base[i] + cur;
            cx.frame_ov[{kTocGpNames, 3 + 2 * i}] = base[i] + cur;
        }
        cx.ov[{kTocGpNames, 8}][kPropAlpha] = 0.0;
        kit.walk(cx, kTocGpNames, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

        kit.play_seq(cx, kTocGpMenu, kSeqGpMenuOut, kLenGpMenuOut, false);
        for (uint32_t i = 0; i < static_cast<uint32_t>(kGoPassMenuItems); ++i) cx.ov[{kTocGpMenu, 6 + i}][kPropAlpha] = 0.0;   // cursor
        kit.walk(cx, kTocGpMenu, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        {
            TestRunArt::Boxes mboxes;
            TestRunArt::collect_boxes(kit, kTocGpMenu, -1, 0.0, 0.0, mboxes);
            TestRunArt::text_at(kit, cx, kTocGpMenu, mboxes, 14, 0xE7Fu + 2u, kLabelFont);
        }

        const bool leaving = st.exit_at >= 0;
        kit.play_seq(cx, kTocGpPractice, leaving ? kSeqGpPracticeOut : kSeqGpPracticeIn, leaving ? (L - st.exit_at) : c, false);
        cx.ov[{kTocGpPractice, 8}][kPropAlpha] = 0.0;
        cx.ov[{kTocGpPractice, 9}][kPropAlpha] = 0.0;
        const bool open = !leaving && L >= st.input_from();
        if (open) {
            const int64_t bk = std::max<int64_t>(L - st.blink_origin, 0) % kBlinkPeriod;
            cx.ov[{kTocGpPractice, 8u + static_cast<uint32_t>(st.practice_kind)}][kPropAlpha] =
                kit.seqs_.at(kSeqBlink).value(0, kPropAlpha, bk, 1.0);
        }
        kit.walk(cx, kTocGpPractice, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (open) {
            TestRunArt::Boxes pboxes;
            TestRunArt::collect_boxes(kit, kTocGpPractice, -1, 0.0, 0.0, pboxes);
            for (uint32_t i = 0; i < 2; ++i) {
                const auto it = pboxes.find(i);
                if (it == pboxes.end()) continue;
                const home::HomeArt::Box b = kit.box(kTocGpPractice, i);
                InfoText::put(kit, cx, kTocGpPractice, i, it->second.first - b.x, it->second.second - b.y,
                              InfoText::message(kit, kMsgTwo, {kit.msg(i == 0 ? kMsgTa : kMsgCa), kit.msg(kMsgAttack)}), InfoText::kLatin);
            }
        }
        kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        kit.cp_text(cx);
        draw_help(kit, cx, 0xE83u + 2u, true);
    } else if (st.page == GoPassState::Page::kTyreSide) {
        // State 6: 19386 held + 19389 label bar + 19670 FRONT & REAR / FRONT / REAR.
        kit.play_seq(cx, kTocGpNames, kSeqGpNamesIn, kLenGpNamesIn, false);
        const uint32_t base[3] = {19, 0, 40};
        for (uint32_t i = 0; i < 3; ++i) {
            cx.frame_ov[{kTocGpNames, 2 + 2 * i}] = base[i] + cur;
            cx.frame_ov[{kTocGpNames, 3 + 2 * i}] = base[i] + cur;
        }
        cx.ov[{kTocGpNames, 8}][kPropAlpha] = 0.0;
        kit.walk(cx, kTocGpNames, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

        kit.play_seq(cx, kTocGpMenu, kSeqGpMenuOut, kLenGpMenuOut, false);
        kit.play_seq(cx, kTocGpMenu, kSeqGpTitleUp, kLenGpMenuOut, false);
        for (uint32_t i = 0; i < static_cast<uint32_t>(kGoPassMenuItems); ++i) cx.ov[{kTocGpMenu, 6 + i}][kPropAlpha] = 0.0;
        kit.walk(cx, kTocGpMenu, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        {
            TestRunArt::Boxes mboxes;
            TestRunArt::collect_boxes(kit, kTocGpMenu, -1, 0.0, kGpTitleLift, mboxes);
            TestRunArt::text_at(kit, cx, kTocGpMenu, mboxes, 14, 0xE7Fu + 3u, kLabelFont);
        }

        const bool leaving = st.exit_at >= 0;
        kit.play_seq(cx, kTocGpTyreSide, leaving ? kSeqGpTyreSideOut : kSeqGpTyreSideIn, leaving ? (L - st.exit_at) : c, false);
        for (uint32_t i = 0; i < 3; ++i) cx.ov[{kTocGpTyreSide, 12u + i}][kPropAlpha] = 0.0;
        const bool open = !leaving && L >= st.input_from();
        if (open && st.inner_fade_at < 0) {   // no light once a row has been chosen
            const int64_t bk = std::max<int64_t>(L - st.blink_origin, 0) % kBlinkPeriod;
            const double ba = kit.seqs_.at(kSeqBlink).value(0, kPropAlpha, bk, 1.0);
            const uint32_t side = static_cast<uint32_t>(std::clamp(st.tyre_side, 0, 2));
            cx.ov[{kTocGpTyreSide, 12u + side}][kPropAlpha] = ba;
        }
        kit.walk(cx, kTocGpTyreSide, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (open) {
            TestRunArt::Boxes tboxes;
            TestRunArt::collect_boxes(kit, kTocGpTyreSide, -1, 0.0, 0.0, tboxes);
            for (uint32_t i = 0; i < 3; ++i) {
                const auto it = tboxes.find(i);
                if (it == tboxes.end()) continue;
                const home::HomeArt::Box b = kit.box(kTocGpTyreSide, i);
                InfoText::put(kit, cx, kTocGpTyreSide, i, it->second.first - b.x, it->second.second - b.y,
                              InfoText::message(kit, 0x31Bu + i), InfoText::kLatin);
            }
        }
        kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        kit.cp_text(cx);
        draw_help(kit, cx, 0xE83u + 3u, true);
    } else if (on_tyre_list) {
        // States 7 & 8: 19671 background, 19580 spares list, 19672 fitted tyres bar, optional 19306 popup.
        kit.play_seq(cx, kTocGpTyreBg, kSeqGpTyreBgIn, c, false);
        kit.play_seq(cx, kTocGpTyreBg, kSeqGpTyreBgLoop, c, true);
        kit.walk(cx, kTocGpTyreBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

        if (parts && parts->valid) {
            CarPagesArt::SparesDraw sd;
            sd.list = &st.tyre_spares;
            sd.parts = &parts->parts;
            sd.view = &st.tyre_list;
            sd.page_from = st.first;
            sd.page_out = -1;
            sd.steady_from = st.first + kGpTyreTextsFrom - 1;
            sd.thumb_from = st.first;
            sd.seq_in = kSeqSpareRowsIn;
            sd.texts_from = st.first + kGpTyreTextsFrom;
            sd.show_fitted = false;
            sd.show_title = false;
            CarPagesArt::draw_spares(kit, cx, sd);
        }

        kit.play_seq(cx, kTocGpTyreBar, kSeqGpTyreBarIn, c, false);
        kit.walk(cx, kTocGpTyreBar, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (save && save->usable() && parts && parts->valid && c >= kLenGpTyreListIn) {
            const uint8_t* rec = save->car_record();
            if (rec) {
                auto blue = [](InfoText::Glyphs g) {
                    for (uint32_t& code : g) code = (code & 0xFFFFu) | (4u << 16);
                    return g;
                };
                const auto tyre = [&](uint32_t box, int type, int level) {
                    if (level != 0) partslib::PartsArt::put_msg(kit, cx, kTocGpTyreBar, box, 0x9BDu + static_cast<uint32_t>(type));
                    partslib::PartsArt::put_glyphs(kit, cx, kTocGpTyreBar, box + 1u,
                        blue(level == 0 ? InfoText::message(kit, 0x98Eu) : CarPagesArt::part_level(kit, 0x19 + type, level)));
                };
                tyre(0u, rec[0x29], rec[0x2A]);
                tyre(2u, rec[0x2D], rec[0x2E]);
            }
        }

        kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        kit.cp_text(cx);
        kit.help_panel(cx, home::HomeArt::HelpBar::kClosed);
        cx.ov[{kTocHelp, 0}][kPropBank] = 1;
        if (st.page == GoPassState::Page::kTyreDone) cx.ov[{kTocHelp, 2}][kPropBank] = 1;
        kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);

        if (st.page == GoPassState::Page::kTyreDone && st.tyre_popup_at >= 0) {
            const int64_t pc = std::max<int64_t>(L - st.tyre_popup_at, 0);
            kit.play_seq(cx, kTocNotice, kSeqNoticeIn, pc, false);
            kit.walk(cx, kTocNotice, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
            if (pc >= kLenGpTyreDoneIn) {
                InfoText::Glyphs done_text = InfoText::message(kit, 0xE87u, {kit.msg(0x31Bu + static_cast<uint32_t>(std::clamp(st.tyre_side, 0, 2)))});
                if (parts && parts->valid && st.tyre_part >= 0) {
                    const InfoText::Glyphs name = CarPagesArt::part_name(kit, parts->parts, parts->parts.part(st.tyre_part));
                    done_text.insert(done_text.end(), name.begin(), name.end());
                }
                const InfoText::Glyphs tail = InfoText::message(kit, 0xE88u);
                done_text.insert(done_text.end(), tail.begin(), tail.end());
                partslib::PartsArt::question(kit, cx, kTocNotice, kNoticeText, done_text);
            }
        }
    } else {
        // State 1: 19386 held (it comes in on a fresh entry) + 19389 submenu.
        kit.play_seq(cx, kTocGpNames, kSeqGpNamesIn, st.fresh_entry ? c : kLenGpNamesIn, false);
        const uint32_t base[3] = {19, 0, 40};
        for (uint32_t i = 0; i < 3; ++i) {
            cx.frame_ov[{kTocGpNames, 2 + 2 * i}] = base[i] + cur;
            cx.frame_ov[{kTocGpNames, 3 + 2 * i}] = base[i] + cur;
        }
        cx.ov[{kTocGpNames, 8}][kPropAlpha] = 0.0;
        kit.walk(cx, kTocGpNames, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

        const bool leaving = st.exit_at >= 0;
        kit.play_seq(cx, kTocGpMenu, leaving ? kSeqGpMenuOut : kSeqGpMenuIn, leaving ? (L - st.exit_at) : c, false);
        double label_dy = 0.0;
        if ((leaving && st.exit_to == GoPassState::Page::kTyreSide) || (!leaving && st.from_tyres)) {
            const int seq = leaving ? kSeqGpTitleUp : kSeqGpTitleDown;
            const int64_t mc = std::min<int64_t>(leaving ? L - st.exit_at : c, kit.seqs_.at(seq).length);
            kit.play_seq(cx, kTocGpMenu, seq, mc, false);
            const double label_y = kit.box(kTocGpMenu, 14).y;
            label_dy = kit.seqs_.at(seq).value(14, kPropY, mc, label_y) - label_y;
        }
        for (uint32_t i = 0; i < static_cast<uint32_t>(kGoPassMenuItems); ++i) {
            if (((st.menu_mask >> i) & 1u) == 0) cx.ov[{kTocGpMenu, 2 + i}][kPropAlpha] = kDisabledAlpha;
            cx.ov[{kTocGpMenu, 6 + i}][kPropAlpha] = 0.0;   // cursor
        }
        const bool open = !leaving && L >= st.input_from();
        if (open) {
            const int64_t bk = std::max<int64_t>(L - st.blink_origin, 0) % kBlinkPeriod;
            cx.ov[{kTocGpMenu, 6 + static_cast<uint32_t>(st.menu_cursor)}][kPropAlpha] =
                kit.seqs_.at(kSeqBlink).value(0, kPropAlpha, bk, 1.0);
        }
        kit.walk(cx, kTocGpMenu, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (open || (leaving && (st.exit_to == GoPassState::Page::kPractice || st.exit_to == GoPassState::Page::kTyreSide)) ||
            (!leaving && (st.label_held || st.fresh_entry))) {
            TestRunArt::Boxes boxes;
            TestRunArt::collect_boxes(kit, kTocGpMenu, -1, 0.0, label_dy, boxes);
            TestRunArt::text_at(kit, cx, kTocGpMenu, boxes, 14, 0xE7Fu + static_cast<uint32_t>(st.menu_cursor), kLabelFont);
        }
        kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        kit.cp_text(cx);
        draw_help(kit, cx, 0xE83u + static_cast<uint32_t>(st.menu_cursor), false);
    }

    const int fade = st.a128(L);
    if (fade > 0) kit.emit_black(cx, fade);
}

void ParkingArt::draw_parking(const home::HomeArt& kit, int64_t L, const ParkingState& st,
                              const saveio::SaveData& save, const RivalTable& rivals,
                              const GpuTexture& fb, std::vector<GsDraw>& out) const {
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.first = st.first;
    cx.fb = &fb;
    cx.out = &out;

    const int64_t c = std::max<int64_t>(L - st.first, 0);

    if (st.state == ParkingState::State::kMap) {
        const int64_t fc = std::max<int64_t>(L - st.map_frame_first, 0);
        kit.play_seq(cx, kTocPkFrame, kSeqPkFrameIn, st.from_card ? kLenPkFrameIn : fc, false);
        kit.play_seq(cx, kTocPkFrame, kSeqPkFrameLoop, fc, true);
        kit.walk(cx, kTocPkFrame, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

        kit.play_seq(cx, kTocPkCourse, kSeqPkCourseIn, c, false);
        cx.frame_ov[{kTocPkCourse, 0}] = static_cast<uint32_t>(st.course) + 0x13u;
        cx.frame_ov[{kTocPkCourse, 1}] = static_cast<uint32_t>(st.course);
        kit.walk(cx, kTocPkCourse, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

        kit.play_seq(cx, kTocPkMap, kSeqPkMapIn, c, false);
        // Area highlights #75..79.
        const double blink = kit.seqs_.at(kSeqPkAreaBlink).value(0, kPropAlpha, c % 60, 1.0);
        for (int a = 0; a < kParkingAreas; ++a) {
            cx.ov[{kTocPkMap, 75u + static_cast<uint32_t>(a)}][kPropAlpha] = (a == st.area) ? blink : 0.0;
            if (a != st.area) cx.ov[{kTocPkMap, static_cast<uint32_t>(a)}][kPropAlpha] = 0.0;   // yellow disc of the letter
        }
        // Pins (#0xB+12a+s) and marks (#5+12a+s), slot reversal for areas A/C/E (parking.md 2).
        for (int a = 0; a < kParkingAreas; ++a) {
            for (int s = 0; s < kParkingSlots; ++s) {
                const int r = (a == 0 || a == 2 || a == 4) ? (5 - s) : s;
                const int rid = parked_rival_at(save, a, r);
                const uint32_t mark_part = 5u + static_cast<uint32_t>(12 * a + s);
                const uint32_t pin_part = 0xBu + static_cast<uint32_t>(12 * a + s);
                if (rid < 0) {
                    cx.ov[{kTocPkMap, mark_part}][kPropAlpha] = 0.0;
                    cx.ov[{kTocPkMap, pin_part}][kPropAlpha] = 0.0;
                    continue;
                }
                const auto& rv = rivals.rival(rid);
                const int wins = RivalTable::wins(save, rid);
                cx.ov[{kTocPkMap, pin_part}][kPropBank] = wins >= 1 ? 1.0 : 0.0;
                cx.frame_ov[{kTocPkMap, pin_part}] = pin_frame_for_mark(rv.mark, wins, wins >= 1);
                if (wins >= 1) {
                    cx.frame_ov[{kTocPkMap, mark_part}] = mark_frame_for_rival(rv.mark);
                } else if (rv.mark == 2) {
                    cx.frame_ov[{kTocPkMap, mark_part}] = 0x16u;
                } else {
                    cx.ov[{kTocPkMap, mark_part}][kPropAlpha] = 0.0;
                }
            }
        }
        // Count unbeaten class-0 rivals on this course for text #85 (msg 0xE8D).
        int unbeaten = 0;
        for (int id = 0; id < RivalTable::kCount; ++id) {
            if (rivals.rival(id).course == st.course && RivalTable::wins(save, id) == 0 && RivalTable::status(save, id) != 0) ++unbeaten;
        }
        if (unbeaten == 0) cx.ov[{kTocPkMap, 85}][kPropAlpha] = 0.0;
        kit.walk(cx, kTocPkMap, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (unbeaten > 0) {
            TestRunArt::Boxes boxes;
            TestRunArt::collect_boxes(kit, kTocPkMap, -1, 0.0, 0.0, boxes);
            InfoText::put(kit, cx, kTocPkMap, 85, 0.0, 0.0, InfoText::message(kit, 0xE8Du, {unbeaten}), InfoText::font_of(kit, kTocPkMap, 85));
        }

        kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        kit.cp_text(cx);
        draw_help(kit, cx, 0xE8Eu, false);
        const int fade = st.a128(L);
        if (fade > 0) kit.emit_black(cx, fade);
        return;
    }

    // Card view (states 1, 2, 3, 6, 0xF) drawn over the 3D scene.
    const bool on_card = (st.state == ParkingState::State::kCard || st.state == ParkingState::State::kCard2);
    const int rid = st.current_rival(save);
    const int64_t cc = std::max<int64_t>(L - st.card_first, 0);
    kit.play_seq(cx, kTocPkCard, kSeqPkCardIn, cc, false);
    const bool sliding = on_card && st.slot_step != 0 && st.slot_move >= 0 && L - st.slot_move < kLenPkCardSlide;
    const int slide_seq = st.slot_step > 0 ? kSeqPkCardRight : kSeqPkCardLeft;
    if (sliding) kit.play_seq(cx, kTocPkCard, slide_seq, L - st.slot_move, false);

    // Card 19526: copy A is the card shown, or the one that leaves while the card of the next slot (copy B) comes in. An empty slot has none.
    const int card_a = sliding ? parked_rival_at(save, st.area, st.slot_prev) : rid, card_b = sliding ? rid : -1;
    if (card_a >= 0 || card_b >= 0) {
        const size_t from = cx.out->size();
        cx.ov[{kTocPkCard, 24}][kPropAlpha] = (on_card && !sliding) ? 1.0 : 0.0;
        for (uint32_t copy = 0; copy < 2; ++copy) {
            const int id = copy == 0 ? card_a : card_b;
            if (id < 0) {
                cx.ov[{kTocPkCard, 22 + copy}][kPropAlpha] = 0.0;
                continue;
            }
            cx.ov[{kTocPkCard, 12 + 5 * copy}][kPropAlpha] = 0.0;  // sponsor tag hidden for class 0
            cx.ov[{kTocPkCard, 13 + 5 * copy}][kPropAlpha] = RivalTable::wins(save, id) >= 1 ? 1.0 : 0.0;
            cx.frame_ov[{kTocPkCard, 14 + 5 * copy}] = battle_badge_frame(rivals.rival(id).battle);
        }
        kit.walk(cx, kTocPkCard, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

        TestRunArt::Boxes boxes;
        TestRunArt::collect_boxes(kit, kTocPkCard, -1, 0.0, 0.0, boxes);
        for (uint32_t copy = 0; copy < 2; ++copy) {
            const int id = copy == 0 ? card_a : card_b;
            if (id < 0) continue;
            TestRunArt::Boxes at = boxes;
            if (sliding) {
                const auto& seq = kit.seqs_.at(slide_seq);
                const int64_t k = L - st.slot_move;
                const double base = kit.node_default(kTocPkCard, 25, kPropX);
                double dx = seq.value(25, kPropX, k, base) - base;
                if (copy == 1) dx += seq.value(11, kPropX, k, 0.0) - kit.node_default(kTocPkCard, 11, kPropX);
                for (auto& [part, xy] : at) xy.first += dx;
            }
            const uint32_t t = 5 * copy;
            const RivalStake stake = rival_stake(save, rivals, id);
            put_text(kit, cx, kTocPkCard, at, 2 + t, 0x43Fu + static_cast<uint32_t>(id));
            put_text(kit, cx, kTocPkCard, at, 3 + t, 0x6C0u + static_cast<uint32_t>(id));
            if (stake.type == 4 || stake.type == 5) {
                draw_text_line(kit, cx, kTocPkCard, at, 4 + t, cp_codes(stake.value), kLabelFont);
            } else if (stake.type == 1) {
                put_text(kit, cx, kTocPkCard, at, 4 + t, 0x401u);
            }
        }
        if (sliding) InfoText::cut(*cx.out, from, kCardX0, kCardX1, true);
    }

    if (rid >= 0 && !sliding) {
        const auto& rv = rivals.rival(rid);
        const int wins = RivalTable::wins(save, rid);

        // Team emblem + members when mark 1 or 2 (parking.md 3.2).
        const int leader = (rv.mark == 1 || rv.mark == 2) ? find_team_leader(rivals, rv.team) : -1;
        if (leader >= 0 && RivalTable::wins(save, leader) == 0) {   // only while the leader is unbeaten
            kit.play_seq(cx, kTocPkEmblem, kSeqPkMarkIn, cc, false);
            cx.frame_ov[{kTocPkEmblem, 0}] = static_cast<uint32_t>(std::max(0, rv.team));
            kit.walk(cx, kTocPkEmblem, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
            kit.play_seq(cx, kTocPkTeam, kSeqPkTeamIn, cc, false);
            // Up to four members in the order of their numbers, each with a tag once beaten (GUESS: the leader is one of the rows).
            uint32_t row = 0;
            std::array<int, 4> members{-1, -1, -1, -1};
            for (int id = 0; id < RivalTable::kCount && row < members.size(); ++id) {
                if (rivals.rival(id).team == rv.team && (rivals.rival(id).mark == 1 || rivals.rival(id).mark == 2)) members[row++] = id;
            }
            for (uint32_t i = 0; i < members.size(); ++i) {
                if (members[i] < 0 || RivalTable::wins(save, members[i]) == 0) cx.ov[{kTocPkTeam, 7u + i}][kPropAlpha] = 0.0;
            }
            kit.walk(cx, kTocPkTeam, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
            TestRunArt::Boxes mboxes;
            TestRunArt::collect_boxes(kit, kTocPkTeam, -1, 0.0, 0.0, mboxes);
            put_text(kit, cx, kTocPkTeam, mboxes, 34, 0x8F9u + static_cast<uint32_t>(std::max(0, rv.team)));
            for (uint32_t i = 0; i < members.size(); ++i) {
                if (members[i] >= 0) put_text(kit, cx, kTocPkTeam, mboxes, i, 0x43Fu + static_cast<uint32_t>(members[i]));
            }
        }

        // Talk silhouette + balloon (19445) in states 3, 6, 0xF (parking.md 3.3).
        if (st.state == ParkingState::State::kTalk || st.state == ParkingState::State::kSubmenu ||
            st.state == ParkingState::State::kProfile || st.state == ParkingState::State::kShiftAssist) {
            const bool leaving = st.exit_at >= 0 && (st.state == ParkingState::State::kTalk ||
                                                     (st.state == ParkingState::State::kSubmenu && st.exit_to == ParkingState::State::kCard));
            kit.play_seq(cx, kTocPkTalk, leaving ? kSeqPkTalkOut : kSeqPkTalkIn,
                         leaving ? (L - st.exit_at) : std::max<int64_t>(L - st.talk_first, 0), false);
            const uint8_t* raw = rivals.raw_row(rid);
            if (raw) cx.frame_ov[{kTocPkTalk, 2}] = static_cast<uint32_t>(raw[0x17C]) + 1u;
            kit.walk(cx, kTocPkTalk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
            if (!leaving && L >= st.talk_first + 10) {
                TestRunArt::Boxes tboxes;
                TestRunArt::collect_boxes(kit, kTocPkTalk, -1, 0.0, 0.0, tboxes);
                const uint32_t talk_msg = (wins >= 1 ? 0x17EBu : 0x1683u) + static_cast<uint32_t>(rid);
                if (st.state != ParkingState::State::kProfile) put_text(kit, cx, kTocPkTalk, tboxes, 0, talk_msg);
            }
        }

        // Mark banner 19536 (marks 2..0xF).
        if (rv.mark >= 2 && rv.mark <= 0xF) {
            kit.play_seq(cx, kTocPkMark, kSeqPkMarkIn, cc, false);
            cx.frame_ov[{kTocPkMark, 0}] = mark_banner_frame(rv.mark);
            kit.walk(cx, kTocPkMark, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        }
    }

    // Area bar 19527.
    cx.frame_ov[{kTocPkAreaBar, 5}] = static_cast<uint32_t>(st.course) + 4u;
    for (uint32_t p : {6u, 7u, 8u}) {
        if (!on_card) cx.ov[{kTocPkAreaBar, p}][kPropAlpha] = 0.0;
    }
    for (uint32_t a = 0; a < 5; ++a) {
        if (!on_card || static_cast<int>(a) != st.area) cx.ov[{kTocPkAreaBar, a}][kPropAlpha] = 0.0;
    }
    kit.walk(cx, kTocPkAreaBar, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    if (on_card && rid < 0) cx.ov[{kTocHelp, 1}][kPropBank] = 2.0;   // OK is off at an empty slot
    // Without a message the help bar is the narrow one; SELECT / SHORT CUT MENU is off in the talk and under the question.
    if (st.state != ParkingState::State::kSubmenu) draw_help(kit, cx, 0, st.state == ParkingState::State::kShiftAssist || st.state == ParkingState::State::kTalk);

    if ((st.state == ParkingState::State::kData || st.state == ParkingState::State::kProfile) && rid >= 0) rival_sheet(kit, cx, st, save, rivals, rid);

    // Submenu 19532 (state 6).
    if (st.state == ParkingState::State::kSubmenu || st.state == ParkingState::State::kShiftAssist) {
        // The menu is gone under the question (SEEN gp1 4300); that it leaves while the question opens is a GUESS.
        const bool asked = st.state == ParkingState::State::kShiftAssist, leaving = asked || st.exit_at >= 0 || st.info_at >= 0;
        const int64_t left = asked ? st.popup_first : st.info_at >= 0 ? st.info_at : st.exit_at;
        kit.play_seq(cx, kTocPkSub, leaving ? kSeqPkSubOut : kSeqPkSubIn,
                     leaving ? std::max<int64_t>(L - left, 0) : std::max<int64_t>(L - st.sub_first, 0), false);
        for (uint32_t i = 0; i < 3; ++i) {
            if (((st.submenu_mask >> i) & 1u) == 0) cx.ov[{kTocPkSub, 2u + i}][kPropAlpha] = kDisabledAlpha;
            cx.ov[{kTocPkSub, 5u + i}][kPropAlpha] = 0.0;   // cursor
        }
        const bool open = !leaving && st.state == ParkingState::State::kSubmenu && L >= st.input_from();
        if (open) {
            const int64_t bk = std::max<int64_t>(L - st.blink_origin, 0) % kBlinkPeriod;
            cx.ov[{kTocPkSub, 5u + static_cast<uint32_t>(st.submenu)}][kPropAlpha] =
                kit.seqs_.at(kSeqBlink).value(0, kPropAlpha, bk, 1.0);
        }
        kit.walk(cx, kTocPkSub, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (open) {
            TestRunArt::Boxes sboxes;
            TestRunArt::collect_boxes(kit, kTocPkSub, -1, 0.0, 0.0, sboxes);
            TestRunArt::text_at(kit, cx, kTocPkSub, sboxes, 11, 0xE8Fu + static_cast<uint32_t>(st.submenu), kLabelFont);
        }
        if (st.state == ParkingState::State::kSubmenu) draw_help(kit, cx, 0xE92u + static_cast<uint32_t>(st.submenu), false);
    }

    // Shift assist dialog 19307 (state 0xF).
    if (st.state == ParkingState::State::kShiftAssist) {
        const bool closing = st.exit_at >= 0;
        const int64_t pc = closing ? (L - st.exit_at) : std::max<int64_t>(L - st.popup_first, 0);
        kit.play_seq(cx, kTocPopup, closing ? kSeqPopupClose : kSeqPopupOpen, pc, false);
        const int cursor_row = 1 - st.assist;  // 0 YES, 1 NO
        const int64_t bk = std::max<int64_t>(L - st.blink_origin, 0) % kBlinkPeriod;
        const double gold = (closing || pc < kLenPkPopupIn) ? 0.0
            : kit.seqs_.at(kSeqPopupOpen).value(38, kPropAlpha, pc, 1.0) * kit.seqs_.at(kSeqBlink).value(0, kPropAlpha, bk, 1.0);
        cx.ov[{kTocPopup, 8}][kPropAlpha] = (cursor_row == 0) ? gold : 0.0;
        cx.ov[{kTocPopup, 9}][kPropAlpha] = (cursor_row == 1) ? gold : 0.0;
        kit.walk(cx, kTocPopup, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (!closing && pc >= kLenPkPopupIn) {
            TestRunArt::Boxes pboxes;
            TestRunArt::collect_boxes(kit, kTocPopup, -1, 0.0, 0.0, pboxes);
            TestRunArt::text_at(kit, cx, kTocPopup, pboxes, 0, 0x2C7u, kLabelFont);
            TestRunArt::text_at(kit, cx, kTocPopup, pboxes, 1, 0x2C8u, kLabelFont);
            TestRunArt::question(kit, cx, kTocPopup, pboxes, 0x343u);
        }
    }

    kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    kit.cp_text(cx);

    const int fade = st.a128(L);
    if (fade > 0) kit.emit_black(cx, fade);
}

}  // namespace garage
