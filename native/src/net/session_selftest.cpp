#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "net/session.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "platform/log.h"

namespace net {
namespace {

constexpr uint64_t kStepNs = 16'666'667ULL;

struct Rng {
    uint32_t state = 0x12345678u;
    uint32_t next() {
        state = state * 1664525u + 1013904223u;
        return state;
    }
    uint32_t range(uint32_t mod) { return mod == 0 ? 0 : (next() >> 16) % mod; }
};

bool pad_equal(const PadInput& a, const PadInput& b) {
    return a.pressed == b.pressed && a.dpad == b.dpad && a.lx == b.lx && a.ry == b.ry && a.rx == b.rx && a.l2 == b.l2 &&
           a.r2 == b.r2;
}

PadInput random_pad(Rng& rng, bool guest_marker) {
    PadInput p;
    p.pressed = static_cast<uint16_t>((rng.next() & 0xFFFEu) | (guest_marker ? 1u : 0u));
    p.dpad = static_cast<uint16_t>(rng.next() & 0x00F0u);
    p.lx = static_cast<uint8_t>(rng.next() & 0xFFu);
    p.ry = static_cast<uint8_t>(rng.next() & 0xFFu);
    p.rx = static_cast<uint8_t>(rng.next() & 0xFFu);
    p.l2 = static_cast<uint8_t>(rng.next() & 0xFFu);
    p.r2 = static_cast<uint8_t>(rng.next() & 0xFFu);
    return p;
}

uint32_t tick_hash(uint64_t tick, const PadInput pair[2]) {
    uint32_t h = 2166136261u;
    auto mix = [&h](uint32_t v) {
        h ^= v;
        h *= 16777619u;
    };
    mix(static_cast<uint32_t>(tick));
    mix(static_cast<uint32_t>(tick >> 32));
    for (int i = 0; i < 2; ++i) {
        mix(pair[i].pressed);
        mix(pair[i].dpad);
        mix(pair[i].lx);
        mix(pair[i].ry);
        mix(pair[i].rx);
        mix(pair[i].l2);
        mix(pair[i].r2);
    }
    return h == 0 ? 1u : h;
}

Endpoint loopback_ep(uint16_t port) {
    Endpoint e;
    e.ip[10] = 0xFF;
    e.ip[11] = 0xFF;
    e.ip[12] = 127;
    e.ip[13] = 0;
    e.ip[14] = 0;
    e.ip[15] = 1;
    e.port = port;
    return e;
}

bool connect_pair(Session& host, Session& guest, uint64_t sess, const Identity& id, uint64_t& now_ns) {
    host.start(true, sess, id, {});
    guest.start(false, sess, id, {loopback_ep(host.port())});
    for (int i = 0; i < 300; ++i) {
        now_ns += kStepNs;
        host.poll(now_ns);
        guest.poll(now_ns);
        if (host.state() == State::kConnected && guest.state() == State::kConnected) return true;
        Sleep(1);
    }
    return false;
}

bool check_codes_and_endpoints() {
    Endpoint v4;
    if (!parse_endpoint("127.0.0.1:27015", v4) || v4.port != 27015) return false;
    if (to_string(v4) != "127.0.0.1:27015") return false;

    Endpoint v4_def;
    if (!parse_endpoint("10.0.0.2", v4_def) || v4_def.port != kDefaultPort) return false;

    Endpoint v6;
    if (!parse_endpoint("[::1]:1234", v6) || v6.port != 1234) return false;
    if (to_string(v6) != "[::1]:1234") return false;

    Endpoint v6_bare;
    if (!parse_endpoint("2001:db8::1", v6_bare) || v6_bare.port != kDefaultPort) return false;

    Endpoint bad;
    if (parse_endpoint("", bad)) return false;
    if (parse_endpoint("not-an-ip:1234", bad)) return false;
    if (parse_endpoint("127.0.0.1:0", bad)) return false;
    if (parse_endpoint("127.0.0.1:70000", bad)) return false;
    if (parse_endpoint("[::1", bad)) return false;

    Code c;
    c.session = random_session();
    if (c.session == 0) return false;
    c.host = true;
    c.at.push_back(v4);
    c.at.push_back(v6_bare);
    const std::string encoded = encode(c);

    Code decoded;
    if (!decode(encoded, decoded)) return false;
    if (decoded.session != c.session || decoded.host != c.host || decoded.at != c.at) return false;

    // Code embedded in surrounding text.
    Code embedded;
    const std::string wrapped = "  hello world!\r\njoin code: " + encoded + "  thanks!\n";
    if (!decode(wrapped, embedded)) return false;
    if (embedded.session != c.session || embedded.at != c.at) return false;

    // Damaged code must be refused.
    std::string damaged = encoded;
    if (damaged.size() > 10) damaged[10] = (damaged[10] == 'A' ? 'B' : 'A');
    Code should_fail;
    if (decode(damaged, should_fail)) return false;

    // Garbage must be refused.
    if (decode("", should_fail)) return false;
    if (decode("random text without code", should_fail)) return false;
    if (decode("KAIDO3-", should_fail)) return false;
    if (decode("KAIDO3-AAAA", should_fail)) return false;
    if (decode("KAIDO3-!!!!", should_fail)) return false;

    return true;
}

bool run_race_segment(Session& host, Session& guest, uint64_t ticks, uint64_t& now_ns, Rng& rng,
                      double& avg_wait_steps, uint64_t base_tick_offset) {
    const uint64_t target = base_tick_offset + ticks;
    std::vector<PadInput> host_pairs[2];
    std::vector<PadInput> guest_pairs[2];
    host_pairs[0].reserve(ticks);
    host_pairs[1].reserve(ticks);
    guest_pairs[0].reserve(ticks);
    guest_pairs[1].reserve(ticks);

    uint64_t wait_steps_host = 0;
    uint64_t wait_steps_guest = 0;
    double ahead = 0.0;
    int max_steps = static_cast<int>(ticks) * 20;

    host.race_begins();
    guest.race_begins();

    for (int step = 0; step < max_steps; ++step) {
        now_ns += kStepNs;
        host.poll(now_ns);
        guest.poll(now_ns);

        if (host.state() != State::kConnected || guest.state() != State::kConnected) return false;

        if (host.next_tick() < target) {
            const PadInput own = random_pad(rng, false);
            if (!host.push(own, now_ns)) ++wait_steps_host;
            ahead += static_cast<double>(host.ahead());
            PadInput out[2];
            while (host.next_tick() < target && host.take(out)) {
                const uint64_t just_taken = host.next_tick() - 1;
                host.set_state_hash(tick_hash(just_taken, out));
                host_pairs[0].push_back(out[0]);
                host_pairs[1].push_back(out[1]);
            }
        }

        if (guest.next_tick() < target) {
            const PadInput own = random_pad(rng, true);
            if (!guest.push(own, now_ns)) ++wait_steps_guest;
            ahead += static_cast<double>(guest.ahead());
            PadInput out[2];
            while (guest.next_tick() < target && guest.take(out)) {
                const uint64_t just_taken = guest.next_tick() - 1;
                guest.set_state_hash(tick_hash(just_taken, out));
                guest_pairs[0].push_back(out[0]);
                guest_pairs[1].push_back(out[1]);
            }
        }

        if (host.next_tick() >= target && guest.next_tick() >= target) break;
        Sleep(1);
    }

    host.race_ends();
    guest.race_ends();

    if (host_pairs[0].size() != ticks || guest_pairs[0].size() != ticks) return false;

    for (size_t i = 0; i < ticks; ++i) {
        if (!pad_equal(host_pairs[0][i], guest_pairs[0][i])) return false;
        if (!pad_equal(host_pairs[1][i], guest_pairs[1][i])) return false;
        if ((host_pairs[0][i].pressed & 1u) != 0) return false;
        if ((guest_pairs[1][i].pressed & 1u) != 1) return false;
    }

    log_info("net selftest: %.1f ticks shown ahead", ahead / (2.0 * static_cast<double>(ticks)));
    avg_wait_steps = static_cast<double>(wait_steps_host + wait_steps_guest) / (2.0 * static_cast<double>(ticks));
    return true;
}

bool send_fuzz_packets(uint16_t target_port, uint64_t session_id, bool target_is_host, Rng& rng) {
    SOCKET s = socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return false;
    DWORD v6only = 0;
    setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, reinterpret_cast<const char*>(&v6only), sizeof(v6only));

    const Endpoint dst = loopback_ep(target_port);
    sockaddr_in6 sa{};
    sa.sin6_family = AF_INET6;
    sa.sin6_port = htons(dst.port);
    std::memcpy(&sa.sin6_addr, dst.ip.data(), 16);

    uint8_t header[15]{'K', 'D', '3', 'N', 1, 2, static_cast<uint8_t>(target_is_host ? 0 : 1)};
    for (int i = 0; i < 8; ++i) header[7 + i] = static_cast<uint8_t>((session_id >> (i * 8)) & 0xFFu);

    uint8_t buf[1200];
    for (int i = 0; i < 20000; ++i) {
        int len = 0;
        if ((i % 4) == 0) {
            // Truncated packet with valid header prefix.
            header[5] = static_cast<uint8_t>(1 + (i % 3));
            const int max_len = static_cast<int>(rng.range(64));
            len = max_len;
            const int hdr_copy = len < 15 ? len : 15;
            std::memcpy(buf, header, static_cast<size_t>(hdr_copy));
            for (int j = hdr_copy; j < len; ++j) buf[j] = static_cast<uint8_t>(rng.next() & 0xFFu);
        } else {
            len = static_cast<int>(rng.range(1201));
            for (int j = 0; j < len; ++j) buf[j] = static_cast<uint8_t>(rng.next() & 0xFFu);
        }
        sendto(s, reinterpret_cast<const char*>(buf), len, 0, reinterpret_cast<const sockaddr*>(&sa), sizeof(sa));
    }

    closesocket(s);
    return true;
}

}  // namespace

bool run_selftest() {
    bool all_ok = true;
    auto report = [&all_ok](const char* name, bool ok) {
        log_info("net selftest: [%s] %s", ok ? "PASS" : "FAIL", name);
        if (!ok) all_ok = false;
    };

    Rng rng;
    uint64_t now_ns = 1'000'000'000ULL;
    const Identity id{0x1111222233334444ULL, 0xAAAABBBBCCCCDDDDULL};

    // (1) Codes and endpoint parsing.
    report("1. codes and parse_endpoint", check_codes_and_endpoints());

    Session host;
    Session guest;
    std::string err;
    if (!host.open(0, false, err) || !guest.open(0, false, err)) {
        log_error("net selftest: open failed: %s", err.c_str());
        return false;
    }

    // (2) Connect two sessions; guest knows only host address.
    const bool ok2 = connect_pair(host, guest, random_session(), id, now_ns) && host.host() && !guest.host();
    report("2. connect pair", ok2);
    if (!ok2) return false;

    // (3) 200 messages each way under 15% loss, 40 ms delay, 20 ms jitter.
    const Trouble bad{40, 20, 15};
    host.set_trouble(bad);
    guest.set_trouble(bad);
    constexpr size_t kMsgTotal = 200;
    std::vector<std::vector<uint8_t>> host_sent(kMsgTotal);
    std::vector<std::vector<uint8_t>> guest_sent(kMsgTotal);
    for (size_t i = 0; i < kMsgTotal; ++i) {
        const size_t hl = rng.range(static_cast<uint32_t>(kMaxMessage + 1));
        host_sent[i].resize(hl);
        for (size_t b = 0; b < hl; ++b) host_sent[i][b] = static_cast<uint8_t>(rng.next() & 0xFFu);
        host.send(static_cast<uint8_t>(i & 0xFFu), host_sent[i]);

        const size_t gl = rng.range(static_cast<uint32_t>(kMaxMessage + 1));
        guest_sent[i].resize(gl);
        for (size_t b = 0; b < gl; ++b) guest_sent[i][b] = static_cast<uint8_t>(rng.next() & 0xFFu);
        guest.send(static_cast<uint8_t>((i + 1) & 0xFFu), guest_sent[i]);
    }
    size_t host_got = 0;
    size_t guest_got = 0;
    bool msg_ok = true;
    for (int step = 0; step < 3000 && (host_got < kMsgTotal || guest_got < kMsgTotal); ++step) {
        now_ns += kStepNs;
        host.poll(now_ns);
        guest.poll(now_ns);
        Message m;
        while (host.receive(m)) {
            if (host_got >= kMsgTotal || m.type != static_cast<uint8_t>((host_got + 1) & 0xFFu) ||
                m.data != guest_sent[host_got]) {
                msg_ok = false;
            }
            ++host_got;
        }
        while (guest.receive(m)) {
            if (guest_got >= kMsgTotal || m.type != static_cast<uint8_t>(guest_got & 0xFFu) ||
                m.data != host_sent[guest_got]) {
                msg_ok = false;
            }
            ++guest_got;
        }
        Sleep(1);
    }
    msg_ok = msg_ok && host_got == kMsgTotal && guest_got == kMsgTotal;
    report("3. 200 messages each way under trouble", msg_ok);

    // (4) 3000 ticks + race_ends/race_begins + 300 more ticks under the same trouble.
    double wait_3000 = 0.0;
    double wait_300 = 0.0;
    const bool ok4a = run_race_segment(host, guest, 3000, now_ns, rng, wait_3000, 0);
    const bool ok4b = ok4a && run_race_segment(host, guest, 300, now_ns, rng, wait_300, 3000);
    log_info("net selftest: average steps without a tick: %.3f (3000 ticks), %.3f (300 ticks)", wait_3000, wait_300);
    report("4. 3000 + 300 ticks lockstep under trouble", ok4a && ok4b);

    // (5) Wrong hash on one side -> kDesync on both.
    host.set_trouble(Trouble{});
    guest.set_trouble(Trouble{});
    host.race_begins();
    guest.race_begins();
    bool ok5 = false;
    bool injected = false;
    PadInput o5[2];
    for (int step = 0; step < 600; ++step) {
        now_ns += kStepNs;
        host.poll(now_ns);
        guest.poll(now_ns);
        if (host.state() == State::kLost && guest.state() == State::kLost) {
            ok5 = (host.lost() == Lost::kDesync && guest.lost() == Lost::kDesync);
            break;
        }
        if (host.state() == State::kConnected && (host.push(PadInput{}, now_ns), host.take(o5))) {
            PadInput* const out = o5;
            const uint64_t t = host.next_tick() - 1;
            uint32_t h = tick_hash(t, out);
            if (!injected && (t % static_cast<uint64_t>(kHashEvery)) == 0) {
                h ^= 0x1u;
                injected = true;
            }
            host.set_state_hash(h);
        }
        if (guest.state() == State::kConnected && (guest.push(PadInput{}, now_ns), guest.take(o5))) {
            PadInput* const out = o5;
            const uint64_t t = guest.next_tick() - 1;
            guest.set_state_hash(tick_hash(t, out));
        }
        Sleep(1);
    }
    report("5. wrong hash ends both with kDesync", ok5);

    // (6) leave() on one side gives kLeft on the other (also tests start() after lost/leave).
    bool ok6 = connect_pair(host, guest, random_session(), id, now_ns);
    if (ok6) {
        host.leave();
        ok6 = (host.state() == State::kOff);
        for (int i = 0; i < 100 && ok6 && guest.state() != State::kLost; ++i) {
            now_ns += kStepNs;
            guest.poll(now_ns);
            Sleep(1);
        }
        ok6 = ok6 && guest.state() == State::kLost && guest.lost() == Lost::kLeft;
    }
    report("6. leave gives kLeft", ok6);

    // (7) Different program number gives kOtherProgram on both.
    const Identity other_prog{id.program ^ 1ULL, id.data};
    host.start(true, random_session(), id, {});
    const uint64_t mismatch_sess = host.session();
    guest.start(false, mismatch_sess, other_prog, {loopback_ep(host.port())});
    bool ok7 = false;
    for (int i = 0; i < 200; ++i) {
        now_ns += kStepNs;
        host.poll(now_ns);
        guest.poll(now_ns);
        if (host.state() == State::kLost && guest.state() == State::kLost) {
            ok7 = (host.lost() == Lost::kOtherProgram && guest.lost() == Lost::kOtherProgram);
            break;
        }
        Sleep(1);
    }
    report("7. different program gives kOtherProgram", ok7);

    // (8) Silence of one side gives kTimeout after 8 s of fake time.
    bool ok8 = connect_pair(host, guest, random_session(), id, now_ns);
    if (ok8) {
        const uint64_t silence_start = now_ns;
        bool timed_out = false;
        for (int i = 0; i < 600; ++i) {
            now_ns += kStepNs;
            host.poll(now_ns);
            if (host.state() == State::kLost) {
                timed_out = (host.lost() == Lost::kTimeout);
                const uint64_t elapsed_ms = (now_ns - silence_start) / 1'000'000ULL;
                if (elapsed_ms < 7900 || elapsed_ms > 9000) timed_out = false;
                break;
            }
        }
        ok8 = timed_out;
    }
    report("8. silence gives kTimeout after 8 s", ok8);

    // (9) 20000 random packets and truncated valid copies do not disturb a running session.
    bool ok9 = connect_pair(host, guest, random_session(), id, now_ns);
    if (ok9) {
        ok9 = send_fuzz_packets(host.port(), host.session(), true, rng);
        const std::vector<uint8_t> ping = {'p', 'i', 'n', 'g'};
        guest.send(42, ping);
        bool got_ping = false;
        for (int i = 0; i < 100; ++i) {
            now_ns += kStepNs;
            host.poll(now_ns);
            guest.poll(now_ns);
            if (host.state() != State::kConnected || guest.state() != State::kConnected) {
                ok9 = false;
                break;
            }
            Message m;
            if (host.receive(m) && m.type == 42 && m.data == ping) {
                got_ping = true;
                break;
            }
            Sleep(1);
        }
        ok9 = ok9 && got_ping;
    }
    report("9. 20000 fuzz packets do not disturb session", ok9);

    // (10) STUN: a server on this PC loses the first question, then answers falsely (other number, cut off), then rightly.
    bool ok10 = false;
    {
        Session s;
        std::string e;
        SOCKET ss = socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
        DWORD off = 0;
        setsockopt(ss, IPPROTO_IPV6, IPV6_V6ONLY, reinterpret_cast<const char*>(&off), sizeof off);
        u_long nb = 1;
        ioctlsocket(ss, FIONBIO, &nb);
        Endpoint at;
        sockaddr_in6 sa{};
        int sl = sizeof sa;
        bool up = parse_endpoint("127.0.0.1:1", at);
        sa.sin6_family = AF_INET6;
        std::memcpy(&sa.sin6_addr, at.ip.data(), 16);
        up = up && bind(ss, reinterpret_cast<sockaddr*>(&sa), sizeof sa) == 0 && getsockname(ss, reinterpret_cast<sockaddr*>(&sa), &sl) == 0;
        at.port = ntohs(sa.sin6_port);
        if (up && s.open(0, false, e)) {
            s.start(true, random_session(), id, {});
            s.ask_outside(at, now_ns);
            int asked = 0;
            bool early = false;
            Endpoint out, want;
            parse_endpoint("203.0.113.7:40001", want);
            for (int i = 0; i < 200 && !ok10; ++i) {
                now_ns += kStepNs;
                s.poll(now_ns);
                uint8_t q[64];
                sockaddr_in6 from{};
                int fl = sizeof from;
                if (recvfrom(ss, reinterpret_cast<char*>(q), sizeof q, 0, reinterpret_cast<sockaddr*>(&from), &fl) == 20 && ++asked >= 2) {
                    uint8_t a[40] = {0x01, 0x01, 0x00, 0x14};
                    std::memcpy(a + 4, q + 4, 16);
                    const uint8_t attrs[20] = {0x80, 0x22, 0x00, 0x03, 'a', 'b', 'c', 0, 0x00, 0x20, 0x00, 0x08, 0, 1, 0x9C ^ 0x21, 0x41 ^ 0x12, 203 ^ 0x21, 0 ^ 0x12, 113 ^ 0xA4, 7 ^ 0x42};
                    std::memcpy(a + 20, attrs, 20);
                    const auto reply = [&](size_t n) { sendto(ss, reinterpret_cast<const char*>(a), static_cast<int>(n), 0, reinterpret_cast<sockaddr*>(&from), fl); };
                    a[12] ^= 1;
                    reply(40);
                    a[12] ^= 1;
                    reply(36);
                    Sleep(5);
                    s.poll(now_ns);
                    early = s.outside(out);
                    reply(40);
                }
                Sleep(1);
                if (s.outside(out)) {
                    ok10 = !early && out == want;
                    break;
                }
            }
        }
        closesocket(ss);
    }
    report("10. address from outside by STUN", ok10);

    host.leave();
    guest.leave();
    return all_ok;
}

}  // namespace net
