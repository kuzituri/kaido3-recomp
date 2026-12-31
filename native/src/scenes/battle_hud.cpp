#include "scenes/battle_hud.h"
#include "scenes/load_waits.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "audio/sound_system.h"
#include "formats/model_pkg.h"
#include "formats/toc.h"
#include "scenes/info_text.h"
#include "scenes/test_run_art.h"

namespace race {
namespace {

constexpr uint32_t kTocHud = 19190;
constexpr uint32_t kTocMapScene = 19194;
constexpr uint32_t kTocSpPanel = 19198;
constexpr uint32_t kTocGapPanel = 19197;
constexpr int kSeqWarnGoal = 0x19;   // TOC 19077
constexpr int kSeqWarnGap = 0x1A;
constexpr uint32_t kTocBanner = 19212;
constexpr uint32_t kTocResBg = 19214;
constexpr uint32_t kTocPopup = 19221, kTocPopupSolo = 19220;
constexpr uint32_t kTocReplayList = 19274, kTocReplayInfo = 19275, kTocReplayRecord = 19276, kTocCard = 19669;   // REPLAY SAVE
constexpr uint32_t kTocRecordBg = 19216, kTocRecordRes = 19233, kTocRecordShort = 19271, kTocRecordPoints = 19232, kTocRecordPointsShort = 19270, kTocPopupRecord = 19222;   // RECORD CHALLENGE
constexpr uint32_t kTocTourBg = 19217, kTocPopupTour = 19223;   // RECORD TOUR
constexpr uint32_t kTocVersusBg = 19218, kTocVersusRes = 19238, kTocPopupVersus = 19224;   // VS BATTLE
constexpr int kSeqPopupVersusIn = 0x3E, kSeqPopupVersusOut = 0x3F;
constexpr int kSeqPopupTourIn = 0x3C, kSeqPopupTourOut = 0x3D;
constexpr int kTourGap = 4;            // between two pages of RECORD TOUR
constexpr uint32_t kTocTotal = 19228;   // PRACTICE and the bar of the total
constexpr uint32_t kTocCategoryRes = 19227; // category race result panel
constexpr uint32_t kTocResult = 19225;
constexpr uint32_t kTocBattleTime = 19229;
constexpr uint32_t kTocHeader = 19301;
constexpr uint32_t kTocHelp = 19241;
constexpr int kSeqBlink = 0;
constexpr int kBlinkPeriod = 31;
constexpr int kHelpX = 24, kHelpY = 393;

constexpr uint32_t kTocRaceMotion = 19077;
constexpr uint32_t kTocRaceMsgs = 19076;
constexpr uint32_t kTocFont22 = 19070;
constexpr uint32_t kTocFont16 = 19071;

constexpr int kSeqBanner = 0x1E;      // len 60
constexpr int kSeqWinBlink = 0x2C;    // len 44, looping
constexpr int kSeqPopupIn = 0x38;     // len 37
constexpr int kSeqPopupOut = 0x39;    // len 17
constexpr int kSeqPopupSoloIn = 0x36, kSeqPopupSoloOut = 0x37;
constexpr int kNameFont = 3;              // narrow font 19067
constexpr int kSeqPopupRecordIn = 0x3A, kSeqPopupRecordOut = 0x3B;

constexpr int kSoloGoalWait = 7;      // PRACTICE: from the goal line to the banner (FIT pr5)
constexpr int kBannerLen = 60;
constexpr int kBannerWait = 6;
constexpr int kBannerFadeLen = 21;
constexpr int kPageFadeLen = 20;       // after a replay (SEEN rp6)
constexpr int kPopupInLen = 37;
constexpr int kPopupOutLen = 17;
constexpr int kLeaveFadeLen = 20;     // GUESS: fade length after CONTINUE is OPEN (battle_hud.md 6.4)

constexpr int kPropX = 2;
constexpr double kTwoIconsX = 36.0;   // two icons in the place of three: half a step to the right
constexpr int kPropY = 3;
constexpr int kPropSx = 12;
constexpr int kPropSy = 13;
constexpr int kPropAlpha = 15;
constexpr int kPropBank = 23;
constexpr int kMaxMsg0 = 709;
constexpr int32_t kOfx = 27648, kOfyFb0 = 29184;
constexpr double kPi = 3.14159265358979323846;

// Course-name pack by desc+4 (go_pass.md 6.4).
uint32_t course_name_toc(int course) {
    switch (course) {
    case 0: return 19251;
    case 1: return 19249;
    case 2: return 19256;
    case 3: return 19254;
    case 4: return 19252;
    case 5: return 19258;
    case 6: return 19257;
    case 8: return 19268;
    case 9: return 19250;
    case 10: return 19253;
    case 11: return 19259;
    case 12: return 19255;
    case 13: return 19261;
    case 14: return 19262;
    case 15: return 19263;
    case 16: return 19264;
    case 17: return 19267;
    case 18: return 19265;
    case 19: return 19266;
    case 20: return 19260;
    default: return 0;
    }
}

// Map line model TOC from table 0x3C7350[course] (battle_hud.md 2.2).
uint32_t map_model_toc(int course) {
    static constexpr uint32_t kTable[] = {
        18970, 18966, 18976, 18990, 18962, 18964, 19000,
        18988, 0,     18972, 18994, 18974, 18980, 18996,
        18982, 18968, 18998, 18986, 18984, 18978, 18992,
    };
    return (course >= 0 && course < static_cast<int>(std::size(kTable))) ? kTable[course] : 0;
}

uint32_t battle_kind_msg(int kind) {
    switch (kind) {
    case 0: return 0x39E;  // SP
    case 1:
    case 8: return 0x369;
    case 2:
    case 7: return 0x3A3;
    case 3: return 0x37E;
    case 4: return 0x38A;
    case 5: return 0x3A4;
    case 6: return 0x36B;
    default: return 0x39E;
    }
}

uint32_t weather_msg(int weather) {
    switch (weather) {
    case 0: return 0x339;  // FINE
    case 1: return 0x33A;  // RAIN
    case 2: return 0x33D;  // SNOW
    case 3: return 0x33B;  // CLOUDY
    case 4: return 0x33C;  // STORM
    case 5: return 0x33E;  // SNOWSTORM
    default: return 0x339;
    }
}

bool load_pkg_if_needed(const BuildToc& toc, const IFileSource& game, std::map<uint32_t, UiPackage>& pkgs,
                        uint32_t id, std::string& err) {
    if (id == 0 || pkgs.count(id) != 0) return true;
    std::vector<uint8_t> data;
    if (!toc.read_entry(game, id, data, err) || !pkgs[id].parse(std::move(data), err)) {
        err = "battle HUD package " + std::to_string(id) + ": " + err;
        return false;
    }
    return true;
}

}  // namespace

// ------------------------------------------------------------------ BattleResult
bool BattleResult::icon_on(int i) const {
    if (versus_on_) return true;
    if (tour_on_) return i == 2 || (!retired_ && !tour_.retired);
    if (record_on_) return i == 0 || i == 4 || !retired_;
    const bool replay = i == 1;
    const bool save = !category_ && i == 2;
    if (retired_ && (replay || save)) return false;
    return !(no_save_ && save);
}

void BattleResult::reset(bool solo, bool category, bool no_save) {
    *this = BattleResult{};
    no_save_ = no_save;
    solo_ = solo;
    category_ = category;
}

int BattleResult::fade_a128() const {
    if (state_ == State::kBanner) {
        const int64_t fade_start = kBannerLen + kBannerWait;
        if (c_ < fade_start) return 0;
        const int64_t n = std::min<int64_t>(c_ - fade_start, kBannerFadeLen);
        return static_cast<int>(std::min<int64_t>(128, n * 128 / 20));
    }
    if (state_ == State::kTurn) return static_cast<int>(std::min<int64_t>(128, c_ * 128 / kPageFadeLen));
    if (state_ == State::kFadeOut) {
        return static_cast<int>(std::min<int64_t>(128, c_ * 128 / kLeaveFadeLen));
    }
    if (state_ == State::kDone) return 128;
    return static_cast<int>(fade_in_ * 128 / kPageFadeLen);
}

void BattleResult::open_retired() {
    retired_ = true;
    state_ = State::kResult;
    player_won_ = false;
    c_ = win_blink_c_ = 0;
    closing_ = false;
    fade_in_ = kPageFadeLen;
}

void BattleResult::reopen() {
    state_ = State::kPopupIntro;
    c_ = 0;
    closing_ = false;
    fade_in_ = kPageFadeLen;
}

void BattleResult::set_tour(const TourInfo& info) {
    tour_on_ = true;
    tour_ = info;
    open_tour_page(TourPage::kPlayer);
}

void BattleResult::open_tour_page(TourPage page) {
    tour_page_ = page;
    int at = 0;
    if (page == TourPage::kStage)
        while (at < static_cast<int>(tour_.order.size()) && tour_.order[static_cast<size_t>(at)].id != game::kTourPlayer) ++at;
    if (page == TourPage::kTotal)
        while (at < static_cast<int>(tour_.totals.size()) && tour_.totals[static_cast<size_t>(at)].id != game::kTourPlayer) ++at;
    tour_top_ = std::max(at - kTourRows + 1, 0);   // GUESS: the player is the last row in sight
}

void BattleResult::update(const PadFrame& in, bool ended, bool player_won) {
    const uint16_t edges = in.triggered;
    const bool ok = (edges & (pad::kCross | pad::kCircle)) != 0;
    const bool cancel = (edges & pad::kTriangle) != 0;
    const bool left = (edges & pad::kLeft) != 0;
    const bool right = (edges & pad::kRight) != 0;

    if (state_ == State::kDriving) {
        if (ended && (!solo_ || c_++ >= kSoloGoalWait)) {
            state_ = State::kBanner;
            player_won_ = player_won;
            c_ = 0;
        }
        return;
    }

    if (result_active()) ++win_blink_c_;
    ++popup_blink_c_;
    ++c_;
    if (fade_in_ > 0) --fade_in_;

    switch (state_) {
    case State::kBanner:
        if (c_ >= kBannerLen + kBannerWait + kBannerFadeLen) {
            state_ = State::kResult;
            c_ = 0;
            win_blink_c_ = 0;
        }
        break;
    case State::kTurn:
        if (c_ >= kPageFadeLen + load_waits::frames(kTourGap, 1)) {
            open_tour_page(tour_next_);
            state_ = State::kResult;
            c_ = win_blink_c_ = 0;
            fade_in_ = kPageFadeLen;
        }
        break;
    case State::kResult:
        if (tour_on_ && fade_in_ > 0) break;
        if (tour_on_ && (ok ? tour_page_ != TourPage::kPlace : cancel && tour_page_ != TourPage::kPlayer)) {
            audio::sound().cue(ok ? audio::kCueOk : audio::kCueCancel);
            tour_next_ = static_cast<TourPage>(static_cast<int>(tour_page_) + (ok ? 1 : -1));
            state_ = State::kTurn;
            c_ = 0;
            break;
        }
        if (tour_on_ && (tour_page_ == TourPage::kStage || tour_page_ == TourPage::kTotal)) {
            const int rows = static_cast<int>(tour_page_ == TourPage::kStage ? tour_.order.size() : tour_.totals.size());
            const int step = (edges & pad::kDown) != 0 ? 1 : (edges & pad::kUp) != 0 ? -1 : 0;
            const int to = std::clamp(tour_top_ + step, 0, std::max(rows - kTourRows, 0));
            if (to != tour_top_) {
                tour_top_ = to;
                audio::sound().cue(audio::kCueMove);
            }
        }
        if (ok) {
            audio::sound().cue(audio::kCueOk);
            popup_cursor_ = tour_on_ && !icon_on(0) ? 2 : 0;
            state_ = State::kPopupIntro;
            c_ = 0;
        } else if (cancel) {
            audio::sound().cue(audio::kCueBlocked);
        }
        break;
    case State::kPopupIntro:
        if (c_ >= kPopupInLen) {
            state_ = State::kPopupInput;
            c_ = 0;
            popup_blink_c_ = 0;
        }
        break;
    case State::kPopupInput:
        if (left || right) {
            // Around the ends, the pale icons are left out (SEEN rb3).
            const int n = tour_on_ || versus_on_ ? 3 : record_on_ ? 5 : category_ ? 2 : solo_ ? 4 : 3;
            int to = popup_cursor_;
            do to = (to + (right ? 1 : n - 1)) % n;
            while (to != popup_cursor_ && !icon_on(to));
            if (to != popup_cursor_) {
                popup_cursor_ = to;
                popup_blink_c_ = 0;
                audio::sound().cue(audio::kCueMove);
            }
        } else if (cancel) {
            audio::sound().cue(audio::kCueCancel);
            state_ = State::kPopupOutro;
            closing_ = true;
            c_ = 0;
        } else if (ok) {
            audio::sound().cue(audio::kCueOk);
            state_ = item() == 0 ? State::kPopupOutro : State::kFadeOut;   // all others: the popup stays while it gets dark (SEEN pr11, sv4)
            c_ = 0;
        }
        break;
    case State::kPopupOutro:
        if (c_ >= kPopupOutLen) {
            state_ = closing_ ? State::kResult : State::kFadeOut;
            closing_ = false;
            c_ = 0;
        }
        break;
    case State::kFadeOut:
        if (c_ >= kLeaveFadeLen) {
            state_ = State::kDone;
            c_ = 0;
        }
        break;
    case State::kDriving:
    case State::kDone:
        break;
    }
}

// ------------------------------------------------------------------ BattleHud
bool BattleHud::load(Renderer& r, const IFileSource& game, home::HomeArt& kit, int course, std::string& err) {
    if (loaded_ && course_ == course) return true;
    unload(r);
    r_ = &r;
    BuildToc toc;
    if (!toc.load(game, err)) return false;

    if (!r.create_render_target(160, 208, map_rt_, err, true)) return false;
    course_name_toc_ = course_name_toc(course);
    for (uint32_t id : {kTocHud, kTocMapScene, kTocSpPanel, kTocGapPanel, kTocBanner, kTocResBg,
                        kTocPopup, kTocPopupSolo, kTocRecordBg, kTocRecordRes, kTocRecordShort, kTocRecordPoints, kTocRecordPointsShort, kTocPopupRecord, kTocTourBg, kTocPopupTour, kTocVersusBg, kTocVersusRes, kTocPopupVersus, 19234u, 19235u, 19236u, 19237u, 19279u, kTocReplayList, kTocReplayInfo, kTocReplayRecord, kTocCard, kTocTotal, kTocCategoryRes, kTocResult, kTocBattleTime}) {
        if (!load_pkg_if_needed(toc, game, kit.pk_, id, err)) return false;
    }
    if (course_name_toc_ != 0 && !load_pkg_if_needed(toc, game, kit.pk_, course_name_toc_, err)) {
        course_name_toc_ = 0;
        err.clear();
    }

    std::vector<uint8_t> mdata;
    if (!toc.read_entry(game, kTocRaceMotion, mdata, err) || !modesel::parse_motion_bank(mdata, seqs_)) {
        err = "battle HUD motion bank " + std::to_string(kTocRaceMotion) + ": " + err;
        return false;
    }

    std::vector<uint8_t> msgdata;
    if (!toc.read_entry(game, kTocRaceMsgs, msgdata, err) || !msgs_race_.load(msgdata, err)) {
        err = "battle HUD messages " + std::to_string(kTocRaceMsgs) + ": " + err;
        return false;
    }

    if (!toc.read_entry(game, kTocFont22, f70_, err) || !toc.read_entry(game, kTocFont16, f71_, err)) {
        err = "battle HUD fonts 19070/19071: " + err;
        return false;
    }

    // Course map line & arrow model (battle_hud.md 2.2).
    map_line_.clear();
    map_arrow_.clear();
    const uint32_t map_toc = map_model_toc(course);
    if (map_toc != 0) {
        std::vector<uint8_t> raw;
        modelpkg::Package pkg;
        std::string merr;
        if (toc.read_entry(game, map_toc, raw, merr) && modelpkg::parse_package(raw, pkg, merr)) {
            auto collect = [](const modelpkg::Mesh& mesh, std::vector<MapTri>& dst) {
                std::vector<uint32_t> idx;
                for (const modelpkg::SubPart& sp : mesh.subs) {
                    for (const modelpkg::Batch& b : sp.batches) {
                        idx.clear();
                        modelpkg::strip_to_list(b, idx);
                        for (size_t i = 0; i + 2 < idx.size(); i += 3) {
                            MapTri t{};
                            for (int k = 0; k < 3; ++k) {
                                const modelpkg::Vertex& v = b.verts[idx[i + k]];
                                t.x[k] = v.pos[0];
                                t.z[k] = v.pos[2];
                            }
                            dst.push_back(t);
                        }
                    }
                }
            };
            // Chunk 0 = course line, chunk 1 = car arrow (battle_hud.md 2.2).
            const auto all = [&](const modelpkg::Package& p, std::vector<MapTri>& dst) {
                for (const modelpkg::Mesh& m : p.model.meshes)
                    if (m.has_geometry) collect(m, dst);
            };
            all(pkg, map_line_);
            modelpkg::Package arrow;
            if (modelpkg::parse_model_chunk(raw, 1, arrow, merr)) all(arrow, map_arrow_);
        }
    }

    reset_trails();
    course_ = course;
    loaded_ = true;
    return true;
}

void BattleHud::unload(Renderer& r) {
    for (auto& kv : cell_cache_) r.release_texture(kv.second);
    cell_cache_.clear();
    r.release_texture(map_rt_);
    map_rt_ = GpuTexture{};
    map_line_.clear();
    map_arrow_.clear();
    seqs_.clear();
    f70_.clear();
    f71_.clear();
    r_ = nullptr;
    course_ = -1;
    loaded_ = false;
}

void BattleHud::reset_trails() {
    for (int i = 0; i < 2; ++i) {
        prev_sp_[i] = 12000;
        trail_[i] = 0;
        trail_flag_[i] = false;
    }
}

// FUN_001DAC50: per car, once per frame, in this order.
void BattleHud::step_trails(const game::Battle& battle, bool hold) {
    for (int i = 0; i < 2; ++i) {
        const int32_t sp = battle.sp().sp[i];
        if (trail_flag_[i] && !hold) {
            trail_[i] -= 44;
            if (trail_[i] <= 0) {
                trail_[i] = 0;
                trail_flag_[i] = false;
            }
        }
        if (battle.sp_contact_hit(i)) {
            trail_[i] += prev_sp_[i] - sp;
            trail_flag_[i] = true;
        }
        prev_sp_[i] = sp;
    }
}

std::vector<uint16_t> BattleHud::raw_msg(const home::HomeArt& kit, uint32_t mid) const {
    if (mid >= static_cast<uint32_t>(kMaxMsg0)) {
        const size_t idx = mid - static_cast<uint32_t>(kMaxMsg0);
        return idx < msgs_race_.count() ? msgs_race_.message(idx) : std::vector<uint16_t>{};
    }
    return kit.raw_msg(mid);
}

uint32_t BattleHud::weather_name(int weather) { return weather_msg(weather); }

std::vector<uint32_t> BattleHud::plain_msg(const home::HomeArt& kit, uint32_t mid) const {
    std::vector<uint32_t> out;
    const std::vector<uint16_t> s = raw_msg(kit, mid);
    size_t i = 0;
    while (i < s.size()) {
        const uint16_t c = s[i++];
        if (c == 0xFFFF) break;
        if (c == 0xFFFD || c == 0xFFFC) {
            ++i;
        } else if (c >= 0xFFF0) {
            continue;
        } else {
            out.push_back(c);
        }
    }
    return out;
}

std::vector<uint32_t> BattleHud::format_msg(const home::HomeArt& kit, uint32_t mid,
                                            const std::vector<std::vector<uint32_t>>& sargs,
                                            const std::vector<int>& iargs) const {
    std::vector<uint32_t> out;
    size_t si = 0, ii = 0;
    const std::vector<uint16_t> m = raw_msg(kit, mid);
    auto push_digits = [&](int64_t v, int width, char fill) {
        std::string s = std::to_string(v < 0 ? -v : v);
        if (static_cast<int>(s.size()) < width) s.insert(0, static_cast<size_t>(width) - s.size(), fill);
        for (char ch : s) out.push_back(ch == ' ' ? 0u : 1u + static_cast<uint32_t>(ch - '0'));
    };
    for (uint16_t c : m) {
        if (c == 0xFFFF) break;
        if (c == 0xFFFD || c == 0xFFFC) {
            if (ii < iargs.size()) ++ii;
        } else if (c == 0xFFFB) {
            if (si < sargs.size()) {
                out.insert(out.end(), sargs[si].begin(), sargs[si].end());
                ++si;
            }
        } else if (c <= 0xFFFA && c > 0xFFF0) {
            push_digits(ii < iargs.size() ? iargs[ii++] : 0, 0xFFFA - c, ' ');
        } else if (c <= 0xFFE6 && c > 0xFFDC) {
            push_digits(ii < iargs.size() ? iargs[ii++] : 0, 0xFFE6 - c, '0');
        } else if (c <= 0xFFDC && c > 0xFFD6) {
            continue;
        } else if (c == 0xFFFE) {
            out.push_back(garage::InfoText::kBreak);
        } else {
            out.push_back(c);
        }
    }
    return out;
}

const GpuTexture* BattleHud::cell_tex(int big, uint32_t code, int bank) const {
    const auto key = std::make_tuple(big, code, bank);
    auto it = cell_cache_.find(key);
    if (it != cell_cache_.end()) return &it->second;
    const std::vector<uint8_t>& d = big ? f70_ : f71_;
    const size_t cb = big ? 352 : 128;
    const int cw = big ? 32 : 16, ch = big ? 22 : 16, gw = big ? 22 : 16;
    std::vector<uint8_t> rgba(static_cast<size_t>(gw) * ch * 4, 0);
    const size_t o = 0x1B0 + cb * code;
    uint8_t pal[64] = {};
    const size_t poff = 0x30 + 64 * static_cast<size_t>(std::max(0, bank));
    if (d.size() >= poff + 64) std::memcpy(pal, &d[poff], 64);
    for (int y = 0; y < ch; ++y) {
        for (int x = 0; x < gw; ++x) {
            const size_t bi = o + static_cast<size_t>(y) * (cw / 2) + x / 2;
            const uint8_t byte = bi < d.size() ? d[bi] : 0;
            const uint32_t e = (x & 1) ? (byte >> 4) : (byte & 15);
            std::memcpy(&rgba[(static_cast<size_t>(y) * gw + x) * 4], pal + 4 * e, 4);
        }
    }
    GpuTexture tex;
    std::string err;
    if (r_) r_->create_texture(gw, ch, rgba.data(), tex, err);
    return &(cell_cache_[key] = tex);
}

void BattleHud::draw_text_box(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, uint32_t part,
                              double gx, double gy, const std::vector<uint32_t>& codes, int bank, int force_big, size_t tail,
                              int tail_bank) const {
    const UiPackage& pk = kit.pkg(pkid);
    int type = 0;
    uint32_t idx = 0;
    pk.part(part, type, idx);
    if (type != 3) return;
    const uint32_t font_code = pk.data[pk.others[idx]];
    const int big = force_big >= 0 ? force_big : (font_code == 3 ? 1 : 0);
    const bool latin = (font_code == 0 && force_big < 0);
    const home::HomeArt::Box b = kit.box(pkid, part);
    int total = 0;
    std::vector<int> advs;
    advs.reserve(codes.size());
    for (uint32_t c : codes) {
        const int a = (latin && c < 128) ? kit.adv(c) : kit.glyph_adv(c, big != 0);
        advs.push_back(a);
        total += a;
    }
    double pen = std::floor(gx + b.x + 0.5);
    if (b.kind == 18) pen += std::floor((b.w - total) / 2.0);
    else if (b.kind == 20) pen += b.w - total;
    const double y = std::floor(gy + b.y + 0.5);
    for (size_t i = 0; i < codes.size(); ++i) {
        const uint32_t c = codes[i];
        if (c != 0) {
            const int cb = i + tail >= codes.size() ? tail_bank : bank;
            const GpuTexture* t = (latin && c < 128) ? kit.cell_texture(2, c, cb) : cell_tex(big, c, cb);
            if (t && t->tex) kit.emit_glyph(cx, t, pen, y, 128);
        }
        pen += advs[i];
    }
}

void BattleHud::play_seq(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, int seq_id, int64_t cc, bool loop) const {
    const auto it = seqs_.find(seq_id);
    if (it == seqs_.end()) return;
    const modesel::MotionSeq& sq = it->second;
    if (loop) cc %= static_cast<int64_t>(sq.length) + 1;
    for (const modesel::MotionTrack& tr : sq.tracks) {
        auto& node = cx.ov[{pkid, tr.obj}];
        auto nit = node.find(static_cast<int>(tr.prop));
        const double cur = nit != node.end() ? nit->second : kit.node_default(pkid, tr.obj, static_cast<int>(tr.prop));
        double val = sq.value_bezier(tr.obj, tr.prop, cc, cur);
        if (tr.prop == kPropBank) val = std::floor(val);
        else if (tr.prop == kPropAlpha) val = std::clamp(val, 0.0, 1.0);
        node[static_cast<int>(tr.prop)] = val;
    }
}

void BattleHud::draw(const home::HomeArt& kit, const BattleHudState& st, const GpuTexture& fb,
                     std::vector<GsDraw>& out) const {
    if (!loaded_ || st.gymkhana) return;
    draw_sg_bar(kit, st, fb, out);
    if (!st.alone) {
        if (st.battle_kind == 3 || st.battle_kind == 4) draw_gap_panel(kit, st, fb, out);
        else draw_sp_panel(kit, st, fb, out);
    }
    draw_map(kit, st, fb, out);
}

// Section 3: vertical S..G bar (19190 parts 40..44, FUN_001F79B0).
void BattleHud::draw_sg_bar(const home::HomeArt& kit, const BattleHudState& st, const GpuTexture& fb,
                            std::vector<GsDraw>& out) const {
    home::HomeArt::Ctx cx;
    cx.fb = &fb;
    cx.out = &out;
    for (uint32_t p = 0; p < 40; ++p) cx.ov[{kTocHud, p}][kPropAlpha] = 0.0;
    const float len = std::max(st.race_length, 1.0f);
    const double p0 = std::clamp(static_cast<double>(st.dist[0] / len), 0.0, 1.0);
    const bool one = st.alone && !st.ghost;
    const double p1 = one ? p0 : std::clamp(static_cast<double>(st.dist[1] / len), 0.0, 1.0);
    const double pmin = std::min(p0, p1);
    // Player marker (41): x = 24 with a rival, y = 405 - p0*195.
    cx.ov[{kTocHud, 41}][kPropX] = one ? 28.0 : 24.0;
    if (one) cx.ov[{kTocHud, 40}][kPropAlpha] = 0.0;
    cx.ov[{kTocHud, 41}][kPropY] = 405.0 - p0 * 195.0;
    // Rival marker (40): y = 405 - p1*195, x from package (32).
    cx.ov[{kTocHud, 40}][kPropY] = 405.0 - p1 * 195.0;
    // Fill (43): scale y = 12 * min(p0, p1).
    cx.ov[{kTocHud, 43}][kPropSy] = 12.0 * pmin;
    // Lead segment (42): scale y = 12 * |p1 - p0|, y = 408 - 195 * min(p0, p1).
    cx.ov[{kTocHud, 42}][kPropSy] = 12.0 * std::fabs(p1 - p0);
    cx.ov[{kTocHud, 42}][kPropY] = 408.0 - 195.0 * pmin;
    kit.walk(cx, kTocHud, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
}

void BattleHud::step_warnings(BattleHudState& st) {
    if (st.ended) return;   // they stand still after the end
    const bool on[2] = {st.race_length - st.dist[0] < 500.0f,
                        (st.battle_kind == 3 && st.gap_m < 5.0f) || (st.battle_kind == 4 && st.gap_m < -120.0f)};
    for (int i = 0; i < 2; ++i) st.warn_c[i] = on[i] ? st.warn_c[i] + 1 : -1;
}

namespace {
// FUN_001EE070: five places from the right one down, value in thousandths, the dot moves right as the number grows.
template <class Ctx>
void put_number(Ctx& cx, uint32_t pkid, uint32_t right, int v) {
    int dot = 3;
    while (dot > 0 && v / 10000 > 0) {
        v /= 10;
        --dot;
    }
    for (int s = 0; s < 5; ++s) {
        uint32_t frame = 14;
        if (s != dot) {
            frame = static_cast<uint32_t>(v % 10);
            v /= 10;
        }
        cx.frame_ov[{pkid, right - static_cast<uint32_t>(s)}] = frame;
    }
}

// Clock, clamped at 99'59"999: seven digits from the part first (FUN_001EE300).
template <class Ctx>
void put_clock(Ctx& cx, uint32_t pkid, uint32_t first, uint32_t digit0, int64_t ticks) {
    constexpr int64_t kMaxMs = 99LL * 60000 + 59LL * 1000 + 999;
    const int64_t t = std::clamp<int64_t>(ticks * 1000 / 60, 0, kMaxMs);
    const int64_t mins = t / 60000, secs = (t / 1000) % 60, ms = t % 1000;
    const int64_t d[7] = {mins / 10, mins % 10, secs / 10, secs % 10, ms / 100, (ms % 100) / 10, ms % 10};
    for (uint32_t i = 0; i < 7; ++i) cx.frame_ov[{pkid, first + i}] = digit0 + static_cast<uint32_t>(d[i]);
}
}  // namespace

// Gap battles, kinds 3 and 4 (19197, FUN_001F2DE0): km to the goal, gap in m, clock.
void BattleHud::draw_gap_panel(const home::HomeArt& kit, const BattleHudState& st, const GpuTexture& fb,
                               std::vector<GsDraw>& out) const {
    home::HomeArt::Ctx cx;
    cx.fb = &fb;
    cx.out = &out;
    put_number(cx, kTocGapPanel, 4, std::max(0, static_cast<int>(st.race_length - st.dist[0])));
    cx.frame_ov[{kTocGapPanel, 28}] = st.gap_m < 0.0f ? 12u : 13u;
    if (st.gap_m == 0.0f) cx.ov[{kTocGapPanel, 28}][kPropAlpha] = 0.0;
    put_number(cx, kTocGapPanel, 21, std::abs(static_cast<int>(st.gap_m * 1000.0f)));
    put_clock(cx, kTocGapPanel, 7, 15, st.clock_ticks);
    if (st.warn_c[0] >= 0) play_seq(kit, cx, kTocGapPanel, kSeqWarnGoal, st.warn_c[0], true);
    if (st.warn_c[1] >= 0) play_seq(kit, cx, kTocGapPanel, kSeqWarnGap, st.warn_c[1], true);
    kit.walk(cx, kTocGapPanel, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
}

// Section 1: SP panel (19198, FUN_001F3610).
void BattleHud::draw_sp_panel(const home::HomeArt& kit, const BattleHudState& st, const GpuTexture& fb,
                              std::vector<GsDraw>& out) const {
    home::HomeArt::Ctx cx;
    cx.fb = &fb;
    cx.out = &out;

    // 1.1 SP bars and lost-SP trails (sprites 11..14, linear 34/12000, no upper clamp).
    cx.ov[{kTocSpPanel, 11}][kPropSx] = std::max(0.0, static_cast<double>(st.sp[0]) * 34.0 / 12000.0);
    cx.ov[{kTocSpPanel, 12}][kPropSx] = std::max(0.0, static_cast<double>(st.trail[0] + st.sp[0]) * 34.0 / 12000.0);
    cx.ov[{kTocSpPanel, 13}][kPropSx] = std::max(0.0, static_cast<double>(st.sp[1]) * 34.0 / 12000.0);
    cx.ov[{kTocSpPanel, 14}][kPropSx] = std::max(0.0, static_cast<double>(st.trail[1] + st.sp[1]) * 34.0 / 12000.0);

    // 1.3 Gap number (group at (544, 24), sprites 0..5, sprite 6 'm' static).
    const float mm = st.gap_m * 1000.0f;
    cx.frame_ov[{kTocSpPanel, 0}] = (mm < 0.0f) ? 14u : 15u;
    if (mm == 0.0f) cx.ov[{kTocSpPanel, 0}][kPropAlpha] = 0.0;
    const float amm = std::fabs(mm);
    int v = std::abs(static_cast<int>(mm));
    int dot_slot = 2;  // D.DDD (< 10 m)
    if (amm >= 100000.0f) {
        v /= 100;
        dot_slot = 4;  // DDD.D
    } else if (amm >= 10000.0f) {
        v /= 10;
        dot_slot = 3;  // DD.DD
    }
    for (int s = 5; s >= 1; --s) {
        if (s == dot_slot) {
            cx.frame_ov[{kTocSpPanel, static_cast<uint32_t>(s)}] = 16u;
        } else {
            cx.frame_ov[{kTocSpPanel, static_cast<uint32_t>(s)}] = 4u + static_cast<uint32_t>(v % 10);
            v /= 10;
        }
    }

    // 1.4 Clock (sprites 20..26, frame 17 + digit, clamped at 99'59"999).
    put_clock(cx, kTocSpPanel, 20, 17, st.clock_ticks);

    // Hide sprites 7..10 from kit.walk so we can draw their negative-scale mirroring and custom anchor_x.
    for (uint32_t p = 7; p <= 10; ++p) cx.ov[{kTocSpPanel, p}][kPropAlpha] = 0.0;
    kit.walk(cx, kTocSpPanel, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);

    // Emit gap line (9, 10) and markers (7, 8) inside group at (408, 24).
    const UiPackage& pk = kit.pkg(kTocSpPanel);
    const double gx = 408.0, gy = 24.0;
    const double g = std::clamp(static_cast<double>(st.gap_m), -50.0, 50.0);
    auto emit_gap_sp = [&](uint32_t part, double x, double anchor_x, double sx, int bank, double alpha) {
        int type = 0;
        uint32_t idx = 0;
        pk.part(part, type, idx);
        if (type != 0 || idx >= pk.sprites.size()) return;
        const UiSprite& sp = pk.sprites[idx];
        if (sp.id >= pk.frames.size()) return;
        const UiFrame& fr = pk.frames[sp.id];
        const GpuTexture* tex = kit.picture_texture(kTocSpPanel, fr.image, bank);
        const UiPicture& pp = pk.pictures[fr.image];
        double x0 = gx + x + anchor_x * sx;
        double x1 = x0 + sp.w * sx;
        const double y0 = gy + sp.y + sp.anchor_y * sp.sy;
        const double y1 = y0 + sp.h * sp.sy;
        double u0 = std::floor(static_cast<double>(fr.u0) * pp.width);
        double u1 = std::floor(static_cast<double>(fr.u1) * pp.width);
        const double v0 = std::floor(static_cast<double>(fr.v0) * pp.height);
        const double v1 = std::floor(static_cast<double>(fr.v1) * pp.height);
        if (x1 < x0) {
            std::swap(x0, x1);
            std::swap(u0, u1);
        }
        if (x1 - x0 <= 0.0 || y1 - y0 <= 0.0) return;
        const double uv[4] = {u0, v0, u1, v1};
        const int rgba[4] = {
            static_cast<int>(sp.color & 0xFF),
            static_cast<int>((sp.color >> 8) & 0xFF),
            static_cast<int>((sp.color >> 16) & 0xFF),
            static_cast<int>(alpha * 128.0 + 0.5),
        };
        kit.emit_quad(cx, sp.layer < 0xC, tex, x0, y0, x1, y1, uv, rgba);
    };
    const double line_sx = g * 7.0 / 50.0;
    emit_gap_sp(10, 64.0, 0.0, line_sx, 1, 0.6);
    emit_gap_sp(9, 64.0, -8.0, line_sx, 0, 0.6);
    emit_gap_sp(8, 64.0 + g * 64.0 / 50.0, -4.0 - g * 4.0 / 50.0, 1.0, 0, 1.0);
    emit_gap_sp(7, 64.0 - g * 64.0 / 50.0, -4.0 + g * 4.0 / 50.0, 1.0, 0, 1.0);

    // 1.2 Names (style/bank 1, TOC 19076).
    const saveio::SaveData& sv = kit.save();
    const auto p_name = format_msg(kit, 0x35E,
                                   {plain_msg(kit, 0x3ECu + static_cast<uint32_t>(sv.nick_word(0))),
                                    plain_msg(kit, 0x424u + static_cast<uint32_t>(sv.nick_word(1)))});
    const auto r_name = plain_msg(kit, 0x45Cu + static_cast<uint32_t>(std::max(0, st.rival_id)));
    garage::TestRunArt::Boxes boxes;
    garage::TestRunArt::collect_boxes(kit, kTocSpPanel, -1, 0.0, 0.0, boxes);
    const auto put_name = [&](uint32_t part, const std::vector<uint32_t>& codes) {
        const auto it = boxes.find(part);
        const home::HomeArt::Box b = kit.box(kTocSpPanel, part);
        const double gx0 = (it != boxes.end()) ? (it->second.first - b.x) : 0.0;
        const double gy0 = (it != boxes.end()) ? (it->second.second - b.y) : 0.0;
        draw_text_box(kit, cx, kTocSpPanel, part, gx0, gy0, codes, 1);
    };
    put_name(27, p_name);
    put_name(28, r_name);
}

// Section 2: course map ("GOAL n.nn km" in 19194, line and arrow markers).
void BattleHud::draw_map(const home::HomeArt& kit, const BattleHudState& st, const GpuTexture& fb,
                         std::vector<GsDraw>& out) const {
    constexpr double kBoxX = 24.0, kBoxY = 72.0, kBoxW = 128.0, kBoxH = 128.0;
    constexpr double kCentreX = kBoxX + kBoxW * 0.5, kCentreY = kBoxY + kBoxH * 0.5;
    // Scale (battle_hud.md 2.2, GUESS use of 0x90/0x94): 614.71*0.01/16 px/m (0.38419), y * 0.9125 (0.35058).
    // Vertices in the line model are already in 0.01 units.
    constexpr double kScaleX = 614.71 / 16.0;
    constexpr double kScaleY = kScaleX * 0.9125;

    home::HomeArt::Ctx cx;
    cx.fb = &fb;
    cx.out = &out;

    // 2.2 Map background quad (ALPHA 0x62 FIX 0x40, white source = max(0, Cd - 64)).
    {
        const double dy = prog_dy(true);
        const int32_t vx0 = kOfx + gs_q16(kBoxX - 0.5), vx1 = kOfx + gs_q16(kBoxX + kBoxW - 0.5);
        const int32_t vy0 = kOfyFb0 + gs_q16(kBoxY + dy), vy1 = kOfyFb0 + gs_q16(kBoxY + kBoxH + dy);
        GsDraw bg;
        bg.prim = 6;
        bg.tme = false;
        bg.abe = true;
        bg.alpha = kGsAlphaSub;
        bg.ofx = kOfx;
        bg.ofy = kOfyFb0;
        bg.target = &fb;
        bg.verts = {GsVtx{vx0, vy0, 0, 0, 128, 128, 128, 128}, GsVtx{vx1, vy1, 0, 0, 128, 128, 128, 128}};
        out.push_back(bg);
    }

    // View rotation: player heading atan2(car[0x100], car[0x108]) - pi/2, heading up.
    const double fl = std::max(std::hypot(static_cast<double>(st.player_rot[0]), static_cast<double>(st.player_rot[2])), 1e-6);
    const double fx = st.player_rot[0] / fl, fz = st.player_rot[2] / fl;
    const double px = static_cast<double>(st.player_pos[0]) * 0.01;
    const double pz = static_cast<double>(st.player_pos[2]) * 0.01;
    const double dy = prog_dy(false);

    // The game draws the line and the cars in the full-height stage; the copy to the field softens them up and down.
    GsDraw wipe;
    wipe.clear = true;
    wipe.target = &map_rt_;
    out.push_back(wipe);
    auto emit_tri = [&](const double wx[3], const double wz[3], int r, int g, int b) {
        GsDraw dr;
        dr.prim = 4;
        dr.tme = false;
        dr.abe = false;
        dr.iip = false;
        dr.ofx = kOfx;
        dr.ofy = kOfyFb0;
        dr.target = &map_rt_;
        for (int k = 0; k < 3; ++k) {
            const double dx = wx[k] - px;
            const double dz = wz[k] - pz;
            const double rx = dz * fx - dx * fz;   // to the right of the player
            const double rz = dx * fx + dz * fz;   // ahead
            const double sx = kCentreX + rx * kScaleX;
            const double sy = kCentreY - rz * kScaleY;
            dr.verts.push_back(GsVtx{kOfx + gs_q16(sx - 1.0), kOfyFb0 + gs_q16(sy - 0.5 + dy), 0, 0, r, g, b, 128});
        }
        out.push_back(dr);
    };

    // Course line (white).
    for (const MapTri& t : map_line_) {
        const double wx[3] = {t.x[0], t.x[1], t.x[2]};
        const double wz[3] = {t.z[0], t.z[1], t.z[2]};
        emit_tri(wx, wz, 255, 255, 255);
    }

    // Car arrows (rival first, player last on top; scale x 0.6, z 0.9, battle_hud.md 2.2).
    auto draw_arrow = [&](const float pos[3], const float rot[9], int r, int g, int b) {
        const double cxw = static_cast<double>(pos[0]) * 0.01;
        const double czw = static_cast<double>(pos[2]) * 0.01;
        const double ang = std::atan2(static_cast<double>(rot[0]), static_cast<double>(rot[2]));
        const double ac = std::cos(ang), as = std::sin(ang);
        for (const MapTri& t : map_arrow_) {
            double wx[3], wz[3];
            for (int k = 0; k < 3; ++k) {
                const double lx = -t.x[k] * 0.6;   // the model points to -z
                const double lz = -t.z[k] * 0.9;
                wx[k] = cxw + lx * ac + lz * as;
                wz[k] = czw - lx * as + lz * ac;
            }
            emit_tri(wx, wz, r, g, b);
        }
    };
    if (!st.alone || st.ghost) draw_arrow(st.rival_pos, st.rival_rot, 0x07, 0x5A, 0x93);
    draw_arrow(st.player_pos, st.player_rot, 0x9F, 0x04, 0x2A);

    // Scissor to map box [24, 72]..[152, 200].
    {
        GsDraw p;
        p.prim = 6;
        p.tme = true;
        p.abe = true;
        p.field_copy = p.field_copy_alpha = true;
        p.ofx = kOfx;
        p.ofy = kOfyFb0;
        p.target = &fb;
        p.tex = &map_rt_;
        const int32_t vx0 = kOfx + gs_q16(kBoxX - 0.5), vx1 = kOfx + gs_q16(kBoxX + kBoxW - 0.5);
        const int32_t vy0 = kOfyFb0 + gs_q16(kBoxY - 0.5), vy1 = kOfyFb0 + gs_q16(kBoxY + kBoxH - 0.5);
        p.verts = {GsVtx{vx0, vy0, 0, 0, 128, 128, 128, 128}, GsVtx{vx1, vy1, 0, 0, 128, 128, 128, 128}};
        out.push_back(p);
    }

    // 2.1 "GOAL n.nn km" and frame (scene 19194, FUN_001F5590).
    const int d = std::max(0, static_cast<int>(st.race_length - st.dist[0]));
    int v = (d < 10000) ? (d / 10) : (d / 100);
    const int point_slot = (d < 10000) ? 2 : 1;
    for (int slot = 0; slot < 4; ++slot) {
        const uint32_t sp = static_cast<uint32_t>(3 - slot);
        if (slot == point_slot) {
            cx.frame_ov[{kTocMapScene, sp}] = 13u;
        } else {
            cx.frame_ov[{kTocMapScene, sp}] = 3u + static_cast<uint32_t>(v % 10);
            v /= 10;
        }
    }
    kit.walk(cx, kTocMapScene, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
}

// ------------------------------------------------------------------ Banner, Result, Popup
void BattleHud::draw_overlay(const home::HomeArt& kit, const BattleHudState& st, const BattleResult& res,
                             const GpuTexture& fb, std::vector<GsDraw>& out) const {
    if (!loaded_) return;
    if (res.banner_active()) {
        if (!res.replay() && !res.versus()) draw_banner(kit, res.counter(), Banner::kConclude, fb, out);
    } else if (res.result_active()) {
        draw_result(kit, st, res, fb, out);
        if (res.popup_active()) draw_popup(kit, res, fb, out);
        if (res.versus()) {
            if (res.popup_active()) {   // the title lies over the shade
                home::HomeArt::Ctx cx;
                cx.fb = &fb;
                cx.out = &out;
                for (uint32_t p : {0u, 1u, 2u, 3u, 5u, 8u}) cx.ov[{kTocVersusBg, p}][kPropAlpha] = 0.0;
                kit.walk(cx, kTocVersusBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
            }
            draw_page_fade(kit, res, fb, out);
            return;
        }
        if (res.tour()) {
            if (res.popup_active()) {   // the title lies over the shade
                home::HomeArt::Ctx cx;
                cx.fb = &fb;
                cx.out = &out;
                for (uint32_t p : {0u, 1u, 2u, 3u, 6u, 7u, 8u}) cx.ov[{kTocTourBg, p}][kPropAlpha] = 0.0;
                kit.walk(cx, kTocTourBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
            }
            draw_page_fade(kit, res, fb, out);
            return;
        }
        if (res.record()) {   // its page has a header of its own; the title lies over the shade
            if (res.popup_active()) {
                home::HomeArt::Ctx cx;
                cx.fb = &fb;
                cx.out = &out;
                for (uint32_t p = 0; p < 18; ++p)
                    if (p != 6) cx.ov[{kTocRecordBg, p}][kPropAlpha] = 0.0;
                kit.walk(cx, kTocRecordBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
            }
            draw_page_fade(kit, res, fb, out);
            return;
        }
        // Common header (19301): night picture, days, month, week, moon and CP from the save before the race. It lies over
        // the shade of the popup (SEEN gp4, pr8).
        home::HomeArt::Ctx cx;
        cx.fb = &fb;
        cx.out = &out;
        cx.night = kit.save().night();
        if (res.no_save()) {   // RIVAL BATTLE: the time of day of the race (SEEN rb2)
            cx.header_night = st.night;
            cx.frame_ov[{kTocHeader, 12}] = 18u + (st.night ? 1u : 0u);
            cx.frame_ov[{kTocHeader, 20}] = 22u + (st.night ? 1u : 0u);
        }
        kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        kit.cp_text(cx);
    }
    draw_page_fade(kit, res, fb, out);
}

void BattleHud::draw_page_fade(const home::HomeArt& kit, const BattleResult& res, const GpuTexture& fb, std::vector<GsDraw>& out) const {
    const int a128 = res.fade_a128();
    if (a128 > 0) {
        home::HomeArt::Ctx cx;
        cx.fb = &fb;
        cx.out = &out;
        kit.emit_black(cx, a128);
    }
}

void BattleHud::draw_banner(const home::HomeArt& kit, int64_t c, Banner which, const GpuTexture& fb, std::vector<GsDraw>& out) const {
    if (!loaded_) return;
    home::HomeArt::Ctx cx;
    cx.fb = &fb;
    cx.out = &out;
    // battle_hud.md 5.2
    cx.frame_ov[{kTocBanner, 0}] = static_cast<uint32_t>(which);
    cx.frame_ov[{kTocBanner, 1}] = static_cast<uint32_t>(which) + 1u;
    play_seq(kit, cx, kTocBanner, kSeqBanner, std::clamp<int64_t>(c, 0, kBannerLen), false);
    kit.walk(cx, kTocBanner, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
}

// record_challenge.md 8: 19216 backdrop and header, 19233 the times (FUN_001EB450, FUN_001E3130, FUN_001E1050).
void BattleHud::draw_record_result(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const BattleHudState& st, const BattleResult& res) const {
    const BattleResult::RecordInfo& v = res.record_info();
    const auto put = [&](uint32_t pkid, const garage::TestRunArt::Boxes& boxes, uint32_t part, const std::vector<uint32_t>& codes, int bank = 0, int tail_bank = -1) {
        const auto it = boxes.find(part);
        const home::HomeArt::Box b = kit.box(pkid, part);
        const double gx = it != boxes.end() ? it->second.first - b.x : 0.0, gy = it != boxes.end() ? it->second.second - b.y : 0.0;
        if (tail_bank < 0) draw_text_box(kit, cx, pkid, part, gx, gy, codes, bank);
        else draw_text_box(kit, cx, pkid, part, gx, gy, codes, bank, -1, v.ca ? 3 : 4, tail_bank);   // "pts" or the word after the hits
    };
    garage::TestRunArt::Boxes boxes;
    kit.walk(cx, kTocRecordBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    garage::TestRunArt::collect_boxes(kit, kTocRecordBg, -1, 0.0, 0.0, boxes);
    put(kTocRecordBg, boxes, 7, plain_msg(kit, 0x35Au + v.car_kind), 1);
    const auto name = [&](uint32_t part, uint32_t msg, int bank) {   // the car is written with a fixed step
        const std::vector<uint32_t> codes = plain_msg(kit, msg);
        const home::HomeArt::Box b = kit.box(kTocRecordBg, part);
        const auto adv = [](uint32_t c) { return c < 100 ? 10 : 24; };
        int total = 0;
        for (uint32_t c : codes) total += adv(c);
        double pen = b.kind == 20 ? b.x + b.w - total : b.x;
        for (uint32_t c : codes) {
            const GpuTexture* t = c != 0 ? kit.cell_texture(kNameFont, c, bank) : nullptr;
            if (t && t->tex) kit.emit_glyph(cx, t, pen, b.y, 128);
            pen += adv(c);
        }
    };
    name(9, 0x142u + v.model, 4);
    name(10, v.maker, 0);
    name(11, 0x16u + v.model, 0);
    put(kTocRecordBg, boxes, 8, format_msg(kit, 0x6A8, {}, {res.retired() ? 0 : v.points}));

    if (course_name_toc_ != 0 && kit.pk_.count(course_name_toc_) != 0) {
        for (uint32_t p : {0u, 2u, 3u, 4u}) cx.ov[{course_name_toc_, p}][kPropAlpha] = 0.0;
        kit.walk(cx, course_name_toc_, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    }

    boxes.clear();
    if (v.ca) {   // FUN_001E2D70, circuits FUN_001E2230
        const uint32_t page = v.circuit ? kTocRecordPointsShort : kTocRecordPoints;
        const uint32_t top = v.circuit ? 0x14 : 0x4A, time_part = v.circuit ? 0x1B : 0x6B, sum_part = v.circuit ? 0x1A : 0x6C, diff_part_sum = v.circuit ? 0x1C : 0x6D;
        kit.walk(cx, page, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        garage::TestRunArt::collect_boxes(kit, page, -1, 0.0, 0.0, boxes);
        const auto text = [&](uint32_t part, const std::vector<uint32_t>& codes, int bank = 0, int tail = -1) { put(page, boxes, part, codes, bank, tail); };
        text(top, format_msg(kit, 0x35F, {plain_msg(kit, 0x369), plain_msg(kit, 0x361)}), 4);
        text(top + 1, plain_msg(kit, st.dir != 0 ? 0x334u : 0x333u));
        text(top + 2, plain_msg(kit, weather_msg(st.weather)));
        text(top + 3, plain_msg(kit, st.night != 0 ? 0x340u : 0x33Fu));
        for (uint32_t i = 0; !v.circuit && i < 9; ++i) text(0x4E + i, format_msg(kit, 0x3B4, {}, {static_cast<int>(i) + 1}), 1);
        text(v.circuit ? 0x18 : 0x57, format_msg(kit, 0x35F, {plain_msg(kit, 0x3A6), plain_msg(kit, 0x3A5)}), 1);
        text(v.circuit ? 0x19 : 0x58, format_msg(kit, 0x360, {plain_msg(kit, 0x3A6), plain_msg(kit, 0x369), plain_msg(kit, 0x395)}), 1);
        const std::vector<uint32_t> dash = format_msg(kit, 0x373, {}, {0, 4});
        if (res.retired()) {
            for (uint32_t i = 0; !v.circuit && i < 9; ++i) text(0x59 + i, dash, 0, 4), text(0x62 + i, dash, 0, 4);
            text(time_part, plain_msg(kit, v.circuit ? 0x69B : 0x374));
            text(sum_part, plain_msg(kit, 0x69B));
            text(diff_part_sum, dash, 0, 4);
            return;
        }
        const auto both = [&](uint32_t part, uint32_t diff_part, int64_t points, int64_t best) {   // FUN_001E0EB0: more is blue, less red
            const auto n = [](int64_t p) { return static_cast<int>(std::clamp<int64_t>(p, 0, 999999)); };
            const int now = n(points), was = n(best), bank = v.best.empty() || now == was ? 0 : now > was ? 6 : 3;
            text(part, format_msg(kit, 0x3BA, {}, {bank, now, 4}), bank, 4);
            if (v.best.empty()) text(diff_part, dash, 0, 4);
            else text(diff_part, format_msg(kit, now > was ? 0x3B1 : now < was ? 0x3B2 : 0x3B3, {}, {bank, std::abs(now - was), 4}), bank, 4);
        };
        int64_t total = 0, best_total = 0;
        for (int64_t p : v.best) best_total += p;
        for (size_t i = 0; i < v.sections.size() && i < 9; ++i) {
            total += v.sections[i];
            if (!v.circuit) both(0x59 + static_cast<uint32_t>(i), 0x62 + static_cast<uint32_t>(i), v.sections[i], i < v.best.size() ? v.best[i] : 0);
        }
        const int64_t ms = std::clamp<int64_t>(v.time_ms, 0, 99LL * 60000 + 59999);
        text(time_part, format_msg(kit, 0x3B5, {}, {static_cast<int>(ms / 60000), static_cast<int>(ms / 1000 % 60), static_cast<int>(ms % 1000)}));
        both(sum_part, diff_part_sum, total, best_total);
        return;
    }
    const uint32_t page = v.circuit ? kTocRecordShort : kTocRecordRes;
    kit.walk(cx, page, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    garage::TestRunArt::collect_boxes(kit, page, -1, 0.0, 0.0, boxes);
    const auto text = [&](uint32_t part, const std::vector<uint32_t>& codes, int bank = 0, int tail = -1) { put(page, boxes, part, codes, bank, tail); };
    const auto time = [&](uint32_t msg, int64_t ms) {
        ms = std::clamp<int64_t>(ms, 0, 99LL * 60000 + 59999);
        return format_msg(kit, msg, {}, {static_cast<int>(ms / 60000), static_cast<int>(ms / 1000 % 60), static_cast<int>(ms % 1000)});
    };
    const uint32_t top = v.circuit ? 0x1A : 0x4C;
    text(top, format_msg(kit, 0x35F, {plain_msg(kit, 0x3A5), plain_msg(kit, 0x361)}), 4);
    text(top + 1, plain_msg(kit, st.dir != 0 ? 0x334u : 0x333u));
    text(top + 2, plain_msg(kit, weather_msg(st.weather)));
    text(top + 3, plain_msg(kit, st.night != 0 ? 0x340u : 0x33Fu));
    // The parts of the lines LOSS TIME and TOTAL TIME: label, hits or total, loss or difference to the record.
    const uint32_t loss_line[3] = {v.circuit ? 0x1Fu : 0x5Au, v.circuit ? 0x21u : 0x64u, v.circuit ? 0x24u : 0x6Fu};
    const uint32_t total_line[3] = {v.circuit ? 0x20u : 0x59u, v.circuit ? 0x22u : 0x65u, v.circuit ? 0x25u : 0x70u};
    if (v.circuit) text(0x1E, plain_msg(kit, 0x3A5), 1);
    for (int i = 0; !v.circuit && i < 9; ++i) text(0x50u + static_cast<uint32_t>(i), format_msg(kit, 0x3B4, {}, {i + 1}), 1);
    text(loss_line[0], format_msg(kit, 0x35F, {plain_msg(kit, 0x38D), plain_msg(kit, 0x3A5)}), 1);
    text(total_line[0], format_msg(kit, 0x35F, {plain_msg(kit, 0x3A6), plain_msg(kit, 0x3A5)}), 1);
    const std::vector<uint32_t> none = plain_msg(kit, 0x374);
    if (res.retired()) {
        if (v.circuit) text(0x23, none);
        for (uint32_t i = 0; !v.circuit && i < 9; ++i) text(0x5Bu + i, none), text(0x66u + i, none);
        text(loss_line[1], format_msg(kit, 0x372, {}, {0, 4}), 0, 4);
        text(loss_line[2], none);
        text(total_line[1], plain_msg(kit, 0x69B));
        text(total_line[2], none);
        return;
    }
    // The time and what it is above (red) or below (blue) the record.
    const auto both = [&](uint32_t part, uint32_t diff_part, int64_t ms, int64_t best, bool has_best) {
        const int64_t d = ms - best;
        const int bank = !has_best || d == 0 ? 0 : d > 0 ? 3 : 6;
        text(part, time(0x3B5, ms), bank);
        text(diff_part, has_best ? time(d > 0 ? 0x3B6 : d < 0 ? 0x3B7 : 0x3B8, d < 0 ? -d : d) : none, bank);
    };
    int64_t total = v.loss_ms, best_total = v.best_loss_ms;
    for (int64_t s : v.best) best_total += s;
    for (size_t i = 0; i < v.sections.size() && i < 9; ++i) {
        total += v.sections[i];
        if (v.circuit) text(0x23, time(0x3B5, v.sections[i]));
        else both(0x5Bu + static_cast<uint32_t>(i), 0x66u + static_cast<uint32_t>(i), v.sections[i], i < v.best.size() ? v.best[i] : 0, !v.best.empty());
    }
    text(loss_line[1], format_msg(kit, 0x3AC, {}, {0, std::min(v.hits, 999), 4}), 0, 4);
    text(loss_line[2], time(0x3B6, v.loss_ms));
    both(total_line[1], total_line[2], total, best_total, !v.best.empty());
}

// Section 6.2: 19214 backdrop, common header 19301, course-name pack, 19225 result, 19229 battle time.
void BattleHud::draw_result(const home::HomeArt& kit, const BattleHudState& st, const BattleResult& res,
                            const GpuTexture& fb, std::vector<GsDraw>& out) const {
    home::HomeArt::Ctx cx;
    cx.fb = &fb;
    cx.out = &out;

    if (res.tour()) {
        draw_tour_result(kit, cx, st, res);
        kit.help_panel(cx, home::HomeArt::HelpBar::kClosed);
        cx.ov[{kTocHelp, 0}][kPropBank] = 1.0;
        if (res.tour_page() == BattleResult::TourPage::kPlayer) cx.ov[{kTocHelp, 2}][kPropBank] = 1.0;
        kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
        return;
    }
    if (res.record()) {
        draw_record_result(kit, cx, st, res);
        kit.help_panel(cx, home::HomeArt::HelpBar::kClosed);
        cx.ov[{kTocHelp, 0}][kPropBank] = 1.0;
        cx.ov[{kTocHelp, 2}][kPropBank] = 1.0;
        kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
        return;
    }

    const uint32_t page = res.versus() ? kTocVersusRes : kTocResult;
    // Backdrop (19214).
    kit.walk(cx, res.versus() ? kTocVersusBg : kTocResBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // Course-name pack (go_pass.md 6.4).
    if (course_name_toc_ != 0 && kit.pk_.count(course_name_toc_) != 0) {
        for (uint32_t p = 1; p < 5; ++p) cx.ov[{course_name_toc_, p}][kPropAlpha] = 0.0;   // the pack holds one picture at five places
        kit.walk(cx, course_name_toc_, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    }

    if (res.versus()) {
        const int winner = res.versus_info().winner;
        cx.frame_ov[{page, 14}] = static_cast<uint32_t>(3 + std::clamp(winner, 1, 3));
        if (winner == 1 || winner == 2) play_seq(kit, cx, page, kSeqWinBlink, res.win_blink_c(), true);
    } else
    // Result panel (19225): WIN (4) / LOSE (3) + win blink seq 0x2C; category uses 0 RANKING / 1 OUT OF RANK / 2 RETIRE.
    if (res.category()) {
        const int rnk = res.category_info().rank;
        cx.frame_ov[{kTocResult, 14}] = rnk <= 4 ? 0u : (rnk == 5 ? 1u : 2u);
    } else {
        cx.frame_ov[{kTocResult, 14}] = res.player_won() ? 4u : 3u;
        if (st.solo) cx.ov[{kTocResult, 14}][kPropAlpha] = 0.0;
        else if (res.player_won()) play_seq(kit, cx, kTocResult, kSeqWinBlink, res.win_blink_c(), true);
    }
    kit.walk(cx, page, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    {
        garage::TestRunArt::Boxes boxes;
        garage::TestRunArt::collect_boxes(kit, page, -1, 0.0, 0.0, boxes);
        const auto put = [&](uint32_t part, const std::vector<uint32_t>& codes, int bank = 0) {
            const auto it = boxes.find(part);
            const home::HomeArt::Box b = kit.box(page, part);
            const double gx = (it != boxes.end()) ? (it->second.first - b.x) : 0.0;
            const double gy = (it != boxes.end()) ? (it->second.second - b.y) : 0.0;
            draw_text_box(kit, cx, page, part, gx, gy, codes, bank);
        };
        // "SP BATTLE" in dark blue (bank 4, same as page titles); course conditions stay black (bank 0).
        if (res.versus()) {
            put(10, format_msg(kit, 0x35F, {plain_msg(kit, res.versus_info().mode_msg), plain_msg(kit, 0x388)}), 4);
        } else if (res.category()) {
            const int k = res.category_info().kind;
            const uint32_t mode_w = battle_kind_msg(k);
            put(10, format_msg(kit, 0x35F, {plain_msg(kit, mode_w), plain_msg(kit, (k == 3 || k == 4) ? 0x363u : 0x361u)}), 4);
        } else if (st.solo && st.points >= 0) {
            put(10, format_msg(kit, 0x35F, {plain_msg(kit, 0x369), plain_msg(kit, 0x361)}), 4);   // CA ATTACK
        } else if (st.solo) {
            put(10, format_msg(kit, 0x35F, {plain_msg(kit, 0x3A5), plain_msg(kit, 0x361)}), 4);   // TIME ATTACK
        } else {
            put(10, format_msg(kit, 0x35F, {plain_msg(kit, battle_kind_msg(st.battle_kind)), plain_msg(kit, 0x363)}), 4);
        }
        const uint32_t dir_msg = (st.course == 8) ? 0x371u : (st.dir != 0 ? 0x334u : 0x333u);
        put(11, plain_msg(kit, dir_msg));
        put(12, plain_msg(kit, weather_msg(st.weather)));
        put(13, plain_msg(kit, st.night != 0 ? 0x340u : 0x33Fu));
    }
    if (res.versus()) {
        kit.help_panel(cx, home::HomeArt::HelpBar::kClosed);
        cx.ov[{kTocHelp, 0}][kPropBank] = 1.0;
        cx.ov[{kTocHelp, 2}][kPropBank] = 1.0;
        kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
        return;
    }

    if (res.category()) {
        // Category race result panel (19227, category_race_layout.md 6).
        const auto& ci = res.category_info();
        if (ci.rank >= 0 && ci.rank <= 4) cx.frame_ov[{kTocCategoryRes, 26u}] = static_cast<uint32_t>(ci.rank);
        else cx.ov[{kTocCategoryRes, 26u}][kPropAlpha] = 0.0;
        kit.walk(cx, kTocCategoryRes, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        garage::TestRunArt::Boxes boxes;
        garage::TestRunArt::collect_boxes(kit, kTocCategoryRes, -1, 0.0, 0.0, boxes);
        const auto put = [&](uint32_t part, const std::vector<uint32_t>& codes, int bank = 0, size_t tail = 0, int tail_bank = 0) {
            const auto it = boxes.find(part);
            const home::HomeArt::Box b = kit.box(kTocCategoryRes, part);
            const double gx = (it != boxes.end()) ? (it->second.first - b.x) : 0.0;
            const double gy = (it != boxes.end()) ? (it->second.second - b.y) : 0.0;
            draw_text_box(kit, cx, kTocCategoryRes, part, gx, gy, codes, bank, -1, tail, tail_bank);
        };
        const auto cp_text = [&](int32_t k) {
            const garage::InfoText::Glyphs g = garage::InfoText::money(kit, k);
            std::vector<uint32_t> out;
            out.reserve(g.size());
            for (uint32_t c : g) out.push_back(c & 0xFFFFu);
            return out;
        };
        if (ci.table == 3 || st.course == 8) {
            // GYMKHANA result variant (gymkhana.md 5): part 0x10 = 0x382, part 0x11 = 0x3AD with L+1; C-EXP row blank.
            put(16u, plain_msg(kit, 0x382u), 3);
            put(17u, format_msg(kit, 0x3ADu, {}, {ci.gym_level + 1}), 0);
        } else {
            const uint32_t table_word = ci.table == 0 ? 0x391u : (ci.table == 1 ? 0x362u : 0x38Eu);
            put(16u, format_msg(kit, 0x35F, {plain_msg(kit, table_word), plain_msg(kit, 0x398u)}), 3);
            if (ci.name_msg != 0) put(17u, plain_msg(kit, ci.name_msg), 0);
        }
        put(18u, plain_msg(kit, 0x396u), 1);
        put(19u, format_msg(kit, 0x35F, {plain_msg(kit, 0x3A0u), plain_msg(kit, 0x367u)}), 1);
        put(20u, format_msg(kit, 0x35F, {plain_msg(kit, 0x3A6u), plain_msg(kit, 0x396u)}), 1);
        put(22u, cp_text(ci.prize_k), 0, 1, 4);
        put(23u, cp_text(ci.bonus_k), 0, 1, 4);
        put(24u, cp_text(ci.prize_k + ci.bonus_k), 0, 1, 4);
        if (ci.table != 3 && st.course != 8) {
            put(21u, plain_msg(kit, 0x368u), 1);
            put(25u, format_msg(kit, 0x3BAu, {}, {0, ci.rank == 0 ? ci.c_exp : 0}), 0, 3, 4);
        }
    } else {
        // Battle time bar (19229); PRACTICE has the bar of the total time and its name beside the course.
        const uint32_t bar = st.solo ? kTocTotal : kTocBattleTime;
        kit.walk(cx, bar, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        {
            int64_t total_ms = st.goal_ms >= 0 ? st.goal_ms : st.clock_ticks * 1000 / 60;
            constexpr int64_t kMaxMs = 99LL * 60000 + 59LL * 1000 + 999;
            total_ms = std::clamp<int64_t>(total_ms, 0, kMaxMs);
            const int mins = static_cast<int>(total_ms / 60000);
            const int secs = static_cast<int>((total_ms / 1000) % 60);
            const int ms = static_cast<int>(total_ms % 1000);
            garage::TestRunArt::Boxes boxes;
            garage::TestRunArt::collect_boxes(kit, bar, -1, 0.0, 0.0, boxes);
            const auto put = [&](uint32_t part, const std::vector<uint32_t>& codes, int bank = 0) {
                const auto it = boxes.find(part);
                const home::HomeArt::Box b = kit.box(bar, part);
                const double gx = (it != boxes.end()) ? (it->second.first - b.x) : 0.0;
                const double gy = (it != boxes.end()) ? (it->second.second - b.y) : 0.0;
                draw_text_box(kit, cx, bar, part, gx, gy, codes, bank);
            };
            // "BATTLE TIME" in light grey on the blue bar (bank 1); time stays black (bank 0).
            if (st.solo && st.points >= 0) {
                put(4, format_msg(kit, 0x360, {plain_msg(kit, 0x3A6), plain_msg(kit, 0x369), plain_msg(kit, 0x395)}), 1);   // TOTAL CA POINT
                const home::HomeArt::Box b = kit.box(bar, 5);
                const auto at = boxes.find(5);
                draw_text_box(kit, cx, bar, 5, at != boxes.end() ? at->second.first - b.x : 0.0, at != boxes.end() ? at->second.second - b.y : 0.0,
                              res.retired() ? plain_msg(kit, 0x69B) : format_msg(kit, 0x3BA, {}, {0, st.points}), 0, -1, 3, 4);   // "pts" in blue
            } else {
                put(4, format_msg(kit, 0x35F, {plain_msg(kit, st.solo ? 0x3A6 : 0x363), plain_msg(kit, 0x3A5)}), 1);
                put(5, res.retired() ? plain_msg(kit, 0x69B) : format_msg(kit, 0x3B5, {}, {mins, secs, ms}));
            }
        }
    }

    // Narrow help bar: SELECT / SHORT CUT MENU and CANCEL are off.
    kit.help_panel(cx, home::HomeArt::HelpBar::kClosed);
    cx.ov[{kTocHelp, 0}][kPropBank] = 1.0;
    cx.ov[{kTocHelp, 2}][kPropBank] = 1.0;
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
}

// Section 6.3: popup (19221, popup type 15AE = 2, items 0 CONTINUE, 2 REPLAY, 3 REPLAY SAVE).
void BattleHud::draw_popup(const home::HomeArt& kit, const BattleResult& res, const GpuTexture& fb,
                           std::vector<GsDraw>& out) const {
    home::HomeArt::Ctx cx;
    cx.fb = &fb;
    cx.out = &out;
    const bool four = res.solo() && !res.category() && !res.tour();
    const bool five = res.record() && !res.tour();
    const uint32_t pkid = res.versus() ? kTocPopupVersus : res.tour() ? kTocPopupTour : five ? kTocPopupRecord : four ? kTocPopupSolo : kTocPopup;
    const uint32_t items = five ? 5 : four ? 4 : 3, label_part = five ? 24 : four ? 14 : 11;
    const uint32_t icon0 = five ? 0 : 2;
    const int seq_in = res.versus() ? kSeqPopupVersusIn : res.tour() ? kSeqPopupTourIn : five ? kSeqPopupRecordIn : four ? kSeqPopupSoloIn : kSeqPopupIn;
    const int seq_out = res.versus() ? kSeqPopupVersusOut : res.tour() ? kSeqPopupTourOut : five ? kSeqPopupRecordOut : four ? kSeqPopupSoloOut : kSeqPopupOut;

    if (res.state() == BattleResult::State::kPopupIntro) {
        play_seq(kit, cx, pkid, seq_in, std::min<int64_t>(res.counter(), kPopupInLen), false);
    } else if (res.state() == BattleResult::State::kPopupOutro) {
        play_seq(kit, cx, pkid, seq_out, std::min<int64_t>(res.counter(), kPopupOutLen), false);
    } else {
        play_seq(kit, cx, pkid, seq_in, kPopupInLen, false);
    }

    // Icons 2..4, their yellow plates 5..7 (only the one of the cursor, it blinks), shadows 8..10.
    const int cur = res.popup_cursor();
    const bool in_input = res.state() == BattleResult::State::kPopupInput;
    const auto bit = kit.seqs_.find(kSeqBlink);
    const double blink = (in_input && bit != kit.seqs_.end())
                             ? bit->second.value(0, kPropAlpha, res.popup_blink_c() % kBlinkPeriod, 1.0)
                             : 0.0;
    for (uint32_t i = 0; i < items; ++i) cx.ov[{pkid, icon0 + items + i}][kPropAlpha] = static_cast<int>(i) == cur ? blink : 0.0;
    if (res.category()) {
        // Category race popup shows only CONTINUE (2) and REPLAY (3), hiding SAVE (4, 7, 10).
        cx.ov[{pkid, 4u}][kPropAlpha] = 0.0;
        cx.ov[{pkid, 7u}][kPropAlpha] = 0.0;
        cx.ov[{pkid, 10u}][kPropAlpha] = 0.0;
        for (const uint32_t p : {2u, 3u, 5u, 6u, 8u, 9u}) cx.ov[{pkid, p}][kPropX] = kit.node_default(pkid, p, kPropX) + kTwoIconsX;
    }
    if (five) {
        for (uint32_t i = 0; i < items; ++i)
            if (!res.icon_on(static_cast<int>(i))) cx.ov[{pkid, i}][kPropAlpha] = 0.3;
    } else if (res.tour() || res.versus()) {
        for (uint32_t i = 0; i < items; ++i)
            if (!res.icon_on(static_cast<int>(i))) cx.ov[{pkid, icon0 + i}][kPropAlpha] = 0.3;
    } else if (res.no_save()) cx.ov[{pkid, 4u}][kPropAlpha] = 0.3;
    if (res.retired() && !five && !res.tour() && !res.versus()) {
        cx.ov[{pkid, 3u}][kPropAlpha] = 0.3;
        if (!res.category()) cx.ov[{pkid, 4u}][kPropAlpha] = 0.3;
    }
    kit.walk(cx, pkid, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    const int type = res.item();
    const bool over = type == 6 && res.tour() && res.tour_info().stage == game::kTourStages - 1;   // TOTAL RESULT after the last stage
    if (in_input || res.popup_stays()) {
        std::vector<uint32_t> label;
        if (over) label = format_msg(kit, 0x35F, {plain_msg(kit, 0x3A6), plain_msg(kit, 0x6A2)});
        else if (type == 6) label = format_msg(kit, 0x35F, {plain_msg(kit, 0x390), plain_msg(kit, 0x3A1)});
        else if (type == 0) label = plain_msg(kit, 0x36C);
        else if (type == 1) label = plain_msg(kit, 0x39B);
        else if (type == 4) label = plain_msg(kit, 0x37D);
        else if (type == 2) label = plain_msg(kit, 0x39A);
        else label = format_msg(kit, 0x35F, {plain_msg(kit, type == 5 ? 0x380 : 0x39A), plain_msg(kit, 0x39C)});

        garage::TestRunArt::Boxes boxes;
        garage::TestRunArt::collect_boxes(kit, pkid, -1, 0.0, 0.0, boxes);
        const auto it = boxes.find(label_part);
        const home::HomeArt::Box b = kit.box(pkid, label_part);
        const double gx = (it != boxes.end()) ? (it->second.first - b.x) : 0.0;
        const double gy = (it != boxes.end()) ? (it->second.second - b.y) : 0.0;
        draw_text_box(kit, cx, pkid, label_part, gx, gy, label, 0);
        if (five) {   // the password of the run; dashes after RETIRE
            const auto at = boxes.find(25);
            const home::HomeArt::Box p = kit.box(pkid, 25);
            const std::string& word = res.record_info().password;
            std::vector<uint32_t> codes;
            if (word.empty()) for (int i = 0; i < 20; ++i) codes.push_back(plain_msg(kit, 0x36E).at(0));
            else codes = garage::InfoText::ascii(word.c_str(), word.size());
            // Kind 0x18: the same gap between all letters, over the whole box.
            const UiPackage& pk = kit.pkg(pkid);
            int type = 0;
            uint32_t idx = 0;
            pk.part(25, type, idx);
            const uint32_t font = pk.data[pk.others[idx]];
            const auto adv = [&](uint32_t c) { return font == 0 && c < 128 ? kit.adv(c) : kit.glyph_adv(c, font == 3); };
            int total = 0;
            for (uint32_t c : codes) total += adv(c);
            const double gap = codes.size() > 1 ? static_cast<double>(p.w - total) / static_cast<double>(codes.size() - 1) : 0.0;
            double pen = at != boxes.end() ? at->second.first - p.x : 0.0;
            for (uint32_t c : codes) {
                draw_text_box(kit, cx, pkid, 25, pen, at != boxes.end() ? at->second.second - p.y : 0.0, {c}, 0);
                pen += adv(c) + gap;
            }
        }
    }

    // Bottom help strip (same as test_run_art / day_result) with help text msg 0x6A9 + item type (TOC 19076 / 19070).
    kit.help_panel(cx);
    cx.ov[{kTocHelp, 0}][kPropBank] = 1.0;
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    if (in_input || res.popup_stays() || res.popup_closes() || res.state() == BattleResult::State::kPopupIntro) {
        double pen = kHelpX;
        for (uint32_t code : plain_msg(kit, 0x6A9u + static_cast<uint32_t>(over ? 7 : type))) {
            const GpuTexture* t = cell_tex(1, code, 0);
            if (t && t->tex) kit.emit_glyph(cx, t, pen, kHelpY, 128);
            pen += code < 130 ? 11 : 22;
        }
    }
}

}  // namespace race
