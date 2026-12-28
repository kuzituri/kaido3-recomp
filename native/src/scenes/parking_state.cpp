#include "scenes/parking_state.h"

#include <algorithm>
#include <cstring>

#include "game/day_internal.h"
#include "game/day_internal.h"
#include "game/part_change.h"
#include "input/pad_state.h"

namespace garage {
namespace {

constexpr uint8_t kAreaSlotMasks[10] = {0x13, 0x15, 0x19, 0x23, 0x25, 0x26, 0x29, 0x2A, 0x31, 0x32}; // 0x3D7E50

uint16_t le16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
int16_t les16(const uint8_t* p) { return static_cast<int16_t>(le16(p)); }
uint32_t le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}
void write_s32(std::vector<uint8_t>& sys, size_t off, int32_t v) {
    if (off + 4 > sys.size()) return;
    const uint32_t u = static_cast<uint32_t>(v);
    sys[off] = static_cast<uint8_t>(u & 0xFFu);
    sys[off + 1] = static_cast<uint8_t>((u >> 8) & 0xFFu);
    sys[off + 2] = static_cast<uint8_t>((u >> 16) & 0xFFu);
    sys[off + 3] = static_cast<uint8_t>((u >> 24) & 0xFFu);
}
// FUN_00230350: rival availability check (go_pass.md 2.1).
bool rival_available(const saveio::SaveData& save, const uint8_t* raw) {
    if (!raw) return false;
    const uint32_t flags = le32(raw + 0x34);
    const bool night = save.night();
    // Night bit 28 / day bit 27.
    if (((flags >> (night ? 28 : 27)) & 1u) == 0) return false;
    const int d = std::max(0, static_cast<int>(save.days()) - 1);
    if (((flags >> (d % 7)) & 1u) == 0) return false;
    if (((flags >> (7 + ((d / 7) & 3))) & 1u) == 0) return false;
    if (((flags >> (11 + ((d / 28) % 12))) & 1u) == 0) return false;
    const int w = save.weather();
    if (w >= 0 && w < 6 && (flags & (0x800000u << w)) == 0) return false;
    const int16_t req_fans = les16(raw + 0x3C);
    if (static_cast<int64_t>(save.fan()) < static_cast<int64_t>(req_fans)) return false;
    const int16_t player_car = save.car_model();
    bool car_ok = false;
    for (int i = 0; i < 5; ++i) {
        const int16_t req_car = les16(raw + 0x3E + 2 * i);
        if (req_car == -1 || req_car == player_car) {
            car_ok = true;
            break;
        }
    }
    return car_ok;
}

}  // namespace

int find_team_leader(const RivalTable& rivals, int team_id) {
    if (team_id < 0) return -1;
    for (int id = 0; id < RivalTable::kCount; ++id) {
        const auto& r = rivals.rival(id);
        if (r.team == team_id && r.mark == 2) return id;
    }
    return -1;
}

// ------------------------------------------------------------------ GoPassState (screen 0x0B)
void GoPassState::open_from_home(int64_t first_L, const saveio::SaveData& save) {
    const int64_t p_in = practice_in_len;
    const int64_t p_out = practice_out_len;
    const int64_t c_in = category_type_in_len;
    const int64_t c_out = category_type_out_len;
    *this = GoPassState{};
    practice_in_len = p_in;
    practice_out_len = p_out;
    category_type_in_len = c_in;
    category_type_out_len = c_out;
    night = save.usable() && save.night() ? 1 : 0;
    uint32_t mask = save.usable() ? save.u32(0x49C4) : 0x7FFu;
    if (night || (save.usable() && save.weather() != 0)) mask &= 0x7FFu;  // FUN_00327240(0)
    mask &= (1u << kGoPassCourseCount) - 1u;
    if (mask == 0) mask = 1u;
    course_mask = mask;
    course = 0;
    if (((course_mask >> course) & 1u) == 0) {
        for (int i = 0; i < kGoPassCourseCount; ++i) {
            if ((course_mask >> i) & 1u) {
                course = i;
                break;
            }
        }
    }
    course_prev = course;
    page = Page::kCourse;
    fresh_entry = true;
    first = frame_first = first_L;
    blink_origin = first_L + kLenGpNamesIn;
    update_menu_mask(save);
}

void GoPassState::open_from_parking(int64_t first_L, const saveio::SaveData& save, int prev_course) {
    open_from_home(first_L, save);
    course = std::clamp(prev_course, 0, kGoPassCourseCount - 1);
    if (((course_mask >> course) & 1u) == 0) course = 0;
    course_prev = course;
    page = Page::kMenu;
    menu_cursor = 1;  // ENTER PARKING (go_pass.md 1)
    fresh_entry = true;   // the frame and the names come in again (SEEN px1, pr9)
    first = frame_first = first_L;
    blink_origin = input_from();
    update_menu_mask(save);
}

void GoPassState::open_from_practice(int64_t first_L, const saveio::SaveData& save, int prev_course, int prev_kind) {
    open_from_home(first_L, save);
    course = std::clamp(prev_course, 0, kGoPassCourseCount - 1);
    if (((course_mask >> course) & 1u) == 0) course = 0;
    course_prev = course;
    page = Page::kPractice;
    menu_cursor = 2;  // PRACTICE
    practice_kind = std::clamp(prev_kind, 0, 1);
    fresh_entry = false;
    first = frame_first = first_L;
    blink_origin = first_L + practice_in_len;
    update_menu_mask(save);
}

void GoPassState::open_from_category(int64_t first_L, const saveio::SaveData& save, int prev_course, int prev_type, uint32_t raw_type_mask) {
    open_from_home(first_L, save);
    course = std::clamp(prev_course, 0, kGoPassCourseCount - 1);
    if (((course_mask >> course) & 1u) == 0) course = 0;
    course_prev = course;
    page = Page::kCategoryType;
    menu_cursor = 0;  // CATEGORY RACE
    // GYMKHANA (bit 1) and PADDOCK (bit 4) are not ported yet.
    category_type_mask = raw_type_mask & ~((1u << 1) | (1u << 4));
    category_type = std::clamp(prev_type, 0, 4);
    if (((category_type_mask >> category_type) & 1u) == 0) {
        for (int i = 0; i < 5; ++i) {
            if ((category_type_mask >> i) & 1u) {
                category_type = i;
                break;
            }
        }
    }
    fresh_entry = true;  // frame 0x94+0x95 and names 0x90 run again when returning from screen 2
    first = frame_first = first_L;
    blink_origin = input_from();
    update_menu_mask(save);
}

void GoPassState::update_menu_mask(const saveio::SaveData& save) {
    uint32_t m = 0;
    if (course < kGoPassLongCount && night == 0) m |= 1u << 0;  // CATEGORY RACE
    m |= 1u << 1;                                                // ENTER PARKING
    m |= 1u << 2;                                                // PRACTICE
    const uint8_t* rec = save.usable() ? save.car_record() : nullptr;
    if (!rec || rec[0xC4] == 0) m |= 1u << 3;                   // TIRE EXCHANGE
    menu_mask = m;
    if (((menu_mask >> menu_cursor) & 1u) == 0) menu_cursor = 1;
}

int64_t GoPassState::input_from() const {
    if (page == Page::kCourse) {
        int64_t at = first + kLenGpNamesIn;
        if (course_step != 0 && course_move >= 0) at = std::max(at, course_move + kLenGpMove);
        return at;
    }
    if (page == Page::kCategoryType) return first + (fresh_entry ? std::max(kLenGpNamesIn, category_type_in_len) : category_type_in_len);
    if (page == Page::kPractice) return first + practice_in_len;
    if (page == Page::kTyreSide) return first + kLenGpTyreSideIn;
    if (page == Page::kTyreList) return first + kLenGpTyreListIn;
    if (page == Page::kTyreDone) return tyre_popup_at + kLenGpTyreDoneIn;
    return first + (fresh_entry ? kLenGpNamesIn : kLenGpMenuIn);
}

int GoPassState::a128(int64_t L) const {
    if (fade_out_at >= 0) {
        const int64_t k = L - fade_out_at;
        if (k >= kGoPassFadeLen) return 128;
        if (k > 0) return static_cast<int>(128 * k / kGoPassFadeLen);
        return 0;
    }
    if (inner_fade_at >= 0) {
        const int64_t k = L - inner_fade_at;
        if (k >= kGoPassFadeLen) return 128;
        if (k > 0) return static_cast<int>(128 * k / kGoPassFadeLen);
        return 0;
    }
    if (inner_fade_in_from >= 0) {
        const int64_t c = L - inner_fade_in_from + 1;
        if (c >= 1 && c < kGoPassFadeInLen - 1) return static_cast<int>(128 * (kGoPassFadeInLen - c) / kGoPassFadeInLen);
        return 0;
    }
    const int64_t c = L - frame_first + 1;
    if (c >= 1 && c < kGoPassFadeInLen - 1) return static_cast<int>(128 * (kGoPassFadeInLen - c) / kGoPassFadeInLen);
    return 0;
}

int GoPassState::step_course(int dir) const {
    int n = course;
    for (int i = 0; i < kGoPassCourseCount; ++i) {
        n = (n + dir + kGoPassCourseCount) % kGoPassCourseCount;
        if ((course_mask >> n) & 1u) return n;
    }
    return course;
}

int GoPassState::step_menu(int dir) const {
    int n = menu_cursor;
    for (int i = 0; i < kGoPassMenuItems; ++i) {
        n = (n + dir + kGoPassMenuItems) % kGoPassMenuItems;
        if ((menu_mask >> n) & 1u) return n;
    }
    return menu_cursor;
}

int GoPassState::step_category_type(int dir) const {
    // Steps over dim items and wraps (FUN_001E8E60).
    int n = category_type;
    for (int i = 0; i < 4; ++i) {
        n = (n + dir + 4) % 4;
        if ((category_type_mask >> n) & 1u) return n;
    }
    return category_type;
}

void GoPassState::build_tyre_list(const saveio::SaveData& save, const game::PartList* parts, int64_t first_L) {
    tyre_spares.clear();
    if (parts && save.usable()) {
        const uint8_t* rec = save.car_record();
        const std::vector<int> ids = game::candidates_side(*parts, save, rec, game::PartList::kTyre, tyre_side);
        for (int id : ids) {
            const bool always = game::is_always_id(id);
            const int cnt = game::store_count(save, id);
            if ((tyre_side == 1 || tyre_side == 2) && !always && cnt == 0) continue;
            game::PartList::Spare sp;
            sp.part = parts->part(id);
            sp.count = always ? 0 : cnt;
            sp.installed = false;
            tyre_spares.push_back(sp);
        }
    }
    tyre_list = ListView{};
    tyre_list.open(static_cast<int>(tyre_spares.size()), kGpTyreLines, first_L + kGpTyreTextsFrom);
}

void GoPassState::update(int64_t L, saveio::SaveData& save, const game::PartList* parts) {
    if (inner_fade_at >= 0 && L >= inner_fade_in_at) {
        const int64_t at = inner_fade_in_at;
        const Page to = inner_fade_to;
        const bool do_commit = inner_fade_commit;
        inner_fade_at = -1;
        inner_fade_in_at = -1;
        inner_fade_commit = false;
        inner_fade_in_from = at;
        if (do_commit && parts && save.usable() && tyre_part >= 0) {
            std::array<uint8_t, game::kSaveCarBytes> rec{};
            if (const uint8_t* src = save.car_record()) std::memcpy(rec.data(), src, rec.size());
            game::Fit f;
            f.part = tyre_part;
            f.side = tyre_side;
            game::fit_part(*parts, save, rec.data(), f);
            for (size_t i = 0; i < rec.size(); ++i) save.set_car_byte(i, rec[i]);
            tyre_committed = true;
        }
        page = to;
        first = at;
        exit_at = -1;
        tyre_popup_at = -1;
        tyre_popup_out = -1;
        if (page == Page::kTyreList) {
            build_tyre_list(save, parts, at);
        } else if (page == Page::kMenu) {
            menu_cursor = 3;
            label_held = true;
            from_tyres = false;
            fresh_entry = false;
            update_menu_mask(save);
        }
        blink_origin = input_from();
        return;
    }
    if (exit_at >= 0) {
        const int64_t len = (page == Page::kPractice) ? practice_out_len
                          : (page == Page::kCategoryType) ? category_type_out_len
                          : (page == Page::kTyreSide) ? kLenGpTyreSideOut
                          : kLenGpMenuOut;
        if (L >= exit_at + len) {
            const Page from = page;
            exit_at = -1;
            page = exit_to;
            first = L;
            if (page == Page::kMenu && from == Page::kCategoryType) menu_cursor = 0;
            if (page == Page::kMenu && from == Page::kPractice) menu_cursor = 2;
            if (page == Page::kMenu && from == Page::kTyreSide) menu_cursor = 3;
            from_tyres = page == Page::kMenu && from == Page::kTyreSide;
            label_held = page == Page::kMenu && (from == Page::kCategoryType || from == Page::kPractice || from == Page::kTyreSide);
            blink_origin = input_from();
            fresh_entry = false;
            update_menu_mask(save);
        }
    }
}

GoPassState::Event GoPassState::tick(int64_t L, uint16_t edges, saveio::SaveData& save, const game::PartList* parts, uint32_t raw_category_mask) {
    update(L, save, parts);
    if (fade_out_at >= 0 || inner_fade_at >= 0 || exit_at >= 0 || L < input_from()) return Event::kNone;
    const bool left = (edges & pad::kLeft) != 0;
    const bool right = (edges & pad::kRight) != 0;
    const bool up = (edges & pad::kUp) != 0;
    const bool down = (edges & pad::kDown) != 0;
    const bool l2 = (edges & pad::kL2) != 0;
    const bool r2 = (edges & pad::kR2) != 0;
    const bool ok = (edges & pad::kCross) != 0;
    const bool cancel = (edges & pad::kTriangle) != 0;

    if (page == Page::kCourse) {
        if (left || right) {
            const int dir = right ? 1 : -1;
            const int next = step_course(dir);
            if (next == course) return Event::kNone;
            course_prev = course;
            course = next;
            course_step = dir;
            course_move = L;
            blink_origin = L;
            update_menu_mask(save);
            return Event::kMove;
        }
        if (ok) {
            if (course < kGoPassLongCount && save.usable() && ((save.u32(0x49C8) >> course) & 1u) == 0) {
                save.set_s32(0x49C8, static_cast<int32_t>(save.u32(0x49C8) | (1u << course)));
                fade_out_at = L;
                fade_to_parking = false;
                fade_to_practice = false;
                fade_to_film = true;
                return Event::kEnterFilm;
            }
            page = Page::kMenu;
            menu_cursor = night == 0 && course < kGoPassLongCount ? 0 : 1;  // by day CATEGORY RACE (SEEN), else ENTER PARKING
            first = L;
            blink_origin = L + kLenGpMenuIn;
            update_menu_mask(save);
            return Event::kOk;
        }
        if (cancel) {
            fade_out_at = L;
            fade_to_parking = false;
            return Event::kExitHome;
        }
        return Event::kNone;
    }

    if (page == Page::kCategoryType) {
        if (left || right) {
            const int next = step_category_type(right ? 1 : -1);
            if (next == category_type) return Event::kNone;
            category_type = next;
            blink_origin = L;
            return Event::kMove;
        }
        if (ok) {
            if (((category_type_mask >> category_type) & 1u) == 0) return Event::kBlocked;
            fade_out_at = L;
            fade_to_category = true;
            fade_to_parking = false;
            fade_to_practice = false;
            fade_to_film = false;
            return Event::kEnterCategory;
        }
        if (cancel) {
            exit_at = L;
            exit_to = Page::kMenu;
            return Event::kCancel;
        }
        return Event::kNone;
    }

    if (page == Page::kPractice) {
        if (up || down) {
            practice_kind = 1 - practice_kind;
            blink_origin = L;
            return Event::kMove;
        }
        if (ok) {
            fade_out_at = L;
            fade_to_parking = false;
            fade_to_practice = true;
            return Event::kEnterPractice;
        }
        if (cancel) {
            exit_at = L;
            exit_to = Page::kMenu;
            return Event::kCancel;
        }
        return Event::kNone;
    }

    if (page == Page::kTyreSide) {
        if (up || down) {
            tyre_side = (tyre_side + (down ? 1 : 2)) % 3;
            blink_origin = L;
            return Event::kMove;
        }
        if (ok) {
            inner_fade_at = L;
            inner_fade_in_at = L + kGoPassFadeLen + load_waits::frames(1, 1);
            inner_fade_to = Page::kTyreList;
            inner_fade_commit = false;
            return Event::kOk;
        }
        if (cancel) {
            exit_at = L;
            exit_to = Page::kMenu;
            return Event::kCancel;
        }
        return Event::kNone;
    }

    if (page == Page::kTyreList) {
        if (cancel) {
            inner_fade_at = L;
            inner_fade_in_at = L + kGoPassFadeLen + load_waits::frames(1, 1);
            inner_fade_to = Page::kTyreSide;
            inner_fade_commit = false;
            return Event::kCancel;
        }
        if (ok) {
            if (tyre_spares.empty()) return Event::kNone;
            tyre_part = tyre_spares[static_cast<size_t>(tyre_list.cursor)].part.id;
            page = Page::kTyreDone;
            tyre_popup_at = L;
            tyre_popup_out = -1;
            blink_origin = L + kLenGpTyreDoneIn;
            return Event::kOk;
        }
        if ((up || down) && !tyre_spares.empty()) {
            return tyre_list.step(down ? 1 : -1, L) ? Event::kMove : Event::kBlocked;
        }
        if ((l2 || r2) && !tyre_spares.empty()) {
            return tyre_list.page(r2 ? 1 : -1, L) ? Event::kMove : Event::kBlocked;
        }
        return Event::kNone;
    }

    if (page == Page::kTyreDone) {
        if (ok) {
            inner_fade_at = L;
            inner_fade_in_at = L + kGoPassFadeLen + load_waits::frames(1, 1);
            inner_fade_to = Page::kMenu;
            inner_fade_commit = true;
            return Event::kOk;
        }
        if (edges != 0) return Event::kBlocked;
        return Event::kNone;
    }

    // Page::kMenu
    if (left || right) {
        const int next = step_menu(right ? 1 : -1);
        if (next == menu_cursor) return Event::kNone;
        menu_cursor = next;
        blink_origin = L;
        return Event::kMove;
    }
    if (ok) {
        if (menu_cursor == 0) {  // CATEGORY RACE (day only, guarded by menu_mask)
            category_type_mask = raw_category_mask & ~((1u << 1) | (1u << 4));
            if (category_type_mask == 0) return Event::kBlocked;
            category_type = 0;
            if (((category_type_mask >> category_type) & 1u) == 0) {
                for (int i = 0; i < 5; ++i) {
                    if ((category_type_mask >> i) & 1u) {
                        category_type = i;
                        break;
                    }
                }
            }
            exit_at = L;
            exit_to = Page::kCategoryType;
            return Event::kOk;
        }
        if (menu_cursor == 1) {  // ENTER PARKING
            fade_out_at = L;
            fade_to_category = false;
            fade_to_parking = true;
            fade_to_practice = false;
            return Event::kEnterParking;
        }
        if (menu_cursor == 2) {  // PRACTICE: menu leaves (0x9B), then page kPractice opens
            exit_at = L;
            exit_to = Page::kPractice;
            practice_kind = 0;
            return Event::kOk;
        }
        if (menu_cursor == 3) {  // TIRE EXCHANGE: menu leaves (0x9B), then page kTyreSide opens
            exit_at = L;
            exit_to = Page::kTyreSide;   // the row of the last visit is kept
            return Event::kOk;
        }
        return Event::kBlocked;
    }
    if (cancel) {
        exit_at = L;
        exit_to = Page::kCourse;
        return Event::kCancel;
    }
    return Event::kNone;
}

// ------------------------------------------------------------------ Parked rivals & helpers
int parking_env_group(int course) {
    if (course == 0 || course == 1) return 0;
    if (course == 2 || course == 3 || course == 4 || course == 10) return 1;
    if (course == 5 || course == 6 || course == 7) return 2;
    if (course == 8 || course == 9 || course == 16) return 3;
    return 4;
}

uint32_t parking_env_toc(int group, int night, int weather, int area) {
    const int a = std::clamp(area, 0, kParkingAreas - 1);
    if (group >= 0 && group <= 3) {
        const int n = night ? 1 : 0;
        const int w = std::min(std::max(weather, 0), 1);
        return 18735u + static_cast<uint32_t>(group * 20 + n * 10 + w * 5 + a);
    }
    if (group == 4) return 18735u + 80u + static_cast<uint32_t>(a);
    return 18735u + 85u;
}

int parked_rival_at(const saveio::SaveData& save, int area, int slot) {
    if (!save.usable()) return -1;
    if (area < 0 || area >= kParkingAreas || slot < 0 || slot >= kParkingSlots) return -1;
    const size_t off = kSysParkingOff + static_cast<size_t>(area * kParkingSlots + slot) * 4;
    if (off + 4 > save.sys.size()) return -1;
    const int32_t id = save.s32(off);
    return (id >= 0 && id < RivalTable::kCount) ? id : -1;
}

// FUN_0022EFF0 (go_pass.md 2.1): fill sys+0x5258 with up to 10 rivals across 5 areas x 6 slots.
void fill_parked_rivals(std::vector<uint8_t>& sys, const RivalTable& rivals, int course, uint32_t& rng_state) {
    if (sys.size() < kSysParkingOff + kParkingAreas * kParkingSlots * 4) return;
    // Clear all 30 slots to -1.
    for (int i = 0; i < kParkingAreas * kParkingSlots; ++i) {
        write_s32(sys, kSysParkingOff + static_cast<size_t>(i) * 4, -1);
    }
    game::day_impl::Rand rng(rng_state);
    uint8_t masks[kParkingAreas];
    for (int a = 0; a < kParkingAreas; ++a) masks[a] = kAreaSlotMasks[rng() % 10u];

    saveio::SaveData view;
    view.sys = sys;
    std::vector<int> cls[4];
    auto add_unique = [](std::vector<int>& v, int id) {
        if (id >= 0 && id < RivalTable::kCount && std::find(v.begin(), v.end(), id) == v.end()) v.push_back(id);
    };

    for (int id = 0; id < RivalTable::kCount; ++id) {
        const auto& r = rivals.rival(id);
        if (r.course != course) continue;
        const uint8_t* raw = rivals.raw_row(id);
        if (!rival_available(view, raw)) continue;
        const int wins = RivalTable::wins(view, id);
        const int status = RivalTable::status(view, id);
        if (wins == 0 && status == 0) continue;

        const uint32_t flags = le32(raw + 0x34);
        const uint32_t flags2 = le32(raw + 0x38);
        if (wins == 0) {
            if ((flags2 & 0x20u) != 0) {
                add_unique(cls[0], id);
            } else if (r.mark == 2) {
                add_unique(cls[1], id);
            } else if (r.mark == 1) {
                const int leader = find_team_leader(rivals, r.team);
                add_unique(cls[2], leader >= 0 ? leader : id);
            } else {
                add_unique(cls[2], id);
            }
        } else {
            const uint32_t ret_bit = view.night() ? 0x10000000u : 0x08000000u;
            if ((flags & ret_bit) != 0) add_unique(cls[3], id);
        }
    }

    int placed = 0;
    for (int c = 0; c < 4 && placed < 10; ++c) {
        std::vector<int>& list = cls[c];
        while (!list.empty() && placed < 10) {
            const size_t pick = (c == 1) ? (list.size() - 1) : static_cast<size_t>(rng() % list.size());
            const int id = list[pick];
            list.erase(list.begin() + static_cast<ptrdiff_t>(pick));

            // Pick a random area and a random free bit of its mask.
            bool put = false;
            const int a0 = static_cast<int>(rng() % kParkingAreas);
            for (int tries = 0; tries < kParkingAreas && !put; ++tries) {
                const int a = (a0 + tries) % kParkingAreas;
                uint8_t free_mask = masks[a];
                int free_slots[kParkingSlots];
                int nfree = 0;
                for (int s = 0; s < kParkingSlots; ++s) {
                    if (((free_mask >> s) & 1u) != 0 &&
                        le32(sys.data() + kSysParkingOff + static_cast<size_t>(a * kParkingSlots + s) * 4) == 0xFFFFFFFFu) {
                        free_slots[nfree++] = s;
                    }
                }
                if (nfree > 0) {
                    const int s = free_slots[rng() % static_cast<uint32_t>(nfree)];
                    write_s32(sys, kSysParkingOff + static_cast<size_t>(a * kParkingSlots + s) * 4, id);
                    masks[a] = static_cast<uint8_t>(masks[a] & ~(1u << s));
                    ++placed;
                    put = true;
                }
            }
            if (!put) break;
        }
    }
}

RivalStake rival_stake(const saveio::SaveData& save, const RivalTable& rivals, int rival_id) {
    RivalStake out;
    const uint8_t* raw = rivals.raw_row(rival_id);
    if (!raw) return out;
    // A member of a team races for the stake of the leader until that one is beaten.
    const int leader = rivals.rival(rival_id).mark == 1 ? find_team_leader(rivals, rivals.rival(rival_id).team) : -1;
    const int wins = save.usable() ? RivalTable::wins(save, leader >= 0 ? leader : rival_id) : 0;
    if (wins >= 1) {
        out.conquest = true;
        out.type = 4;  // CP
        out.value = le32(raw + 0x04);
    } else {
        const uint8_t* src = leader >= 0 && rivals.raw_row(leader) ? rivals.raw_row(leader) : raw;
        out.type = le32(src + 0x0C);
        out.value = le32(src + 0x00);
    }
    // Half the CP once the level has been failed (bits 0 and 1 of its flags).
    if ((out.type == 4 || out.type == 5) && save.usable()) {
        saveio::SaveData& sv = const_cast<saveio::SaveData&>(save);   // the view is only read here
        const game::day_impl::Sys s(sv.sys);
        if ((s.u32(0xC88 + 4u * static_cast<size_t>(game::day_impl::current_level(s))) & 3u) != 0) out.value /= 2;
    }
    return out;
}

// ------------------------------------------------------------------ ParkingState (screen 0x09)
void ParkingState::open_from_go_pass(int64_t first_L, int course_idx, const saveio::SaveData& save) {
    *this = ParkingState{};
    course = std::clamp(course_idx, 0, kGoPassCourseCount - 1);
    area = 0;
    slot = 0;
    weather = save.usable() ? save.weather() : 0;
    night = save.usable() && save.night() ? 1 : 0;
    env_group = parking_env_group(course);
    assist = save.usable() && save.u32(0x21D40) == 1 ? 1 : 0;
    state = State::kMap;
    from_card = false;
    first = map_frame_first = first_L;
    blink_origin = first_L + kLenPkMapIn;
}

void ParkingState::open_after_battle(int64_t first_L, int course_idx, int prev_area, const saveio::SaveData& save) {
    open_from_go_pass(first_L, course_idx, save);
    area = std::clamp(prev_area, 0, kParkingAreas - 1);
}

int ParkingState::first_occupied_slot(const saveio::SaveData& save, int a) const {
    for (int s = 0; s < kParkingSlots; ++s) {
        if (parked_rival_at(save, a, s) >= 0) return s;
    }
    return -1;
}

int ParkingState::step_slot(const saveio::SaveData& save, int dir) const {
    int s = slot;
    for (int i = 0; i < kParkingSlots; ++i) {
        s = (s + dir + kParkingSlots) % kParkingSlots;
        if (parked_rival_at(save, area, s) >= 0) return s;
    }
    return slot;
}

int ParkingState::step_submenu(int dir) const {
    int c = submenu;
    for (int i = 0; i < 3; ++i) {
        c = (c + dir + 3) % 3;
        if ((submenu_mask >> c) & 1u) return c;
    }
    return submenu;
}

void ParkingState::raise_known(saveio::SaveData& save, int id) const {
    if (!save.usable() || id < 0 || id >= RivalTable::kCount) return;
    const size_t row = 0x49CC + 6 * static_cast<size_t>(id);
    if (row + 5 <= save.sys.size() && save.u8(row + 4) < 2) save.set_u8(row + 4, 2);
}

void ParkingState::setup_submenu(const saveio::SaveData& save, const RivalTable& rivals, int id) {
    if (id < 0 || id >= RivalTable::kCount) {
        submenu_mask = 5;
        submenu = 0;
        return;
    }
    const auto& r = rivals.rival(id);
    const int leader = (r.mark == 1) ? find_team_leader(rivals, r.team) : -1;
    if (leader >= 0 && RivalTable::wins(save, leader) == 0) {
        submenu_mask = 6;
        submenu = 1;
    } else {
        submenu_mask = 7;  // class 0: battle(1) | profile(2) | course info(4)
        submenu = 0;
    }
}

int64_t ParkingState::input_from() const {
    switch (state) {
    case State::kMap: return first + kLenPkMapIn;
    case State::kCard:
    case State::kCard2: {
        int64_t at = first + kLenPkCardIn;
        if (slot_step != 0 && slot_move >= 0) at = std::max(at, slot_move + kLenPkCardSlide);
        return at;
    }
    case State::kTalk: return first + kLenPkTalkIn;
    case State::kSubmenu: return first + kLenPkSubIn;
    case State::kData: return first + kLenPkDataIn;
    case State::kProfile: return first + kLenPkProfileIn;
    case State::kShiftAssist: return first + kLenPkPopupIn;
    }
    return first;
}

constexpr int64_t kCarsBlack = 6, kCarsRead = 41;

void ParkingState::back_from_info(int64_t first_L) {
    info_at = -1;
    from_info = true;
    state = State::kSubmenu;
    submenu = 2;
    // The original reads the cars again: black, then the ring in place of the picture (SEEN gp6).
    first_L += load_waits::frames(kCarsBlack);
    cars_ready = load_waits::reference ? first_L + kCarsRead : -1;
    cars_from = first_L;
    first = sub_first = map_frame_first = first_L;
    blink_origin = first_L + kLenPkSubIn;
}

int ParkingState::a128(int64_t L) const {
    if (info_at >= 0) return static_cast<int>(128 * std::clamp<int64_t>(L - info_at, 0, kGoPassFadeLen) / kGoPassFadeLen);
    if (fade_out_at >= 0) {
        const int64_t k = L - fade_out_at;
        if (k >= kGoPassFadeLen) return 128;
        if (k > 0) return static_cast<int>(128 * k / kGoPassFadeLen);
        return 0;
    }
    const int64_t c = L - map_frame_first + 1;
    if (c < 1 && cars_ready >= 0) return 128;
    if (c >= 1 && c < kGoPassFadeInLen - 1) return static_cast<int>(128 * (kGoPassFadeInLen - c) / kGoPassFadeInLen);
    return 0;
}

void ParkingState::update(int64_t L, const saveio::SaveData& save, const RivalTable& rivals) {
    if (exit_at >= 0) {
        int64_t len = 0;
        if (state == State::kTalk) len = kLenPkTalkOut;
        else if (state == State::kSubmenu) len = exit_to == State::kCard ? kLenPkTalkOut : kLenPkSubOut;
        else if (state == State::kData) len = kLenPkDataOut;
        else if (state == State::kProfile) len = kLenPkProfileOut;
        else if (state == State::kShiftAssist) len = kLenPkPopupOut;
        if (L >= exit_at + len) {
            exit_at = -1;
            state = exit_to;
            first = L;
            if (state == State::kSubmenu) sub_first = L;
            if (state == State::kCard || state == State::kCard2) first = card_first;   // the card has been there all the time
            blink_origin = input_from();
            if (state == State::kCard || state == State::kCard2) {
                (void)rivals;
                (void)save;
            }
        }
    }
    if (cam_move_at >= 0 && L >= cam_move_at + kCamMoveFrames) {
        cam_move_at = -1;
        cam_prev_slot = cam_slot;
    }
}

ParkingState::Event ParkingState::tick(int64_t L, uint16_t edges, saveio::SaveData& save, const RivalTable& rivals) {
    update(L, save, rivals);
    if (fade_out_at >= 0 || info_at >= 0 || exit_at >= 0 || L < input_from()) return Event::kNone;
    const bool left = (edges & pad::kLeft) != 0;
    const bool right = (edges & pad::kRight) != 0;
    const bool up = (edges & pad::kUp) != 0;
    const bool down = (edges & pad::kDown) != 0;
    const bool l2 = (edges & pad::kL2) != 0;
    const bool r2 = (edges & pad::kR2) != 0;
    const bool r1 = (edges & pad::kR1) != 0;
    const bool ok = (edges & pad::kCross) != 0;
    const bool cancel = (edges & pad::kTriangle) != 0;

    if (state == State::kMap) {
        if (left || right || l2 || r2) {
            const int dir = (right || r2) ? 1 : -1;
            area = (area + dir + kParkingAreas) % kParkingAreas;
            blink_origin = L;
            return Event::kMove;
        }
        if (ok) {
            const int s = first_occupied_slot(save, area);
            if (s < 0) return Event::kBlocked;  // area with no rival
            slot = slot_prev = s;
            slot_step = 0;
            cam_slot = cam_prev_slot = s;
            cam_move_at = -1;
            state = State::kCard;
            first = card_first = L;
            blink_origin = L + kLenPkCardIn;
            raise_known(save, parked_rival_at(save, area, slot));
            return Event::kAreaChanged;
        }
        if (cancel) {
            fade_out_at = L;
            fade_to_battle = false;
            return Event::kBackToGoPass;
        }
        return Event::kNone;
    }

    if (state == State::kCard || state == State::kCard2) {
        if (l2 || r2) {
            const int dir = r2 ? 1 : -1;
            area = (area + dir + kParkingAreas) % kParkingAreas;
            const int s = first_occupied_slot(save, area);
            slot = slot_prev = (s >= 0 ? s : 0);
            slot_step = 0;
            cam_slot = cam_prev_slot = slot;
            cam_move_at = -1;
            state = (state == State::kCard) ? State::kCard2 : State::kCard;
            first = card_first = L;
            blink_origin = L + kLenPkCardIn;
            if (s >= 0) raise_known(save, parked_rival_at(save, area, slot));
            return Event::kAreaChanged;
        }
        if (left || right) {
            const int id = current_rival(save);
            if (id < 0) return Event::kNone;
            const int dir = right ? 1 : -1;
            const int next = step_slot(save, dir);
            if (next == slot) return Event::kNone;
            slot_prev = slot;
            slot = next;
            slot_step = dir;
            slot_move = L;
            cam_prev_slot = cam_slot;
            cam_slot = slot;
            cam_move_at = L;
            raise_known(save, current_rival(save));
            return Event::kSlotChanged;
        }
        if (r1) {
            if (current_rival(save) < 0) return Event::kBlocked;
            state = State::kData;
            first = L;
            return Event::kOk;
        }
        if (ok) {
            if (current_rival(save) < 0) return Event::kBlocked;
            state = State::kTalk;
            first = talk_first = L;
            blink_origin = L + kLenPkTalkIn;
            return Event::kOk;
        }
        if (cancel) {
            state = State::kMap;
            from_card = true;
            first = L;
            blink_origin = L + kLenPkMapIn;
            return Event::kCancel;
        }
        return Event::kNone;
    }

    if (state == State::kTalk) {
        if (ok) {
            setup_submenu(save, rivals, current_rival(save));
            state = State::kSubmenu;
            first = sub_first = L;
            blink_origin = L + kLenPkSubIn;
            return Event::kOk;
        }
        if (cancel) {
            exit_at = L;
            exit_to = State::kCard;
            return Event::kCancel;
        }
        return Event::kNone;
    }

    if (state == State::kData || state == State::kProfile) {
        if (cancel) {
            exit_at = L;
            exit_to = state == State::kData ? State::kCard : State::kSubmenu;
            return Event::kCancel;
        }
        if (state == State::kProfile && (up || down)) {
            const int next = text + (down ? 1 : -1);
            if (next < 0 || next >= text_steps) return Event::kBlocked;
            text = next;
            blink_origin = L;
            return Event::kMove;
        }
        return Event::kNone;
    }

    if (state == State::kSubmenu) {
        if (left || right) {
            const int next = step_submenu(right ? 1 : -1);
            if (next == submenu) return Event::kNone;
            submenu = next;
            blink_origin = L;
            return Event::kMove;
        }
        if (ok) {
            if (submenu == 1) {
                if (current_rival(save) < 0) return Event::kBlocked;
                state = State::kProfile;
                first = L;
                text = 0;
                blink_origin = L + kLenPkProfileIn;
                return Event::kOk;
            }
            if (submenu == 2) {
                if (current_rival(save) < 0) return Event::kBlocked;
                info_at = L;
                return Event::kCourseData;
            }
            const int id = current_rival(save);
            if (id < 0) return Event::kBlocked;
            const auto& r = rivals.rival(id);
            if (r.mark == 1) {
                const int leader = find_team_leader(rivals, r.team);
                if (leader >= 0 && RivalTable::wins(save, leader) == 0) {
                    state = State::kTalk;
                    first = talk_first = L;
                    return Event::kBlocked;
                }
            }
            const RivalStake stake = rival_stake(save, rivals, id);
            if ((stake.type == 4 || stake.type == 5) &&
                static_cast<int64_t>(stake.value) > static_cast<int64_t>(std::max<int32_t>(0, save.cp_k()))) {
                return Event::kBlocked;
            }
            assist = save.usable() && save.u32(0x21D40) == 1 ? 1 : 0;  // default NO unless MISSION=AT
            state = State::kShiftAssist;
            first = popup_first = L;
            blink_origin = L + kLenPkPopupIn;
            return Event::kOk;
        }
        if (cancel) {
            exit_at = L;
            exit_to = from_info ? State::kCard : State::kTalk;
            from_info = false;
            return Event::kCancel;
        }
        return Event::kNone;
    }

    // State::kShiftAssist
    if (up || down) {
        assist = 1 - assist;
        blink_origin = L;
        return Event::kMove;
    }
    if (ok) {
        battle_req.rival_id = current_rival(save);
        battle_req.course = course;
        battle_req.area = area;
        battle_req.shift_assist = (assist == 1);
        fade_out_at = L;
        fade_to_battle = true;
        return Event::kStartBattle;
    }
    if (cancel) {
        exit_at = L;
        exit_to = State::kSubmenu;
        return Event::kCancel;
    }
    return Event::kNone;
}

}  // namespace garage
