#pragma once
// KAIDO THEATER (screen 0x0E, native/docs/scenes/kaido_theater.md): its menu, the films, SOUND TEST and S.E. TEST as a function of
// the reference label L (home_state.h). Playing a film or a sound is up to the scene.
#include <algorithm>
#include <array>
#include <cstdint>

#include "scenes/list_view.h"
#include "scenes/load_waits.h"

namespace theater {

constexpr int64_t kFadeOut = 40;       // to HOME or to a film
constexpr int64_t kFadeInLen = 20;
inline int64_t home_delay() { return kFadeOut + load_waits::frames(14, 1); }
inline int64_t film_delay() { return load_waits::frames(33, 1); }               // black .. first picture of a film
inline int64_t film_back_delay() { return load_waits::frames(95, 1); }          // end of a film .. its page

struct Theater {
    enum class Page { kMenu, kFilms, kSongs, kEffects };
    enum Item { kMovie, kSoundTest, kSeTest, kRivalBattle, kExit, kItems };
    // What the scene has to do after a press.
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel, kFilm, kPlaySong, kStopSong, kPlayEffect, kEffectMove, kEffectBlocked, kLeave };
    static constexpr int kFilms = 40, kFilmCells = 6, kSongs = 55, kEffects = 20, kLines = 8;

    void open(int64_t from);            // from HOME
    void back_to_films(int64_t from);   // from a film
    void back_from_battle(int64_t from);   // from the RIVAL BATTLE: the menu with the cursor on it
    void update(int64_t L);             // before the input and before drawing
    Event tick(int64_t L, uint16_t edges);

    int64_t length_in() const { return page == Page::kMenu ? 35 : page == Page::kFilms ? 41 : 26; }
    int64_t length_out() const { return page == Page::kMenu || page == Page::kFilms ? 17 : 16; }
    int64_t next_from() const { return page_out + length_out() + 1; }
    int64_t steady_from() const { return page_from + length_in(); }
    bool steady(int64_t L) const { return L > steady_from() && page_out < 0; }
    garage::ListView& list() { return page == Page::kFilms ? films : page == Page::kSongs ? songs : effects; }
    const garage::ListView& list() const { return const_cast<Theater*>(this)->list(); }

    int64_t first = 0;
    Page page = Page::kMenu, next = Page::kMenu;
    int64_t page_from = 0, page_out = -1;
    int64_t back_from = 0;     // start of the backdrop's movement
    bool back_in = true;       // it comes in with the menu; after a film it is just there
    int64_t leave = -1;        // press that leaves the screen
    bool to_film = false;
    bool to_battle = false;    // `leave` goes to the RIVAL BATTLE
    int item = 0;
    int64_t item_blink = 0;
    garage::ListView films, songs, effects;
    int playing = -1;          // entry with the loudspeaker
    int64_t mark_from = 0;     // start of its blinking

private:
    void turn(int64_t L, Page to);
    void enter(int64_t from);
};

// The picture is some labels behind the input: the states of the last labels.
struct TheaterLog {
    std::array<Theater, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const Theater& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const Theater& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

int film_file(int entry);                          // FUN_0027B960: index in the file table of the ELF
int song_of(int entry);                            // FUN_0027B770: audio::Song
void effect_of(int entry, int& program, int& note);   // FUN_0027B690 / FUN_0027B650

}  // namespace theater
