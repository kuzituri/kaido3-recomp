#include "scenes/category_state.h"

#include <algorithm>

#include "input/pad_state.h"

namespace garage {

void CategoryState::open(int64_t first_L, int course_idx, int scr_type,
                         const game::CategoryTable& table, const saveio::SaveData& save,
                         const CategorySeqLens& lens) {
    *this = CategoryState{};
    course = std::clamp(course_idx, 0, kGoPassLongCount - 1);
    screen_type = scr_type;
    assist = (save.usable() && save.u32(0x21D40) != 0) ? 0 : 1;
    prev_state = -1;
    from_info = false;
    if (scr_type == 1) {
        table_idx = 3;
        gym_level = 0;
        gym_mode = 0;
        gym_prev_level = 0;
        state = State::kGymkhana;
    } else {
        table_idx = std::max(0, game::CategoryTable::screen_type_to_table(scr_type));
        event_list = table.course_events(save, course, table_idx);
        cursor = 0;
        state = State::kEvents;
    }
    icon = 0;
    frame_first = first = first_L;
    blink_origin = input_from(lens);
}

void CategoryState::open_gymkhana_after_race(int64_t first_L, int course_idx, int level, int mode,
                                             const saveio::SaveData& save, const CategorySeqLens& lens) {
    *this = CategoryState{};
    course = std::clamp(course_idx, 0, kGoPassLongCount - 1);
    screen_type = 1;
    table_idx = 3;
    gym_level = std::clamp(level, 0, 9);
    gym_prev_level = gym_level;
    gym_mode = std::clamp(mode, 0, 1);
    assist = (save.usable() && save.u32(0x21D40) != 0) ? 0 : 1;
    state = State::kGymkhana;
    prev_state = -1;
    from_info = false;
    icon = 0;
    frame_first = first = first_L;
    blink_origin = input_from(lens);
}

void CategoryState::open_after_race(int64_t first_L, int course_idx, int scr_type, int event_index,
                                    const game::CategoryTable& table, const saveio::SaveData& save,
                                    const CategorySeqLens& lens) {
    open(first_L, course_idx, scr_type, table, save, lens);
    for (size_t i = 0; i < event_list.size(); ++i) {
        if (event_list[i] == event_index) {
            cursor = static_cast<int>(i);
            event_prev_cursor = cursor;
            break;
        }
    }
}

void CategoryState::back_from_info(int64_t first_L, const CategorySeqLens& lens) {
    info_at = -1;
    prev_state = -1;
    from_info = true;
    state = State::kIcons;
    icon = 2;  // COURSE DATA
    frame_first = first = icons_first = first_L;
    blink_origin = input_from(lens);
}

void CategoryState::push(State s) {
    if (history_len < static_cast<int>(history.size())) history[static_cast<size_t>(history_len++)] = s;
}

CategoryState::State CategoryState::pop() {
    if (history_len > 0) return history[static_cast<size_t>(--history_len)];
    return State::kEvents;
}

int64_t CategoryState::input_from(const CategorySeqLens& lens) const {
    switch (state) {
    case State::kEvents: {
        int64_t at = first;
        if (prev_state < 0) at += std::max({lens.events_in, lens.photo_in, lens.logo_in, lens.data_in});
        else if (prev_state == static_cast<int>(State::kIcons)) at += lens.rows_in;
        if (event_move_at >= 0) {
            at = std::max(at, event_move_at + std::max({lens.name_next, lens.logo_next, lens.photo_swap}));
        }
        return at;
    }
    case State::kIcons:
        if (prev_state == static_cast<int>(State::kAssist)) return first;
        return first + lens.icons_in;
    case State::kHelp:
    case State::kGymkhanaHelp: {
        int64_t at = first + std::max(lens.help_in, lens.help_data_in);
        if (help_scroll_at >= 0) {
            at = std::max(at, help_scroll_at + std::max(lens.help_scroll_up, lens.help_scroll_down));
        }
        return at;
    }
    case State::kGymkhana: {
        int64_t at = first;
        if (prev_state < 0) at += std::max({lens.events_in, lens.gym_in, lens.gym_photo_in});
        else if (prev_state == static_cast<int>(State::kGymkhanaIcons)) at += lens.gym_from_icons;
        if (gym_move_at >= 0) {
            at = std::max(at, gym_move_at + std::max(lens.gym_level_next, lens.gym_level_prev));
        }
        return at;
    }
    case State::kGymkhanaIcons:
        if (prev_state == static_cast<int>(State::kAssist)) return first;
        return first + lens.gym_icons_in;
    case State::kAssist:
        return first + lens.popup_in;
    case State::kRefused:
        return first + lens.notice_in;
    }
    return first;
}

int CategoryState::a128(int64_t L) const {
    if (info_at >= 0) {
        return static_cast<int>(128 * std::clamp<int64_t>(L - info_at, 0, kGoPassFadeLen) / kGoPassFadeLen);
    }
    if (fade_out_at >= 0) {
        const int64_t k = L - fade_out_at;
        if (k >= kGoPassFadeLen) return 128;
        if (k > 0) return static_cast<int>(128 * k / kGoPassFadeLen);
        return 0;
    }
    const int64_t c = L - frame_first + 1;
    if (c >= 1 && c < kGoPassFadeInLen - 1) {
        return static_cast<int>(128 * (kGoPassFadeInLen - c) / kGoPassFadeInLen);
    }
    return 0;
}

void CategoryState::update(int64_t L, const CategorySeqLens& lens) {
    if (event_move_at >= 0) {
        const int64_t len = std::max({lens.name_next, lens.logo_next, lens.photo_swap});
        if (L >= event_move_at + len) {
            event_move_at = -1;
            event_move_dir = 0;
            event_prev_cursor = cursor;
        }
    }
    if (help_scroll_at >= 0) {
        const int64_t len = help_scroll_dir < 0 ? lens.help_scroll_up : lens.help_scroll_down;
        if (L >= help_scroll_at + len) {
            help_scroll_at = -1;
            help_scroll_dir = 0;
        }
    }
    if (gym_move_at >= 0) {
        const int64_t len = gym_move_dir > 0 ? lens.gym_level_next : lens.gym_level_prev;
        if (L >= gym_move_at + len) {
            gym_move_at = -1;
            gym_move_dir = 0;
            gym_prev_level = gym_level;
        }
    }
    if (exit_at >= 0) {
        int64_t len = 0;
        if (state == State::kIcons) len = lens.icons_out;
        else if (state == State::kGymkhanaIcons) len = lens.gym_icons_out;
        else if (state == State::kHelp || state == State::kGymkhanaHelp) len = std::max(lens.help_out, lens.help_data_out);
        else if (state == State::kAssist) len = lens.popup_out;
        else if (state == State::kRefused) len = lens.notice_out;
        if (L >= exit_at + len) {
            prev_state = static_cast<int>(state);
            exit_at = -1;
            state = exit_to;
            first = L;
            blink_origin = input_from(lens);
        }
    }
}

CategoryState::Event CategoryState::tick(int64_t L, uint16_t edges,
                                         const game::CategoryTable& table,
                                         const saveio::SaveData& save,
                                         const std::vector<uint8_t>& car_db,
                                         const game::CategoryCarMetrics* metrics,
                                         const CategorySeqLens& lens) {
    update(L, lens);
    if (fade_out_at >= 0 || info_at >= 0 || exit_at >= 0 || L < input_from(lens)) return Event::kNone;

    const bool left = (edges & pad::kLeft) != 0;
    const bool right = (edges & pad::kRight) != 0;
    const bool up = (edges & pad::kUp) != 0;
    const bool down = (edges & pad::kDown) != 0;
    const bool r1 = (edges & pad::kR1) != 0;
    const bool ok = (edges & pad::kCross) != 0;
    const bool cancel = (edges & pad::kTriangle) != 0;

    if (state == State::kEvents) {
        if (left || right) {
            if (event_list.empty()) return Event::kNone;
            const int dir = right ? 1 : -1;
            const int next = std::clamp(cursor + dir, 0, static_cast<int>(event_list.size()) - 1);
            if (next == cursor) return Event::kNone;
            event_prev_cursor = cursor;
            cursor = next;
            event_move_dir = dir;
            event_move_at = L;
            return Event::kMove;
        }
        if (r1) {
            const game::CategoryEvent* ev = current_event(table);
            if (!ev) return Event::kBlocked;
            push(State::kEvents);
            prev_state = static_cast<int>(State::kEvents);
            state = State::kHelp;
            first = L;
            help_top = 0;
            help_scroll_at = -1;
            help_scroll_dir = 0;
            help_total = 0;
            if (save.usable()) {
                const int owned = save.owned_cars();
                for (int i = std::min(save.current_index(), 0); i < owned; ++i) {   // -1: a rival's car comes first
                    saveio::SaveData sv = save;
                    sv.select_car(i);
                    if (game::category_entry_ok(save, *ev, sv.car_record(), car_db, nullptr)) ++help_total;
                }
            }
            return Event::kOk;
        }
        if (ok) {
            const game::CategoryEvent* ev = current_event(table);
            if (!ev) return Event::kBlocked;
            const uint8_t* car_rec = save.usable() ? save.car_record() : nullptr;
            const game::CategoryCheck chk = table.check(save, *ev, car_rec, car_db, metrics);
            if (!chk.ok) {
                refused_state = chk.state;
                refused_msg = chk.msg_id;
                refused_param = chk.param;
                push(State::kEvents);
                prev_state = static_cast<int>(State::kEvents);
                state = State::kRefused;
                first = L;
                return Event::kBlocked;
            }
            push(State::kEvents);
            prev_state = static_cast<int>(State::kEvents);
            from_info = false;
            state = State::kIcons;
            icon = 0;
            first = icons_first = L;
            blink_origin = input_from(lens);
            return Event::kOk;
        }
        if (cancel) {
            fade_out_at = L;
            fade_to_go_pass = true;
            return Event::kBackToGoPass;
        }
        return Event::kNone;
    }

    if (state == State::kIcons) {
        if (left || right) {
            const int dir = right ? 1 : -1;
            const int next = std::clamp(icon + dir, 0, 2);
            if (next == icon) return Event::kNone;
            icon = next;
            blink_origin = L;
            return Event::kMove;
        }
        if (ok) {
            const game::CategoryEvent* ev = current_event(table);
            if (icon == 0) {  // ENTRY
                // Kinds 3 / 4 (FL / LF) are not ported yet.
                if (!ev || ev->kind == 3 || ev->kind == 4) return Event::kBlocked;
                push(State::kIcons);
                prev_state = static_cast<int>(State::kIcons);
                assist = (save.usable() && save.u32(0x21D40) != 0) ? 0 : 1;
                state = State::kAssist;
                first = L;
                blink_origin = input_from(lens);
                return Event::kOk;
            }
            if (icon == 1) {  // PADDOCK not ported
                return Event::kBlocked;
            }
            if (icon == 2) {  // COURSE DATA
                if (!ev) return Event::kBlocked;
                info_at = L;
                return Event::kCourseData;
            }
        }
        if (cancel) {
            exit_at = L;
            exit_to = pop();
            return Event::kCancel;
        }
        return Event::kNone;
    }

    if (state == State::kGymkhana) {
        if (left || right) {
            const int dir = right ? 1 : -1;
            const int next = std::clamp(gym_level + dir, 0, 9);
            if (next == gym_level) return Event::kNone;
            gym_prev_level = gym_level;
            gym_level = next;
            gym_move_dir = dir;
            gym_move_at = L;
            return Event::kMove;
        }
        if (up || down) {
            const int next = std::clamp(gym_mode + (down ? 1 : -1), 0, 1);
            if (next == gym_mode) return Event::kNone;
            gym_mode = next;
            blink_origin = L;
            return Event::kMove;
        }
        if (r1) {
            push(State::kGymkhana);
            prev_state = static_cast<int>(State::kGymkhana);
            state = State::kGymkhanaHelp;
            first = L;
            help_top = 0;
            help_scroll_at = -1;
            help_scroll_dir = 0;
            help_total = 0;
            if (save.usable()) {
                const int owned = save.owned_cars();
                help_total = owned - std::min(save.current_index(), 0);
            }
            return Event::kOk;
        }
        if (ok) {
            // gymkhana.md 1.1: no check at all in state 3.
            push(State::kGymkhana);
            prev_state = static_cast<int>(State::kGymkhana);
            from_info = false;
            state = State::kGymkhanaIcons;
            icon = 0;
            first = icons_first = L;
            blink_origin = input_from(lens);
            return Event::kOk;
        }
        if (cancel) {
            fade_out_at = L;
            fade_to_go_pass = true;
            return Event::kBackToGoPass;
        }
        return Event::kNone;
    }

    if (state == State::kGymkhanaIcons) {
        if (left || right) {
            const int dir = right ? 1 : -1;
            const int next = std::clamp(icon + dir, 0, 1);
            if (next == icon) return Event::kNone;
            icon = next;
            blink_origin = L;
            return Event::kMove;
        }
        if (ok) {
            if (icon == 0) {  // ENTRY
                push(State::kGymkhanaIcons);
                prev_state = static_cast<int>(State::kGymkhanaIcons);
                assist = (save.usable() && save.u32(0x21D40) != 0) ? 0 : 1;
                state = State::kAssist;
                first = L;
                blink_origin = input_from(lens);
                return Event::kOk;
            }
            // icon == 1: COURSE DATA for gymkhana (screen 4) is not known.
            return Event::kBlocked;
        }
        if (cancel) {
            exit_at = L;
            exit_to = pop();
            return Event::kCancel;
        }
        return Event::kNone;
    }

    if (state == State::kHelp || state == State::kGymkhanaHelp) {
        if (up || down) {
            const int max_top = std::max(0, help_total - 3);
            const int dir = down ? 1 : -1;
            const int next = std::clamp(help_top + dir, 0, max_top);
            if (next == help_top) return Event::kNone;
            help_top = next;
            help_scroll_dir = dir;
            help_scroll_at = L;
            return Event::kMove;
        }
        if (r1 || ok || cancel) {
            exit_at = L;
            exit_to = pop();
            return Event::kCancel;
        }
        return Event::kNone;
    }

    if (state == State::kRefused) {
        if (ok || cancel) {
            exit_at = L;
            exit_to = pop();
            return ok ? Event::kOk : Event::kCancel;
        }
        return Event::kNone;
    }

    // State::kAssist (0 YES, 1 NO)
    if (up || down) {
        assist = 1 - assist;
        blink_origin = L;
        return Event::kMove;
    }
    if (ok) {
        fade_out_at = L;
        fade_to_go_pass = false;
        return Event::kStartRace;
    }
    if (cancel) {
        exit_at = L;
        exit_to = pop();
        return Event::kCancel;
    }
    return Event::kNone;
}

}  // namespace garage
