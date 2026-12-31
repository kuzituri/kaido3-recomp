#pragma once
// Direct connection of two PCs for VS BATTLE (native/docs/netplay.md). One UDP socket, no server.
// Two channels share every packet: small ordered messages that always arrive (send / receive) and the stream of pad inputs of the
// race (a tick counts only when the inputs of both players for it are there; what is shown before is a guess). Everything runs on the calling thread and never blocks.
#include <array>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <vector>

#include "input/pad_state.h"

namespace net {

constexpr uint16_t kDefaultPort = 27015;
constexpr size_t kMaxMessage = 512;    // bytes of one message
constexpr int kHashEvery = 30;         // ticks between two compared states

struct Endpoint {
    std::array<uint8_t, 16> ip{};      // IPv6, or an IPv4 address mapped into it (::ffff:a.b.c.d)
    uint16_t port = 0;
    bool operator==(const Endpoint&) const = default;
};
bool parse_endpoint(const std::string& text, Endpoint& out);   // "1.2.3.4:5", "[::1]:5"; numeric only, no name lookup. Without a port: kDefaultPort
std::string to_string(const Endpoint& e);

// What the players hand to each other: the session number and the addresses at which one of them may be reached.
struct Code {
    uint64_t session = 0;
    bool host = false;                 // written by the host
    std::vector<Endpoint> at;          // at most 8
};
// "KAIDO3-" + base32 (RFC 4648 letters, no padding) of: version byte 1, flags (bit 0 host), session (8, little endian), count, count x (16 + 2 little endian), CRC-32 (4).
std::string encode(const Code& c);
bool decode(const std::string& text, Code& out);   // finds a code anywhere in the text (spaces and line ends around it are fine); false = none, or damaged

uint64_t random_session();             // never 0
std::vector<Endpoint> local_addresses(uint16_t port);   // of this PC: global unicast IPv6 first, then private IPv4; no loopback, no link-local, no duplicates

// Both PCs must run the same program with the same game data.
struct Identity {
    uint64_t program = 0, data = 0;
};

struct Message {
    uint8_t type = 0;
    std::vector<uint8_t> data;
};

// Bad line for tests, applied to outgoing packets.
struct Trouble {
    int delay_ms = 0, jitter_ms = 0, loss_percent = 0;
    int pause_ms = 0;   // every 1.5 to 3 s nothing gets through for so long, then all at once (wireless networks)
};

enum class State { kOff, kWaiting, kConnected, kLost };
enum class Lost { kNone, kTimeout, kLeft, kOtherProgram, kOtherData, kDesync, kSocket };

class Session {
public:
    Session();
    ~Session();                        // sends the farewell when connected

    bool open(uint16_t port, bool any_address, std::string& err);   // any_address false: only 127.0.0.1 (tests). Port 0 = any free one
    uint16_t port() const;
    void set_trouble(const Trouble& t);
    // The host listens; a player who knows addresses also sends to all of them, until one answers. May be called again with more addresses.
    void start(bool host, uint64_t session, const Identity& me, const std::vector<Endpoint>& peers);
    // Asks a STUN server (RFC 8489, UDP) from the socket of the game how this PC looks from outside; repeated while waiting, because a router forgets
    // the way after a while. An answer counts only from that server, with the number of the question.
    void ask_outside(const Endpoint& server, uint64_t now_ns);
    bool outside(Endpoint& out) const; // false = no answer (yet)
    void leave();                      // farewell (sent 3 times), then kOff
    void poll(uint64_t now_ns);        // once per rendered frame

    State state() const;
    Lost lost() const;
    bool host() const;
    uint64_t session() const;
    double rtt_ms() const;             // smoothed; 0 = not measured yet

    void send(uint8_t type, std::vector<uint8_t> data);
    bool receive(Message& out);

    // Input stream. It never restarts within a session: both sides use up the same number of ticks in every race.
    // push(): once for every tick of the own clock, with the pad as it is now. False = the clock stands still this time: the other side is too far
    // behind, or this PC runs ahead of it.
    // take(): the next tick for which both inputs are there ([0] host, [1] guest), false = none. These are the ticks that count.
    // ahead(): own inputs that still wait for the other side; ahead(i, out) gives them with a guess for the other player (what was held last).
    bool push(const PadInput& own, uint64_t now_ns);
    bool take(PadInput out[2]);
    size_t ahead() const;
    void ahead(size_t i, PadInput out[2]) const;
    uint64_t next_tick() const;        // number of ticks taken
    void set_state_hash(uint32_t hash);   // after a tick has run: state of the game after it; a difference between the two PCs ends the session (kDesync)
    void race_begins();                // before loading: the other side may be silent for up to 60 s until its next input
    void race_ends();                  // no more ticks for now

private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};

// Connects two sessions over 127.0.0.1 with bad lines and checks messages, inputs, loss detection and codes. Prints one line per check.
bool run_selftest();

}  // namespace net
