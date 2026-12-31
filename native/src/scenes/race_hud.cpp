#include "scenes/race_hud.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "formats/car_db.h"
#include "formats/tim2.h"
#include "formats/toc.h"
#include "scenes/mode_select_art.h"
#include "scenes/test_run_art.h"

namespace race {
namespace {

constexpr uint32_t kTocHud = 19190;
constexpr uint32_t kTocCountdown = 19191;
constexpr uint32_t kTocLabel = 19272;
constexpr uint32_t kTocVersusWords = 19293;   // the countdown with the words of VS BATTLE, for a whole picture (its replay)
constexpr uint32_t kTocPoints = 19291;      // CA ATTACK: TOTAL POINT, REST THE CAP, PLAYER'S TIME
constexpr uint32_t kTocCap = 19269;         // the counter of a cap, the words beside the car
constexpr uint32_t kTocBattlePoints = 19195;   // CA battle: TOTAL POINT, CLEAR POINT, REST THE CAP, CLEAR TIME, PLAYER'S TIME
constexpr uint32_t kTocBattleTimes = 19199;    // TA battle: car, CLEAR TIME, PLAYER'S TIME
constexpr uint32_t kTocNextCap = 19196;        // test of kind 6: NEXT CAP CLEAR POINT, REST THE CAP (FUN_001F2880)
constexpr uint32_t kTocSpTimes = 19200;        // race of kind 5: SP bar, CLEAR TIME, PLAYER'S TIME
constexpr uint32_t kTocTourTimes = 19205;      // RECORD TOUR (FUN_001EFDE0)
constexpr uint32_t kTocRecordTimes = 19204;    // TA of RECORD CHALLENGE (FUN_001F02B0)
constexpr uint32_t kTocRecordPoints = 19203;   // CA of RECORD CHALLENGE (FUN_001F0F80)
constexpr uint32_t kTocGymCa = 19201;          // GYMKHANA CA panel
constexpr uint32_t kTocGymTa = 19202;          // GYMKHANA TA panel
constexpr uint32_t kTocLabelTime = 19292;   // the same with PLAYER'S TIME
constexpr uint32_t kTocArrow = 19193;
constexpr uint32_t kTocHudMotion = 19077;
constexpr uint32_t kTocWrongWay = 19192, kTocPause = 19243, kTocPauseSix = 19244, kTocPauseVersus = 19245, kTocPauseVersusReplay = 19246;
constexpr uint32_t kTocTachFace = 19111, kTocTachFaceLow = 19123;   // type 4..15; type 1..3
constexpr uint32_t kTocBoostFace = 19101;
constexpr uint32_t kTocSpeedFace = 19103;
constexpr uint32_t kTocPlan = 19247, kTocPlanPictures = 19078, kTocGymRouteBase = 19079;
constexpr int kSeqCountdown = 27;
constexpr int kSeqWrongWay = 0x1C, kSeqPauseIn = 0x1F, kSeqPauseOut = 0x20, kSeqPauseSix = 3, kSeqPauseVersus = 6, kSeqPauseVersusReplay = 8, kSeqSquareMusic = 0x21, kSeqSquareEffects = 0x24, kSeqMark = 0x29;

constexpr int kPropX = 2;
constexpr int kPropY = 3;
constexpr int kPropSy = 13;
constexpr int kPropSx = 12;   // HomeArt prop 12 = scale x (was 4, which is not the scale: the TIRE / BRAKE overlays stayed full width)
constexpr int kPropRot = 14;
constexpr int kPropAlpha = 15;
constexpr int kPropBank = 23;
constexpr int kLabelFont = 3;              // narrow font 19067
constexpr int kLabelBank = 3;
constexpr int kPitchSmall = 10;

bool load_tim2_tex(Renderer& r, const BuildToc& toc, const IFileSource& game, uint32_t id, GpuTexture& out, std::string& err, size_t k = 0) {
    std::vector<uint8_t> data;
    if (!toc.read_entry(game, id, data, err)) return false;
    std::vector<Tim2Picture> pics;
    if (!tim2_parse(data, pics, err) || pics.size() <= k) {
        if (err.empty()) err = "no TIM2 picture in TOC " + std::to_string(id);
        return false;
    }
    std::vector<uint8_t> rgba, alpha_raw;
    if (!tim2_decode_rgba(data, pics[k], rgba, err, &alpha_raw)) return false;
    // GsBatch blends with GS alpha (128 = 1.0x); replace 0..255 alpha with raw GS alpha.
    if (alpha_raw.size() * 4 == rgba.size()) {
        for (size_t i = 0; i < alpha_raw.size(); ++i) rgba[4 * i + 3] = alpha_raw[i];
    }
    return r.create_texture(pics[k].width, pics[k].height, rgba.data(), out, err);
}

uint32_t gear_frame(int gear) {
    if (gear < 0) return 18;    // R
    if (gear == 0) return 17;   // N
    if (gear == 9) return 16;   // D: a car without gears
    if (gear >= 1 && gear <= 8) return static_cast<uint32_t>(7 + gear);
    return 17;
}

}  // namespace

double step_meter(double prev_deg, double in, double lo, double hi, double min_deg, double max_deg, double step_deg) {
    double a = min_deg + (max_deg - min_deg) * (in - lo) / (hi - lo);
    if (a > prev_deg + step_deg) a = prev_deg + step_deg;
    else if (a < prev_deg - step_deg) a = prev_deg - step_deg;
    return std::clamp(a, min_deg, max_deg);
}

double tach_max_rpm(int tach_type) {
    static constexpr double kMax[5] = {7500.0, 8000.0, 9000.0, 10000.0, 11000.0};
    return kMax[tach_type >= 4 && tach_type <= 15 ? (tach_type - 1) / 3 : 0];
}

double speed_dial_max(int speed_dial) {
    return speed_dial == 4 ? 250.0 : speed_dial == 3 ? 230.0 : speed_dial == 2 ? 210.0 : 180.0;
}

bool RaceHud::load(Renderer& r, const IFileSource& game, home::HomeArt& kit, int tach_type, int speed_dial, bool plan, std::string& err, int gym_level) {
    if (loaded_) return true;
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : {kTocHud, kTocCountdown, kTocLabel, kTocLabelTime, kTocPoints, kTocBattlePoints, kTocBattleTimes, kTocSpTimes, kTocRecordTimes, kTocRecordPoints, kTocTourTimes, kTocNextCap, kTocGymCa, kTocGymTa, kTocCap, kTocArrow, kTocWrongWay, kTocPause, kTocPauseSix, kTocPauseVersus, kTocPauseVersusReplay, kTocPlan}) {
        if (id == kTocPlan && !plan) continue;
        if (kit.pk_.count(id) == 0) {
            std::vector<uint8_t> data;
            if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
                err = "race HUD package " + std::to_string(id) + ": " + err;
                return false;
            }
        }
    }
    {
        std::vector<uint8_t> mdata;
        if (!toc.read_entry(game, kTocHudMotion, mdata, err) || !modesel::parse_motion_bank(mdata, hud_seqs_)) {
            err = "race HUD motion bank " + std::to_string(kTocHudMotion) + ": " + err;
            return false;
        }
    }
    // Night races use the lit faces: tachometer + 15, boost + 1 (FUN_001FE500).
    const auto drop = [&] {
        for (int i = 0; i < 2; ++i) {
            r.release_texture(tach_tex_[i]);
            r.release_texture(boost_tex_[i]);
            r.release_texture(speed_tex_[i]);
        }
        for (GpuTexture& t : plan_tex_) r.release_texture(t);
        for (GpuTexture& t : route_tex_) r.release_texture(t);
        route_tex_.clear();
    };
    const uint32_t tach_face = tach_type >= 4 && tach_type <= 15 ? kTocTachFace + static_cast<uint32_t>(tach_type - 4)
                                                                 : kTocTachFaceLow + static_cast<uint32_t>(tach_type == 2 || tach_type == 3 ? tach_type - 1 : 0);
    const uint32_t speed_face = kTocSpeedFace + static_cast<uint32_t>(speed_dial >= 2 && speed_dial <= 4 ? speed_dial - 1 : 0);
    for (uint32_t i = 0; i < 2; ++i) {
        if (!load_tim2_tex(r, toc, game, tach_face + 15 * i, tach_tex_[i], err) || !load_tim2_tex(r, toc, game, speed_face + 4 * i, speed_tex_[i], err) || !load_tim2_tex(r, toc, game, kTocBoostFace + i, boost_tex_[i], err)) {
            drop();
            return false;
        }
    }
    for (size_t i = 0; plan && i < plan_tex_.size(); ++i) {
        if (!load_tim2_tex(r, toc, game, kTocPlanPictures, plan_tex_[i], err, i)) {
            drop();
            return false;
        }
    }
    if (plan && gym_level >= 0 && gym_level < 10) {
        std::vector<uint8_t> rdata;
        if (toc.read_entry(game, kTocGymRouteBase + static_cast<uint32_t>(gym_level), rdata, err)) {
            std::vector<Tim2Picture> pics;
            if (tim2_parse(rdata, pics, err)) {
                route_tex_.resize(pics.size());
                for (size_t i = 0; i < pics.size(); ++i) {
                    std::vector<uint8_t> rgba, alpha_raw;
                    if (tim2_decode_rgba(rdata, pics[i], rgba, err, &alpha_raw)) {
                        if (alpha_raw.size() * 4 == rgba.size()) {
                            for (size_t k = 0; k < alpha_raw.size(); ++k) rgba[4 * k + 3] = alpha_raw[k];
                        }
                        if (!r.create_texture(pics[i].width, pics[i].height, rgba.data(), route_tex_[i], err)) {
                            drop();
                            return false;
                        }
                    }
                }
            }
        }
        err.clear();
    }
    car_model_ = static_cast<uint32_t>(kit.save().car_model());
    if (!cardb::maker_id_of_car(game, car_model_, maker_id_, err)) {
        drop();
        return false;
    }
    {   // AGAIN is only in the messages of the race
        constexpr uint32_t kTocRaceMessages = 19076, kMsgAgain = 983;
        BuildToc toc;
        std::vector<uint8_t> data;
        UiMessages msgs;
        if (!toc.load(game, err) || !toc.read_entry(game, kTocRaceMessages, data, err) || !msgs.load(data, err) || msgs.count() <= kMsgAgain) {
            drop();
            return false;
        }
        again_.clear();
        for (uint16_t c : msgs.message(kMsgAgain))
            if (c < 0xFFF0) again_.push_back(c);
    }
    loaded_ = true;
    return true;
}

void RaceHud::unload(Renderer& r) {
    if (!loaded_) return;
    for (int i = 0; i < 2; ++i) {
        r.release_texture(tach_tex_[i]);
        r.release_texture(boost_tex_[i]);
        r.release_texture(speed_tex_[i]);
    }
    for (GpuTexture& t : plan_tex_) r.release_texture(t);
    for (GpuTexture& t : route_tex_) r.release_texture(t);
    route_tex_.clear();
    loaded_ = false;
}

void RaceHud::draw_mirror_frame(const home::HomeArt& kit, const GpuTexture& fb, std::vector<GsDraw>& out) const {
    if (!loaded_) return;
    home::HomeArt::Ctx cx;
    cx.fb = &fb;
    cx.out = &out;
    for (uint32_t p = 1; p < 4; ++p) cx.ov[{kTocHud, p}][kPropRot] = p == 1 ? 180.0 : p == 2 ? 90.0 : 270.0;   // rotation stored in the parts
    kit.walk(cx, kTocHud, 0, 192.0, 72.0, 1.0, 1.0, 1.0, false);
}

void RaceHud::draw(const home::HomeArt& kit, const HudState& st, const GpuTexture& fb, std::vector<GsDraw>& out, bool battle) const {
    if (!loaded_) return;
    home::HomeArt::Ctx cx;
    cx.fb = &fb;
    cx.out = &out;

    // A car without a turbo has no boost meter.
    if (!st.has_boost) for (uint32_t p : {10u, 19u, 21u, 24u, 27u, 29u}) cx.ov[{kTocHud, p}][kPropAlpha] = 0.0;

    // 1. Shadows (group 6 of 19190: tach shadow at centre (552, 336), boost shadow at (456, 248)).
    // The view from the seat has its own groups: 5 shadows, 3 needles, 1 digits and hubs, 0 the frame of the mirror.
    if (st.mirror) draw_mirror_frame(kit, fb, out);
    if (st.meter) {
        kit.walk(cx, kTocHud, st.seat ? 5 : 6, 0.0, 0.0, 1.0, 1.0, 1.0, false);

        // 2. Dial face textures (tach 112x112 centred at (552, 336); 19101 boost 64x64 at (456, 248)).
        // Drawn as prim=6 GS sprites (tach before boost, oracle order), field stage.
        const int rgba_white[4] = {128, 128, 128, 128};
        const GpuTexture &tach = tach_tex_[st.night], &boost = boost_tex_[st.night];
        const double uv_tach[4] = {0.0, 0.0, static_cast<double>(tach.w), static_cast<double>(tach.h)};
        const double uv_boost[4] = {0.0, 0.0, static_cast<double>(boost.w), static_cast<double>(boost.h)};
        if (st.seat) {
            const GpuTexture& speed = speed_tex_[st.night];
            const double uv[4] = {0.0, 0.0, static_cast<double>(speed.w), static_cast<double>(speed.h)};
            kit.emit_quad(cx, true, &speed, 216.0, 312.0, 216.0 + speed.w, 312.0 + speed.h, uv, rgba_white);
        }
        const double tach_x = st.seat ? 304.0 : 496.0, tach_y = st.seat ? 312.0 : 280.0, boost_x = st.seat ? 156.0 : 456.0, boost_y = st.seat ? 362.0 : 248.0;
        kit.emit_quad(cx, true, &tach, tach_x, tach_y, tach_x + 112.0, tach_y + 112.0,
                      uv_tach, rgba_white);
        if (st.has_boost) kit.emit_quad(cx, true, &boost, boost_x, boost_y, boost_x + boost.w, boost_y + boost.h,
                      uv_boost, rgba_white);

        // 3. Needles (19190 group 4: part 24 boost, part 25 tach, after group 6 shadows and before group 2 hub/digits).
        // FIT from oracle frames: best-fit pivot is (-1, -1) px from node origin (488, 280) / (552, 336),
        // which matches HomeArt::emit_shape's (x - 0.5, y + dy) convention.
        cx.ov[{kTocHud, st.seat ? 21u : 24u}][kPropRot] = st.boost_deg;
        cx.ov[{kTocHud, st.seat ? 23u : 25u}][kPropRot] = st.tach_deg;
        cx.ov[{kTocHud, 22}][kPropRot] = st.speed_deg;
        kit.walk(cx, kTocHud, st.seat ? 3 : 4, 0.0, 0.0, 1.0, 1.0, 1.0, true);

        // 4. Right gauge group 2 (19190): MT/AT, speed digits, gear, hubs, the warning lamp of the handbrake.
        const int spd = std::clamp(st.speed_kmh, 0, 999);
        cx.ov[{kTocHud, st.seat ? 9u : 18u}][kPropAlpha] = st.handbrake ? 1.0 : 0.0;
        const uint32_t g = st.seat ? 4u : 13u;   // the same five parts in both groups
        cx.frame_ov[{kTocHud, g}] = st.mt ? 20u : 19u;
        cx.ov[{kTocHud, g}][kPropBank] = (st.throttle == 1.0f) ? 1.0 : 0.0;
        cx.frame_ov[{kTocHud, g + 1}] = 21u + static_cast<uint32_t>(spd / 100);
        cx.frame_ov[{kTocHud, g + 2}] = 21u + static_cast<uint32_t>((spd / 10) % 10);
        cx.frame_ov[{kTocHud, g + 3}] = 21u + static_cast<uint32_t>(spd % 10);
        cx.frame_ov[{kTocHud, g + 4}] = gear_frame(st.gear);
        kit.walk(cx, kTocHud, st.seat ? 1 : 2, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    }

    // 5. TIRE / BRAKE label (19190 root part 39; hide other root groups, vertical gauge 40..44, and 37..38 consumption overlays at fraction 0).
    for (uint32_t p = 30; p <= 36; ++p) cx.ov[{kTocHud, p}][kPropAlpha] = 0.0;
    for (uint32_t p = 40; p <= 44; ++p) cx.ov[{kTocHud, p}][kPropAlpha] = 0.0;
    const double tire_f = std::clamp(st.tire_frac, 0.0, 1.0);
    cx.ov[{kTocHud, 38}][kPropBank] = 0.0;
    cx.ov[{kTocHud, 38}][kPropSx] = 13.0 * tire_f;
    if (tire_f <= 0.0) cx.ov[{kTocHud, 38}][kPropAlpha] = 0.0;
    const double brake_f = std::clamp(st.brake_frac, 0.0, 1.0);
    cx.ov[{kTocHud, 37}][kPropBank] = 0.0;
    cx.ov[{kTocHud, 37}][kPropSx] = 13.0 * brake_f;
    if (brake_f <= 0.0) cx.ov[{kTocHud, 37}][kPropAlpha] = 0.0;
    if (!st.caution) {
        for (uint32_t p = 37; p <= 39; ++p) cx.ov[{kTocHud, p}][kPropAlpha] = 0.0;
    }
    kit.walk(cx, kTocHud, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);

    // 6. Top-left label (19272): car icon (prim=4) + TOC 19074 texts with narrow font 19067 (font 3, CLUT bank 3).
    // Hidden in a rival battle (19198 names replace it, go_pass.md 5.1).
    if (st.gym_level >= 0) {
        draw_gym_panel(kit, st, fb, out);
    } else if (st.caps) {
        draw_points_panel(kit, st, fb, battle, out);
        draw_points(kit, st, fb, out);
    } else if (st.sp >= 0.0) {
        const auto clock = [&](uint32_t part, int64_t value) {
            const int64_t t = std::clamp<int64_t>(value, 0, 99LL * 60000 + 59999);
            const int64_t m = t / 60000, s = t / 1000 % 60, ms = t % 1000;
            const int64_t d[7] = {m / 10, m % 10, s / 10, s % 10, ms / 100, ms / 10 % 10, ms % 10};
            for (uint32_t i = 0; i < 7; ++i) cx.frame_ov[{kTocSpTimes, part + i}] = 1u + static_cast<uint32_t>(d[i]);
        };
        clock(4, st.limit_ms);
        clock(17, st.time_ms);
        cx.ov[{kTocSpTimes, 0}][kPropSx] = 68.0 * st.sp;
        cx.ov[{kTocSpTimes, 1}][kPropSx] = 68.0 * (st.sp + st.sp_trail);
        kit.walk(cx, kTocSpTimes, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    } else if (st.tour) {
        constexpr int kRows = 4;
        const auto clock = [&](uint32_t part, int64_t value, uint32_t digits) {
            const int64_t t = std::clamp<int64_t>(value, 0, 99LL * 60000 + 59999);
            const int64_t m = t / 60000, s = t / 1000 % 60, ms = t % 1000;
            const int64_t d[7] = {m / 10, m % 10, s / 10, s % 10, ms / 100, ms / 10 % 10, ms % 10};
            for (uint32_t i = 0; i < 7; ++i) cx.frame_ov[{kTocTourTimes, part + i}] = digits + static_cast<uint32_t>(d[i]);
        };
        clock(0, st.time_ms, 0);
        clock(7, st.loss_ms, 0);
        cx.ov[{kTocTourTimes, 0x53u}][kPropAlpha] = 0.0;   // the sign of a negative time
        for (uint32_t i = 0, v = static_cast<uint32_t>(std::clamp(st.hits, 0, 999)); i < 3; ++i, v /= 10) cx.frame_ov[{kTocTourTimes, 0x10u - i}] = v % 10;
        const int n = static_cast<int>(st.sections.size()), first = std::max(n - kRows, 0);
        for (int i = 0; i < kRows; ++i) {   // from the bottom, the newest one on top; dashes for those to come
            cx.frame_ov[{kTocTourTimes, 0x42u - static_cast<uint32_t>(i)}] = 0x22u + static_cast<uint32_t>(first + i);
            const uint32_t at = 0x2Cu - static_cast<uint32_t>(i) * 7u;
            if (first + i < n) clock(at, st.sections[static_cast<size_t>(first + i)], 0x0D);
            else for (uint32_t p = 0; p < 7; ++p) cx.frame_ov[{kTocTourTimes, at + p}] = 0x17u;
        }
        cx.frame_ov[{kTocTourTimes, 0x52u}] = 28u + static_cast<uint32_t>(st.drive_icon);
        kit.walk(cx, kTocTourTimes, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
        const auto name = [&](uint32_t part, const std::vector<uint32_t>& codes) {
            std::vector<int> advs;
            for (uint32_t c : codes) advs.push_back(c < 100 ? kPitchSmall : 24);
            kit.line(cx, codes, advs, kit.box(kTocTourTimes, part), 24, 16, 0, kLabelFont, kLabelBank);
        };
        name(0x45, kit.msg(maker_id_));
        name(0x46, kit.msg(0x142u + car_model_));
        name(0x44, kit.msg(0x16u + car_model_));
    } else if (st.record) {
        const auto clock = [&](uint32_t part, int64_t value) {
            const int64_t t = std::clamp<int64_t>(value < 0 ? 99LL * 60000 + 59999 : value, 0, 99LL * 60000 + 59999);
            const int64_t m = t / 60000, s = t / 1000 % 60, ms = t % 1000;
            const int64_t d[7] = {m / 10, m % 10, s / 10, s % 10, ms / 100, ms / 10 % 10, ms % 10};
            for (uint32_t i = 0; i < 7; ++i) cx.frame_ov[{kTocRecordTimes, part + i}] = static_cast<uint32_t>(d[i]);
        };
        clock(25, st.best_ms);
        clock(32, std::max<int64_t>(st.time_ms, 0));
        clock(48, st.loss_ms);
        cx.ov[{kTocRecordTimes, 69}][kPropAlpha] = 0.0;   // the sign of a negative time
        if (st.check > 0) {   // the section that has just ended and the difference to the record
            cx.frame_ov[{kTocRecordTimes, 21}] = 26u + static_cast<uint32_t>(st.check);
            clock(6, st.check_ms);
            if (st.check_best) {
                const int64_t d = st.check_diff;
                const double bank = d > 0 ? 1.0 : d < 0 ? 2.0 : 0.0;
                clock(13, d < 0 ? -d : d);
                cx.frame_ov[{kTocRecordTimes, 20}] = d > 0 ? 11u : d < 0 ? 10u : 13u;
                for (uint32_t p = 13; p <= 20; ++p) cx.ov[{kTocRecordTimes, p}][kPropBank] = bank;
                for (uint32_t p = 3; p <= 5; ++p) cx.ov[{kTocRecordTimes, p}][kPropBank] = bank;
                cx.ov[{kTocRecordTimes, 23}][kPropX] = -148.0;
                cx.ov[{kTocRecordTimes, 22}][kPropX] = 0.0;
            } else {
                for (uint32_t p : {3u, 4u, 5u, 20u, 24u}) cx.ov[{kTocRecordTimes, p}][kPropAlpha] = 0.0;
                cx.ov[{kTocRecordTimes, 23}][kPropX] = -64.0;
                cx.ov[{kTocRecordTimes, 22}][kPropX] = 84.0;
            }
        } else {
            cx.ov[{kTocRecordTimes, 58}][kPropAlpha] = 0.0;
        }
        for (uint32_t i = 0, v = static_cast<uint32_t>(std::clamp(st.hits, 0, 999)); i < 3; ++i, v /= 10) cx.frame_ov[{kTocRecordTimes, 57 - i}] = v % 10;
        cx.frame_ov[{kTocRecordTimes, 67}] = 36u + static_cast<uint32_t>(st.drive_icon);
        kit.walk(cx, kTocRecordTimes, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
        const auto name = [&](uint32_t part, const std::vector<uint32_t>& codes) {
            std::vector<int> advs;
            for (uint32_t c : codes) advs.push_back(c < 100 ? kPitchSmall : 24);
            kit.line(cx, codes, advs, kit.box(kTocRecordTimes, part), 24, 16, 0, kLabelFont, kLabelBank);
        };
        name(59, kit.msg(maker_id_));
        name(60, kit.msg(0x142u + car_model_));
        name(61, kit.msg(0x16u + car_model_));
    } else if (!battle || st.limit_ms >= 0) {
        const bool timed = st.time_ms >= 0, target = st.limit_ms >= 0;   // 19199: FUN_001F3510
        const uint32_t label = target ? kTocBattleTimes : timed ? kTocLabelTime : kTocLabel, first = target ? 20u : timed ? 10u : 0u;
        if (timed) {
            const auto clock = [&](uint32_t part, int64_t value) {
                const int64_t t = std::min<int64_t>(value, 99LL * 60000 + 59999);
                const int64_t m = t / 60000, s = t / 1000 % 60, ms = t % 1000;
                const int64_t d[7] = {m / 10, m % 10, s / 10, s % 10, ms / 100, ms / 10 % 10, ms % 10};
                for (uint32_t i = 0; i < 7; ++i) cx.frame_ov[{label, part + i}] = static_cast<uint32_t>(d[i]);
            };
            if (target) clock(0, st.limit_ms);
            clock(target ? 7 : 0, st.time_ms);
            cx.frame_ov[{label, target ? 26u : 15u}] = 12u + static_cast<uint32_t>(st.drive_icon);
        } else {
            cx.frame_ov[{label, 3}] = 11u + static_cast<uint32_t>(st.drive_icon);
        }
        kit.walk(cx, label, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
        auto draw_label = [&](uint32_t part, const std::vector<uint32_t>& codes) {
            std::vector<int> advs;
            for (uint32_t c : codes) advs.push_back(c < 100 ? kPitchSmall : 24);
            kit.line(cx, codes, advs, kit.box(label, first + part), 24, 16, 0, kLabelFont, kLabelBank);
        };
        draw_label(1, kit.msg(maker_id_));
        draw_label(0, kit.msg(0x16u + car_model_));
        draw_label(2, kit.msg(0x142u + car_model_));
    }

    if (st.plan && plan_tex_[0].tex) draw_plan(kit, st, fb, out);
    if (st.corner_arrows) draw_arrows(kit, st.arrows, fb, out);
    if (st.wrong_way >= 0) draw_wrong_way(kit, st.wrong_way, fb, out);
}

// GYMKHANA top panels (19202 TA, 19201 CA; FUN_001FD860 table 0x3D6140, gymkhana.md 4.2).
// Digits start at frame 1 (19202) and 13 (19201), the large ones of 19201 at 0.
void RaceHud::draw_gym_panel(const home::HomeArt& kit, const HudState& st, const GpuTexture& fb, std::vector<GsDraw>& out) const {
    home::HomeArt::Ctx cx;
    cx.fb = &fb;
    cx.out = &out;
    const uint32_t pk = st.gym_ca ? kTocGymCa : kTocGymTa;
    const auto digits = [&](uint32_t last, uint32_t count, int value, uint32_t frame, bool zeros) {
        for (uint32_t i = 0; i < count; ++i, value /= 10) {
            cx.frame_ov[{pk, last - i}] = frame + static_cast<uint32_t>(value % 10);
            if (i > 0 && value == 0 && !zeros) cx.ov[{pk, last - i}][kPropAlpha] = 0.0;
        }
    };
    const auto clock = [&](uint32_t first, int64_t value, uint32_t frame) {
        const int64_t t = std::clamp<int64_t>(value, 0, 99LL * 60000 + 59999);
        digits(first + 1, 2, static_cast<int>(t / 60000), frame, true);
        digits(first + 3, 2, static_cast<int>(t / 1000 % 60), frame, true);
        digits(first + 6, 3, static_cast<int>(t % 1000), frame, true);
    };
    const int lv = std::clamp(st.gym_level + 1, 1, 99);
    if (st.gym_ca) {
        // 19201: g0 (p0..p5) target points, g6 (p31..p36) total points, g2 (p14..p15) level, g1 (p6..p12) limit time, g3 (p16..p22) player time.
        digits(5, 6, st.target_points, 0, false);
        digits(36, 6, st.gym_points, 0, false);
        digits(15, 2, lv, 13, true);
        if (st.limit_ms >= 0) clock(6, st.limit_ms, 13);
        if (st.time_ms >= 0) clock(16, st.time_ms, 13);
    } else {
        // 19202: g0 (p1..p2) level, g1 (p3..p9) 1ST time, g2 (p10..p16) player time.
        digits(2, 2, lv, 1, true);
        if (st.limit_ms >= 0) clock(3, st.limit_ms, 1);
        if (st.time_ms >= 0) clock(10, st.time_ms, 1);
    }
    kit.walk(cx, pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    if (st.gym_ca) return;
    const auto name = [&](uint32_t part, const std::vector<uint32_t>& codes) {
        std::vector<int> advs;
        for (uint32_t c : codes) advs.push_back(c < 100 ? kPitchSmall : 24);
        kit.line(cx, codes, advs, kit.box(pk, part), 24, 16, 0, kLabelFont, kLabelBank);
    };
    name(24, kit.msg(maker_id_));
    name(23, kit.msg(0x16u + car_model_));
    name(25, kit.msg(0x142u + car_model_));
}

// The panel of CA ATTACK, or that of a CA battle (FUN_001F30D0).
void RaceHud::draw_points_panel(const home::HomeArt& kit, const HudState& st, const GpuTexture& fb, bool battle, std::vector<GsDraw>& out) const {
    home::HomeArt::Ctx cx;
    cx.fb = &fb;
    cx.out = &out;
    const auto digits = [&](uint32_t toc, uint32_t last, uint32_t count, int value, uint32_t frame, bool zeros) {
        for (uint32_t i = 0; i < count; ++i, value /= 10) {
            cx.frame_ov[{toc, last - i}] = frame + static_cast<uint32_t>(value % 10);
            if (i > 0 && value == 0 && !zeros) cx.ov[{toc, last - i}][kPropAlpha] = 0.0;
        }
    };
    const auto clock = [&](uint32_t toc, uint32_t first, int64_t value, uint32_t frame) {
        const int64_t t = std::clamp<int64_t>(value, 0, 99LL * 60000 + 59999);
        digits(toc, first + 1, 2, static_cast<int>(t / 60000), frame, true);
        digits(toc, first + 3, 2, static_cast<int>(t / 1000 % 60), frame, true);
        digits(toc, first + 6, 3, static_cast<int>(t % 1000), frame, true);
    };
    if (st.next_cap >= 0) {
        digits(kTocNextCap, 5, 6, st.next_cap, 3, false);
        digits(kTocNextCap, 8, 2, st.ca.rest, 14, true);
        kit.walk(cx, kTocNextCap, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
        return;
    }
    if (st.record) {
        constexpr uint32_t pk = kTocRecordPoints;
        digits(pk, 43, 6, st.ca.total, 0, false);
        digits(pk, 23, 6, st.best_points, 0, false);
        digits(pk, 37, 2, st.ca.rest, 12, true);
        clock(pk, 26, st.time_ms, 12);
        if (st.check > 0) {
            cx.frame_ov[{pk, 13}] = 27u + static_cast<uint32_t>(st.check);
            digits(pk, 5, 6, static_cast<int>(st.check_ms), 12, false);
            if (st.check_best) {
                const int64_t d = st.check_diff;
                const double bank = d < 0 ? 1.0 : d > 0 ? 2.0 : 0.0;
                cx.frame_ov[{pk, 12}] = d < 0 ? 22u : d > 0 ? 23u : 25u;
                digits(pk, 11, 6, static_cast<int>(d < 0 ? -d : d), 12, false);
                for (uint32_t p : {6u, 7u, 8u, 9u, 10u, 11u, 12u, 15u}) cx.ov[{pk, p}][kPropBank] = bank;
                cx.ov[{pk, 16}][kPropX] = -128.0;
                cx.ov[{pk, 14}][kPropX] = -32.0;
            } else {
                for (uint32_t p : {12u, 15u, 17u}) cx.ov[{pk, p}][kPropAlpha] = 0.0;
                cx.ov[{pk, 16}][kPropX] = -48.0;
                cx.ov[{pk, 14}][kPropX] = 48.0;
            }
        } else {
            cx.ov[{pk, 44}][kPropAlpha] = 0.0;
        }
        kit.walk(cx, pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
        return;
    }
    if (battle) {
        digits(kTocBattlePoints, 35, 6, st.ca.total, 2, false);
        digits(kTocBattlePoints, 5, 6, st.target_points, 2, false);
        digits(kTocBattlePoints, 29, 2, st.ca.rest, 13, true);
        clock(kTocBattlePoints, 6, st.limit_ms, 13);
        clock(kTocBattlePoints, 15, st.time_ms, 13);
        kit.walk(cx, kTocBattlePoints, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
        return;
    }
    digits(kTocPoints, 18, 6, st.ca.total, 0, false);
    clock(kTocPoints, 1, st.time_ms, 11);
    digits(kTocPoints, 12, 2, st.ca.rest, 11, true);
    kit.walk(cx, kTocPoints, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
}

// The counter and the words of the points (FUN_001EEFA0; practice.md section 8).
void RaceHud::draw_points(const home::HomeArt& kit, const HudState& st, const GpuTexture& fb, std::vector<GsDraw>& out) const {
    home::HomeArt::Ctx cx;
    cx.fb = &fb;
    cx.out = &out;
    const auto digits = [&](uint32_t toc, uint32_t last, uint32_t count, int value, uint32_t frame, bool zeros) {
        for (uint32_t i = 0; i < count; ++i, value /= 10) {
            cx.frame_ov[{toc, last - i}] = frame + static_cast<uint32_t>(value % 10);
            if (i > 0 && value == 0 && !zeros) cx.ov[{toc, last - i}][kPropAlpha] = 0.0;
        }
    };
    using View = game::CaView;
    digits(kTocCap, 16, 5, st.ca.shown, 19, false);
    cx.frame_ov[{kTocCap, 2}] = cx.frame_ov[{kTocCap, 3}] = static_cast<uint32_t>(st.ca.praise);
    cx.frame_ov[{kTocCap, 4}] = 9;    // COMBO BONUS, two digits and "00"
    cx.frame_ov[{kTocCap, 10}] = 10;
    cx.frame_ov[{kTocCap, 5}] = 11u + static_cast<uint32_t>(st.ca.bonus / 10);
    cx.frame_ov[{kTocCap, 6}] = 11u + static_cast<uint32_t>(st.ca.bonus % 10);
    cx.frame_ov[{kTocCap, 7}] = cx.frame_ov[{kTocCap, 8}] = 11;
    cx.frame_ov[{kTocCap, 11}] = 18;
    static constexpr int kSeq[View::kSlots] = {7, 8, 9, 10, 11, 12};
    for (int s = 0; s < View::kSlots; ++s) {
        const auto it = hud_seqs_.find(kSeq[s]);
        if (it == hud_seqs_.end()) continue;
        for (const modesel::MotionTrack& tr : it->second.tracks) {
            const int prop = static_cast<int>(tr.prop);
            const double v = it->second.value_bezier(tr.obj, tr.prop, st.ca.at[s], kit.node_default(kTocCap, tr.obj, prop));
            cx.ov[{kTocCap, tr.obj}][prop] = prop == kPropBank ? std::floor(v) : prop == kPropAlpha ? std::clamp(v, 0.0, 1.0) : v;
        }
    }
    kit.walk(cx, kTocCap, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
}

// FUN_001F4DD0: the panel, the numbers of the cones and the car, which is cut off at the edge of the panel.
void RaceHud::draw_plan(const home::HomeArt& kit, const HudState& st, const GpuTexture& fb, std::vector<GsDraw>& out) const {
    constexpr double kX = 24.0, kY = 72.0, kSide = 128.0, kPanelH = 160.0, kDegToRad = 3.14159265358979323846 / 180.0;
    home::HomeArt::Ctx cx;
    cx.fb = &fb;
    cx.out = &out;
    kit.walk(cx, kTocPlan, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    // GYMKHANA route line (TOC 19079+L, gymkhana.md 4.2): three legs between the plan picture and the numbers / car.
    if (!route_tex_.empty()) {
        const int n = static_cast<int>(route_tex_.size());
        const int idx = std::clamp(st.gym_next_gate, 0, n);
        const double uv_r[4] = {0.0, 0.0, kSide, kPanelH};
        const auto emit_leg = [&](int leg, double val) {
            if (leg < 0 || leg >= n || !route_tex_[static_cast<size_t>(leg)].tex) return;
            const int rgba[4] = {128, 128, 128, static_cast<int>(val * 128.0 + 0.5)};
            kit.emit_quad(cx, true, &route_tex_[static_cast<size_t>(leg)], kX, kY, kX + kSide, kY + kPanelH, uv_r, rgba);
        };
        emit_leg(n - 1, 0.5);
        if (idx < n - 1) emit_leg(idx, 0.5);
        if (idx >= 1) emit_leg(idx - 1, 1.0);
    }
    const int white[4] = {128, 128, 128, 128};
    const double uv[4] = {0.0, 0.0, kSide, kSide};
    for (size_t i = 0; i < 9; ++i) kit.emit_quad(cx, true, &plan_tex_[i], kX, kY, kX + kSide, kY + kSide, uv, white);

    struct P {
        double x, y, u, v;
    };
    const GpuTexture& car = plan_tex_[9];
    const double c = std::cos(st.plan_deg * kDegToRad), s = std::sin(st.plan_deg * kDegToRad), half = 0.5 * car.w;
    std::vector<P> poly;
    for (const auto& [u, v] : {std::pair{0.0, 0.0}, std::pair{1.0, 0.0}, std::pair{1.0, 1.0}, std::pair{0.0, 1.0}}) {
        const double dx = (2.0 * u - 1.0) * half, dy = (2.0 * v - 1.0) * half;
        poly.push_back({kX + st.plan_at[0] * kSide + dx * c - dy * s, kY + st.plan_at[1] * kSide + dx * s + dy * c, u * car.w, v * car.h});
    }
    for (int side = 0; side < 4; ++side) {
        const auto inside = [&](const P& p) { return side == 0 ? p.x - kX : side == 1 ? kX + kSide - p.x : side == 2 ? p.y - kY : kY + kPanelH - p.y; };
        std::vector<P> cut;
        for (size_t i = 0; i < poly.size(); ++i) {
            const P &a = poly[i], &b = poly[(i + 1) % poly.size()];
            const double da = inside(a), db = inside(b);
            if (da >= 0.0) cut.push_back(a);
            if ((da >= 0.0) != (db >= 0.0)) {
                const double t = da / (da - db);
                cut.push_back({a.x + t * (b.x - a.x), a.y + t * (b.y - a.y), a.u + t * (b.u - a.u), a.v + t * (b.v - a.v)});
            }
        }
        poly.swap(cut);
    }
    // One triangle of a unit quad at the origin gives the draw state and the place of the pixel (0, 0).
    std::vector<GsDraw> unit;
    cx.out = &unit;
    kit.emit_quad(cx, true, &car, 0.0, 0.0, 1.0, 1.0, uv, white);
    const int32_t x0 = unit[0].verts[0].x, y0 = unit[0].verts[0].y;
    for (size_t i = 2; i < poly.size(); ++i) {
        GsDraw d = unit[0];
        const P* p[3] = {&poly[0], &poly[i - 1], &poly[i]};
        for (size_t k = 0; k < 3; ++k) {
            GsVtx& g = d.verts[k];
            g.x = x0 + gs_q16(p[k]->x);
            g.y = y0 + gs_q16(p[k]->y);
            g.u = gs_q16(p[k]->u);
            g.v = gs_q16(p[k]->v);
        }
        out.push_back(d);
    }
}

// FUN_001F6B6C (one player). Part 0 is the place of the arrow, part 1 gives the slide distances and the smallest scale. The second
// arrow stands kGap above the first one, small and pale.
void RaceHud::draw_arrows(const home::HomeArt& kit, const std::array<game::CornerArrow, 2>& arrows, const GpuTexture& fb,
                          std::vector<GsDraw>& out) const {
    static constexpr uint32_t kFrame[11] = {2, 4, 6, 8, 1, 3, 5, 7, 0, 10, 9};   // jump table 0x3D64A0
    constexpr double kGap = 48.0;
    const auto def = [&](uint32_t part, int prop) { return kit.node_default(kTocArrow, part, prop); };
    const double base_x = def(0, kPropX), base_y = def(0, kPropY);
    const double slide_x = base_x - def(1, kPropX), slide_y = base_y - def(1, kPropY);
    const double small_x = def(1, kPropSx), small_y = def(1, kPropSy);
    if (slide_y <= 0.0) return;
    home::HomeArt::Ctx cx;
    cx.fb = &fb;
    cx.out = &out;
    for (uint32_t i : {0u, 1u, 2u}) cx.ov[{kTocArrow, i}][kPropAlpha] = 0.0;
    bool any = false;
    double prev_y = 448.0;
    for (uint32_t i = 0; i < 2; ++i) {
        const game::CornerArrow& a = arrows[i];
        if (a.id < 0 || a.kind < 0 || a.kind > 10) continue;
        double x = base_x, y = base_y;
        if (a.t < 0.1f) y = base_y - slide_y + slide_y * a.t / 0.1;
        else if (a.t > 0.9f) y = base_y + slide_y * (a.t - 0.9) / 0.1;
        y = std::min(y, prev_y - kGap);
        const double s = 1.0 - std::abs(static_cast<int>(base_y - y)) / slide_y;
        if (y < base_y && a.kind < 8) x += (a.kind < 4 ? 1.0 : -1.0) * (1.0 - s) * slide_x;
        double alpha = y <= base_y ? s : s / 3.0;
        if (y <= base_y && i > 0) alpha += 1.0 / (i + 2);
        cx.frame_ov[{kTocArrow, i}] = kFrame[a.kind];
        auto& p = cx.ov[{kTocArrow, i}];
        p[kPropX] = x;
        p[kPropY] = y;
        p[kPropSx] = small_x + s * (1.0 - small_x);
        p[kPropSy] = small_y + s * (1.0 - small_y);
        p[kPropAlpha] = std::clamp(alpha, 0.0, 1.0);
        prev_y = y;
        any = true;
    }
    if (any) kit.walk(cx, kTocArrow, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
}

void RaceHud::draw_wrong_way(const home::HomeArt& kit, int age, const GpuTexture& fb, std::vector<GsDraw>& out) const {
    const modesel::MotionSeq& sq = hud_seqs_.at(kSeqWrongWay);
    home::HomeArt::Ctx cx;
    cx.fb = &fb;
    cx.out = &out;
    cx.ov[{kTocWrongWay, 0}][kPropAlpha] = std::clamp(sq.value_bezier(0, kPropAlpha, age % (static_cast<int64_t>(sq.length) + 1), 1.0), 0.0, 1.0);
    kit.walk(cx, kTocWrongWay, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
}

// FUN_001EBBA0 .. FUN_001EC650, menu type 0. Parts of the package: 90 labels, 91 numbers and ON / OFF, 92 marks of the rows (0x5C),
// 93 bars, squares and buttons, 94 plates, 95 the dark layer.
void RaceHud::draw_pause(const home::HomeArt& kit, const game::PauseView& v, const GpuTexture& fb, std::vector<GsDraw>& out) const {
    if (!loaded_ || v.state == game::PauseView::kClosed) return;
    using Pause = game::RacePause;
    const auto two = [&](uint32_t a, uint32_t b) {
        std::vector<uint32_t> s = kit.msg(a);
        const std::vector<uint32_t> t = kit.msg(b);
        s.push_back(0);
        s.insert(s.end(), t.begin(), t.end());
        return s;
    };
    if (v.menu == Pause::kVersus || v.menu == Pause::kVersusReplay) {   // CONTINUE and EXIT, or CONTINUE, AGAIN and END REPLAY
        const bool three = v.menu == Pause::kVersusReplay;
        const uint32_t scene = three ? kTocPauseVersusReplay : kTocPauseVersus, rows = three ? 3 : 2, mark0 = three ? 12 : 8, texts = three ? 27 : 18;
        home::HomeArt::Ctx cx;
        cx.fb = &fb;
        cx.out = &out;
        const bool open = v.state == game::PauseView::kOpen;
        const modesel::MotionSeq& sq = hud_seqs_.at((v.state == game::PauseView::kClosing ? kSeqPauseOut : kSeqPauseIn) + (three ? kSeqPauseVersusReplay : kSeqPauseVersus));
        const int64_t c = open ? static_cast<int64_t>(sq.length) : std::clamp<int64_t>(v.c, 0, sq.length);
        for (const modesel::MotionTrack& tr : sq.tracks) {
            const int prop = static_cast<int>(tr.prop);
            cx.ov[{scene, tr.obj}][prop] = std::clamp(sq.value_bezier(tr.obj, tr.prop, c, kit.node_default(scene, tr.obj, prop)), 0.0, 1.0);
        }
        const modesel::MotionSeq& mark = hud_seqs_.at(kSeqMark);
        for (uint32_t i = 0; i < rows; ++i)
            cx.ov[{scene, mark0 + i}][kPropAlpha] =
                open && static_cast<int>(i) == v.row ? std::clamp(mark.value_bezier(0, kPropAlpha, v.row_c % (static_cast<int64_t>(mark.length) + 1), 1.0), 0.0, 1.0) : 0.0;
        kit.walk(cx, scene, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (!open) return;
        const double gx = kit.node_default(scene, texts, kPropX), gy = kit.node_default(scene, texts, kPropY);
        for (uint32_t i = 0; i < rows; ++i) {
            home::HomeArt::Box b = kit.box(scene, i);
            b.x += static_cast<int>(gx);
            b.y += static_cast<int>(gy);
            const std::vector<uint32_t> codes = i == 0 ? kit.msg(0x36Cu) : !three ? kit.msg(0x37Du) : i == 1 ? again_ : two(0x37Bu, 0x39Au);
            std::vector<int> advs;
            for (uint32_t code : codes) advs.push_back(kit.adv(code));
            kit.line(cx, codes, advs, b, 32, 16, 0, 2, 0);
        }
        return;
    }
    const bool six = Pause::rows(v.menu) > Pause::kRows;   // with RETRY or AGAIN: the same picture with one row more
    const uint32_t scene = six ? kTocPauseSix : kTocPause;
    const uint32_t kMark0 = six ? 27 : 23, kChoiceMark0 = six ? 22 : 18, kMusicBar = six ? 63 : 58, kEffectsBar = six ? 65 : 60,
                   kMusicSquare0 = six ? 33 : 28, kEffectsSquare0 = six ? 48 : 43;
    constexpr uint32_t kSquares = 15;
    // The table 0x3D5FA0 names these texts by numbers of its own message file; these are the same texts in the common one.
    constexpr uint32_t kMsgContinue = 0x36C, kMsgMusic = 0x366, kMsgEffects = 0x39D, kMsgVolume = 0x3A8, kMsgVibration = 0x3A7, kMsgRetire = 2718;
    constexpr uint32_t kMsgRetry = 0x39B, kMsgEnd = 0x37B, kMsgReplay = 0x39A;
    constexpr uint32_t kMsgOn = 0x31E, kMsgOff = 0x31F;
    constexpr int kLatin = 2, kBlack = 0, kRed = 3;
    home::HomeArt::Ctx cx;
    cx.fb = &fb;
    cx.out = &out;
    const auto alpha = [&](uint32_t part, double a) { cx.ov[{scene, part}][kPropAlpha] = std::clamp(a, 0.0, 1.0); };
    const auto blink = [&](int seq, uint32_t obj, int64_t c) {
        const modesel::MotionSeq& sq = hud_seqs_.at(seq);
        return sq.value_bezier(obj, kPropAlpha, c % (static_cast<int64_t>(sq.length) + 1), 1.0);
    };
    const bool open = v.state == game::PauseView::kOpen;
    {
        const modesel::MotionSeq& sq = hud_seqs_.at((v.state == game::PauseView::kClosing ? kSeqPauseOut : kSeqPauseIn) + (six ? kSeqPauseSix : 0));
        const int64_t c = open ? static_cast<int64_t>(sq.length) : std::clamp<int64_t>(v.c, 0, sq.length);
        for (const modesel::MotionTrack& tr : sq.tracks) {
            const int prop = static_cast<int>(tr.prop);
            cx.ov[{scene, tr.obj}][prop] = std::clamp(sq.value_bezier(tr.obj, tr.prop, c, kit.node_default(scene, tr.obj, prop)), 0.0, 1.0);
        }
    }
    // Marks: of the row, or of the chosen button in the row VIBRATION.
    for (uint32_t i = 0; i < static_cast<uint32_t>(Pause::rows(v.menu)); ++i) {
        const bool here = open && static_cast<int>(i) == v.row;
        alpha(kMark0 + i, !here ? 0.0 : Pause::row_kind(v.menu, v.row) == Pause::kVibration ? 1.0 : blink(kSeqMark, 0, v.row_c));
    }
    for (uint32_t i = 0; i < 2; ++i) alpha(kChoiceMark0 + i, (i == 0) == v.vibration ? blink(kSeqMark, 0, v.row_c) : 0.0);
    // Volumes: the bar has all colours of its value, white squares cover what is not lit. The last lit one blinks in the active row.
    const auto volume = [&](uint32_t bar, uint32_t square0, int row, int value, int seq, uint32_t obj) {
        cx.ov[{scene, bar}][kPropBank] = value;
        for (uint32_t i = 0; i < kSquares; ++i) {
            const int last = value - 1, n = static_cast<int>(i);
            alpha(square0 + i, n > last ? 1.0 : n == last && Pause::row_kind(v.menu, v.row) == row ? blink(seq, obj, v.bar_c) : 0.0);
        }
    };
    volume(kMusicBar, kMusicSquare0, Pause::kMusic, open ? v.music : 0, kSeqSquareMusic, 64);
    volume(kEffectsBar, kEffectsSquare0, Pause::kEffects, open ? v.effects : 0, kSeqSquareEffects, 69);
    kit.walk(cx, scene, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!open) return;

    garage::TestRunArt::Boxes boxes;
    garage::TestRunArt::collect_boxes(kit, scene, -1, 0.0, 0.0, boxes);
    const auto text = [&](uint32_t part, const std::vector<uint32_t>& codes, int bank) {
        const auto it = boxes.find(part);
        if (it == boxes.end()) return;
        home::HomeArt::Box b = kit.box(scene, part);
        b.x = static_cast<int>(it->second.first);
        b.y = static_cast<int>(it->second.second);
        std::vector<int> advs;
        for (uint32_t c : codes) advs.push_back(kit.adv(c));
        kit.line(cx, codes, advs, b, 32, 16, 0, kLatin, bank);
    };
    const auto number = [](int n) {
        std::vector<uint32_t> s;
        if (n >= 10) s.push_back(1u + static_cast<uint32_t>(n / 10));
        s.push_back(1u + static_cast<uint32_t>(n % 10));
        return s;
    };
    const uint32_t rows = static_cast<uint32_t>(Pause::rows(v.menu));
    for (uint32_t i = 0; i < rows; ++i) {
        switch (Pause::row_kind(v.menu, static_cast<int>(i))) {
        case Pause::kContinue: text(i, kit.msg(kMsgContinue), kBlack); break;
        case Pause::kAgain: text(i, v.menu == Pause::kReplay ? again_ : kit.msg(kMsgRetry), kBlack); break;
        case Pause::kMusic: text(i, two(kMsgMusic, kMsgVolume), kBlack); break;
        case Pause::kEffects: text(i, two(kMsgEffects, kMsgVolume), kBlack); break;
        case Pause::kVibration: text(i, kit.msg(kMsgVibration), kBlack); break;
        default: text(i, v.menu == Pause::kReplay ? two(kMsgEnd, kMsgReplay) : kit.msg(kMsgRetire), kBlack); break;
        }
    }
    text(rows, number(v.music), kBlack);
    text(rows + 1, number(v.effects), kBlack);
    text(rows + 2, kit.msg(kMsgOn), v.vibration ? kRed : kBlack);
    text(rows + 3, kit.msg(kMsgOff), v.vibration ? kBlack : kRed);
}

void RaceHud::draw_countdown(const home::HomeArt& kit, int64_t n, Words words, const GpuTexture& fb,
                             std::vector<GsDraw>& out, bool caps) const {
    if (!loaded_ || n < 2) return;
    const auto sit = hud_seqs_.find(kSeqCountdown);
    if (sit == hud_seqs_.end()) return;
    const modesel::MotionSeq& sq = sit->second;
    const int64_t c_seq = n - 2;
    if (c_seq > static_cast<int64_t>(sq.length)) return;

    const uint32_t toc = words == Words::kSpeedKing || words == Words::kCaKing || words == Words::kSpKing ? kTocVersusWords : kTocCountdown;
    home::HomeArt::Ctx cx;
    cx.fb = &fb;
    cx.out = &out;

    // Words on parts 9 / 10 / 11: RUN / FOR / TRIAL in a test run, PREPARE / FOR / STRUGGLE in a battle,
    // SECTION / PRACTICE / READY in practice, CATEGORY / RACE in category race (frames 23, 24).
    cx.frame_ov[{toc, 9}] = words == Words::kSponsor ? 25u : words == Words::kCategory ? 23u : words == Words::kBattle ? 17u : words == Words::kPractice ? 20u : words == Words::kAttack ? 27u : 30u;
    cx.frame_ov[{toc, 10}] = words == Words::kSponsor ? 26u : words == Words::kCategory ? 24u : words == Words::kPractice ? 21u : 18u;
    cx.frame_ov[{toc, 11}] = words == Words::kBattle ? 19u : 31u;
    if (words == Words::kTour) cx.frame_ov[{toc, 9}] = 33u, cx.frame_ov[{toc, 10}] = 34u, cx.frame_ov[{toc, 11}] = 22u;   // RECORD / TOUR / READY
    if (words == Words::kAttack) cx.frame_ov[{toc, 11}] = caps ? 28u : 29u;   // ATTACK / FOR / CA STYLE or TA STYLE (SEEN: TA)
    if (words == Words::kPractice || words == Words::kSponsor) cx.frame_ov[{toc, 11}] = 22u;   // READY (SEEN: test of a sponsor)

    if (toc == kTocVersusWords) {   // SPEED KING, CA KING or SP KING / STYLE / READY (SEEN: SPEED KING)
        cx.frame_ov[{toc, 9}] = words == Words::kCaKing ? 17u : words == Words::kSpKing ? 18u : 20u;
        cx.frame_ov[{toc, 10}] = 21u;
        cx.frame_ov[{toc, 11}] = 19u;
    }
    // ms counter (part 13 children 1..3): ".000" for n < 32, countdown for 32 <= n <= 210, hold ".016" from n = 211.
    if (n >= 32) {
        const int m = n <= 210 ? static_cast<int>((211 - n) % 60) : 1;
        constexpr uint32_t kScaleBits = 0x3E2AAB8Au;
        float k_scale = 0.0f;
        std::memcpy(&k_scale, &kScaleBits, 4);
        float v = static_cast<float>(m) * k_scale;
        const int d1 = static_cast<int>(v);
        v = (v - static_cast<float>(d1)) * 10.0f;
        const int d2 = static_cast<int>(v);
        const int d3 = static_cast<int>((v - static_cast<float>(d2)) * 10.0f);
        cx.frame_ov[{toc, 1}] = 6u + static_cast<uint32_t>(d1);
        cx.frame_ov[{toc, 2}] = 6u + static_cast<uint32_t>(d2);
        cx.frame_ov[{toc, 3}] = 6u + static_cast<uint32_t>(d3);
    }

    for (const modesel::MotionTrack& tr : sq.tracks) {
        auto& node = cx.ov[{toc, tr.obj}];
        auto nit = node.find(static_cast<int>(tr.prop));
        const double cur = nit != node.end() ? nit->second
                                             : kit.node_default(toc, tr.obj, static_cast<int>(tr.prop));
        double val = sq.value_bezier(tr.obj, tr.prop, c_seq, cur);
        if (tr.prop == 23) val = std::floor(val);
        else if (tr.prop == 15) val = std::clamp(val, 0.0, 1.0);
        node[static_cast<int>(tr.prop)] = val;
    }
    if (words == Words::kCategory) cx.ov[{toc, 11}][kPropAlpha] = 0.0;

    kit.walk(cx, toc, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
}

}  // namespace race
