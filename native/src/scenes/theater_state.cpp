#include "scenes/theater_state.h"

#include "input/pad_state.h"

namespace theater {

void Theater::enter(int64_t from) {
    page_from = from;
    page_out = -1;
    const int64_t at = from + length_in() + 1;
    if (page == Page::kMenu) {
        back_from = from;
        back_in = true;
        item_blink = at;
    } else {
        list().open(page == Page::kFilms ? kFilms : page == Page::kSongs ? kSongs : kEffects, page == Page::kFilms ? kFilmCells : kLines, at);
        mark_from = from;
    }
}

void Theater::open(int64_t from) {
    *this = Theater{};
    films.cyclic = true;
    films.scroll_len = 11;
    first = from;
    enter(from + 1);   // the fade is one label ahead
}

void Theater::back_from_battle(int64_t from) {
    open(from);
    item = kRivalBattle;
}

void Theater::back_to_films(int64_t from) {
    first = back_from = from;
    back_in = false;
    leave = -1;
    page = Page::kFilms;
    enter(from);
}

void Theater::update(int64_t L) {
    if (page_out < 0 || L < next_from()) return;
    const int64_t at = next_from();
    page = next;
    if (page == Page::kSongs) songs = {};
    if (page == Page::kEffects) effects = {};
    enter(at);
}

void Theater::turn(int64_t L, Page to) {
    next = to;
    page_out = L;
}

Theater::Event Theater::tick(int64_t L, uint16_t edges) {
    if (!steady(L) || leave >= 0) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross) || pressed(pad::kCircle), cancel = pressed(pad::kTriangle) || pressed(pad::kSquare);
    const bool aside = page == Page::kMenu || page == Page::kFilms;
    const int step = pressed(aside ? pad::kRight : pad::kDown) ? 1 : pressed(aside ? pad::kLeft : pad::kUp) ? -1 : 0;
    if (page == Page::kMenu) {
        if (cancel || (ok && item == kExit)) {
            leave = L;
            to_film = false;
            return Event::kLeave;
        }
        if (ok) {
            if (item == kRivalBattle) {
                leave = L;
                to_battle = true;
                return Event::kOk;
            }
            turn(L, item == kMovie ? Page::kFilms : item == kSoundTest ? Page::kSongs : Page::kEffects);
            return Event::kOk;
        }
        if (step == 0) return Event::kNone;
        item = (item + step + kItems) % kItems;
        item_blink = L;
        return Event::kMove;
    }
    garage::ListView& l = list();
    if (cancel) {
        if (page == Page::kSongs && playing >= 0) {
            playing = -1;
            return Event::kStopSong;
        }
        turn(L, Page::kMenu);
        return Event::kCancel;
    }
    if (ok) {
        if (page == Page::kFilms) {
            leave = L;
            to_film = true;
            return Event::kFilm;
        }
        if (page == Page::kSongs && playing < 0) mark_from = L;
        playing = l.cursor;
        return page == Page::kSongs ? Event::kPlaySong : Event::kPlayEffect;
    }
    if (step == 0 || l.scrolled(L) >= 0) return Event::kNone;
    const bool moved = l.step(step, L);
    l.arrows = L;
    if (page != Page::kEffects) return moved ? Event::kMove : Event::kBlocked;
    playing = -1;
    return moved ? Event::kEffectMove : Event::kEffectBlocked;
}

int film_file(int entry) { return entry <= 0 ? 0 : entry < Theater::kFilms - 1 ? entry + 2 : 2; }

int song_of(int entry) {
    static constexpr int kFirst[10] = {0, 1, 2, 3, 0x49, 0x4A, 4, 5, 0x47, 0x48};
    if (entry < 10) return kFirst[std::max(entry, 0)];
    return entry < 0x2C ? entry - 4 : entry < 0x30 ? entry - 3 : entry - 1;
}

void effect_of(int entry, int& program, int& note) {
    static constexpr int kPrograms[Theater::kEffects] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 0xB, 0xA, 0xE, 0xE, 0xE, 0xF, 0x10, 0x12, 0x16, 0x15};
    program = kPrograms[std::clamp(entry, 0, Theater::kEffects - 1)];
    note = entry == 13 ? 0x3D : entry == 14 ? 0x3E : 0x3C;
}

}  // namespace theater
