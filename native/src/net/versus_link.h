#pragma once
// VS BATTLE between two PCs (native/docs/netplay.md): what the players tell each other around the race, and the key F8 with the
// connection codes. The host is player 1 and chooses the course and the rules; every player chooses a car at the own PC.
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "game/drive_input.h"
#include "input/pad_state.h"
#include "net/session.h"
#include "vfs/file_source.h"

namespace net {

// A car as chosen on the pages of VS BATTLE, with the controls of its player.
struct CarChoice {
    std::array<uint8_t, 0xD8> record{};
    int maker = 0, drive = 0;
    bool stock = true;         // NORMAL CAR, else one of the own save
    bool automatic = true;
    game::DriveSetup setup;
};
struct RaceChoice {
    int course = 0, dir = 0, weather = 0, night = 0, mode = 0;   // course and weather as the menus count them
    bool collide = true;
};

class VersusLink {
public:
    struct Setup {
        const IFileSource* game = nullptr;
        std::string program;       // path of this exe
        uint16_t port = kDefaultPort;
        bool local_only = false;   // 127.0.0.1 (tests)
        bool log_ticks = false;    // the state after every tick (tests)
        bool quiet = false;        // boxes go to the log and are answered with yes (tests)
        Trouble trouble;
    };
    void init(const Setup& s) { setup_ = s; }
    bool start_host(uint64_t session, std::string& err);
    bool start_join(uint64_t session, const std::vector<Endpoint>& at, std::string& err);
    bool ask_outside();                // --net-ask: tries the STUN server only
    void key();                        // F8: host, join or leave, by the text on the clipboard. Shows message boxes
    void poll(uint64_t now_ns);
    void leave();

    bool active() const { return s_ && s_->state() != State::kOff; }
    bool connected() const { return s_ && s_->state() == State::kConnected; }
    bool host() const { return s_ && s_->host(); }
    std::string status(uint64_t now_ns) const;   // a line for the window, "" = none (ASCII)

    void send_car(const CarChoice& c);                        // the guest is ready
    bool peer_ready() const { return peer_car_.has_value(); }
    CarChoice take_car();                                     // host
    void send_race(const RaceChoice& r, const CarChoice& c);  // the host starts the race
    bool take_race(RaceChoice& r, CarChoice& c);              // guest

    // The race, between race_begins() and race_ends(). clock(): once for every tick of this PC, with its own pad; false = this tick does not run.
    // next(): pads of the next tick that counts (those of both players are there), then ticked() with the state after it. ahead(): the ticks after
    // those up to now, with the own pad as it was and a guess for the other player.
    void race_begins();
    void race_ends();
    bool racing() const { return racing_ && connected(); }
    bool clock(const PadInput& own, uint64_t now_ns);
    bool next(PadFrame out[2]);
    std::vector<std::array<PadFrame, 2>> ahead() const;
    void ticked(uint32_t state_hash);
    void shown(uint64_t ns);           // the tick is done; how long all its steps took

private:
    bool open(std::string& err);
    std::vector<Endpoint> addresses();   // of this PC, and the one seen from outside (asks the STUN server, waits for up to 3 s)
    bool box(const std::string& text, const char* yes = nullptr, bool error = false);   // true: the button `yes`
    std::string give_code();
    const Identity& identity();
    Setup setup_;
    std::optional<Session> s_;
    std::optional<Identity> me_;
    std::optional<CarChoice> peer_car_;
    std::optional<std::pair<RaceChoice, CarChoice>> race_;
    PadTracker trackers_[2];
    uint64_t shown_ = 0, stood_ = 0, guessed_ = 0;   // of this race: ticks, times the clock stood still, ticks shown before they counted
    uint64_t longest_ = 0, spent_ = 0, spent_max_ = 0;   // ns
    void report() const;
    bool racing_ = false;
    bool was_connected_ = false;
    Endpoint told_;                     // address from outside in the code that was given away
    std::vector<uint64_t> hosted_;      // sessions of this PC: their codes may still be on the clipboard
    uint64_t lost_at_ = 0, waits_from_ = 0;
};

}  // namespace net
