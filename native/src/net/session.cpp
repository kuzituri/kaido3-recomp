#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "net/session.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <mswsock.h>
#include <iphlpapi.h>
#include <bcrypt.h>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "bcrypt.lib")

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <string>
#include <utility>
#include <vector>

#include "platform/log.h"

namespace net {
namespace {

constexpr uint8_t kMagic[4] = {'K', 'D', '3', 'N'};
constexpr uint8_t kProtocol = 2;
constexpr uint8_t kKindHello = 1;
constexpr uint8_t kKindData = 2;
constexpr uint8_t kKindBye = 3;

constexpr uint8_t kByeLeft = 0;
constexpr uint8_t kByeDesync = 1;

constexpr size_t kMaxPacket = 1200;
constexpr size_t kMaxMsgBytes = 700;
constexpr size_t kMaxInputsPerPacket = 40;
constexpr size_t kMaxPeerQueuedInputs = 120;
constexpr size_t kHashHistory = 32;
constexpr size_t kMaxCodeEndpoints = 8;
constexpr size_t kMaxLocalAddresses = 6;
constexpr size_t kMaxCandidates = 32;

constexpr uint32_t kStunCookie = 0x2112A442u;
constexpr uint64_t kStunRetryNs = 500'000'000ULL;
constexpr uint64_t kStunRepeatNs = 15'000'000'000ULL;
constexpr uint64_t kStunEndNs = 900'000'000'000ULL;
constexpr int kStunTries = 7;

constexpr double kTickMs = 1000.0 / 60.0;
constexpr uint64_t kHelloIntervalNs = 100'000'000ULL;
constexpr uint64_t kRaceSendIntervalNs = 16'000'000ULL;
constexpr uint64_t kIdleSendIntervalNs = 50'000'000ULL;
constexpr uint64_t kTimeoutNs = 8'000'000'000ULL;
constexpr uint64_t kRaceStartTimeoutNs = 60'000'000'000ULL;
constexpr uint64_t kPollGapResetNs = 1'000'000'000ULL;
constexpr uint64_t kMismatchEchoNs = 1'000'000'000ULL;
constexpr uint64_t kMaxAhead = 20;           // ticks that may be shown before the input of the other player is there
constexpr uint64_t kSettleTicks = 200;       // before GO the two clocks come together faster
constexpr uint64_t kStallCooldownSettle = 3, kStallCooldownTicks = 20;

constexpr char kBase32[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";

// Winsock initialization once per process.
bool ensure_winsock() {
    static bool done = false;
    static bool ok = false;
    if (!done) {
        WSADATA wsa{};
        ok = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
        done = true;
    }
    return ok;
}

// Explicit little-endian serialization helpers.
void put_u8(std::vector<uint8_t>& b, uint8_t v) { b.push_back(v); }
void put_u16(std::vector<uint8_t>& b, uint16_t v) {
    b.push_back(static_cast<uint8_t>(v & 0xFFu));
    b.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
}
void put_i16(std::vector<uint8_t>& b, int16_t v) { put_u16(b, static_cast<uint16_t>(v)); }
void put_u32(std::vector<uint8_t>& b, uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xFFu));
}
void put_u64(std::vector<uint8_t>& b, uint64_t v) {
    for (int i = 0; i < 8; ++i) b.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xFFu));
}
void put_bytes(std::vector<uint8_t>& b, const uint8_t* data, size_t len) { b.insert(b.end(), data, data + len); }

struct Reader {
    const uint8_t* data = nullptr;
    size_t size = 0;
    size_t pos = 0;

    size_t remaining() const { return pos <= size ? size - pos : 0; }
    bool get_u8(uint8_t& out) {
        if (remaining() < 1) return false;
        out = data[pos++];
        return true;
    }
    bool get_u16(uint16_t& out) {
        if (remaining() < 2) return false;
        out = static_cast<uint16_t>(static_cast<uint16_t>(data[pos]) |
                                    static_cast<uint16_t>(static_cast<uint16_t>(data[pos + 1]) << 8));
        pos += 2;
        return true;
    }
    bool get_i16(int16_t& out) {
        uint16_t u = 0;
        if (!get_u16(u)) return false;
        out = static_cast<int16_t>(u);
        return true;
    }
    bool get_u32(uint32_t& out) {
        if (remaining() < 4) return false;
        out = 0;
        for (int i = 0; i < 4; ++i) out |= static_cast<uint32_t>(data[pos + i]) << (i * 8);
        pos += 4;
        return true;
    }
    bool get_u64(uint64_t& out) {
        if (remaining() < 8) return false;
        out = 0;
        for (int i = 0; i < 8; ++i) out |= static_cast<uint64_t>(data[pos + i]) << (i * 8);
        pos += 8;
        return true;
    }
    bool get_bytes(uint8_t* out, size_t len) {
        if (remaining() < len) return false;
        if (len > 0) std::memcpy(out, data + pos, len);
        pos += len;
        return true;
    }
};

uint32_t crc32(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) crc = (crc >> 1) ^ ((crc & 1u) ? 0xEDB88320u : 0u);
    }
    return crc ^ 0xFFFFFFFFu;
}

int base32_value(char ch) {
    if (ch >= 'A' && ch <= 'Z') return ch - 'A';
    if (ch >= 'a' && ch <= 'z') return ch - 'a';
    if (ch >= '2' && ch <= '7') return 26 + (ch - '2');
    return -1;
}

std::string base32_encode(const std::vector<uint8_t>& in) {
    std::string out;
    out.reserve((in.size() * 8 + 4) / 5);
    uint32_t buf = 0;
    int bits = 0;
    for (uint8_t byte : in) {
        buf = (buf << 8) | byte;
        bits += 8;
        while (bits >= 5) {
            bits -= 5;
            out.push_back(kBase32[(buf >> bits) & 0x1Fu]);
        }
    }
    if (bits > 0) out.push_back(kBase32[(buf << (5 - bits)) & 0x1Fu]);
    return out;
}

bool base32_decode(const std::string& in, std::vector<uint8_t>& out) {
    out.clear();
    out.reserve(in.size() * 5 / 8);
    uint32_t buf = 0;
    int bits = 0;
    for (char ch : in) {
        const int v = base32_value(ch);
        if (v < 0) return false;
        buf = (buf << 5) | static_cast<uint32_t>(v);
        bits += 5;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<uint8_t>((buf >> bits) & 0xFFu));
        }
    }
    if (bits >= 5) return false;
    if (bits > 0 && ((buf & ((1u << bits) - 1u)) != 0)) return false;
    return true;
}

bool is_v4_mapped(const std::array<uint8_t, 16>& ip) {
    for (int i = 0; i < 10; ++i) {
        if (ip[i] != 0) return false;
    }
    return ip[10] == 0xFF && ip[11] == 0xFF;
}

std::array<uint8_t, 16> make_v4_mapped(uint8_t a, uint8_t b, uint8_t c, uint8_t d) {
    std::array<uint8_t, 16> ip{};
    ip[10] = 0xFF;
    ip[11] = 0xFF;
    ip[12] = a;
    ip[13] = b;
    ip[14] = c;
    ip[15] = d;
    return ip;
}

void to_sockaddr(const Endpoint& e, sockaddr_in6& sa) {
    std::memset(&sa, 0, sizeof(sa));
    sa.sin6_family = AF_INET6;
    sa.sin6_port = htons(e.port);
    std::memcpy(&sa.sin6_addr, e.ip.data(), 16);
}

void from_sockaddr(const sockaddr_in6& sa, Endpoint& e) {
    std::memcpy(e.ip.data(), &sa.sin6_addr, 16);
    e.port = ntohs(sa.sin6_port);
}

bool parse_port(const std::string& s, uint16_t& port) {
    if (s.empty() || s.size() > 5) return false;
    uint32_t v = 0;
    for (char ch : s) {
        if (ch < '0' || ch > '9') return false;
        v = v * 10u + static_cast<uint32_t>(ch - '0');
    }
    if (v == 0 || v > 65535u) return false;
    port = static_cast<uint16_t>(v);
    return true;
}

std::string trim_ascii(const std::string& s) {
    size_t a = 0;
    size_t b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

void put_header(std::vector<uint8_t>& pkt, uint8_t kind, bool is_host, uint64_t session) {
    put_bytes(pkt, kMagic, 4);
    put_u8(pkt, kProtocol);
    put_u8(pkt, kind);
    put_u8(pkt, is_host ? 1u : 0u);
    put_u64(pkt, session);
}

void put_input(std::vector<uint8_t>& pkt, const PadInput& in) {
    put_u16(pkt, in.pressed);
    put_u16(pkt, in.dpad);
    put_u8(pkt, in.lx);
    put_u8(pkt, in.ry);
    put_u8(pkt, in.rx);
    put_u8(pkt, in.l2);
    put_u8(pkt, in.r2);
}

bool get_input(Reader& r, PadInput& out) {
    return r.get_u16(out.pressed) && r.get_u16(out.dpad) && r.get_u8(out.lx) && r.get_u8(out.ry) && r.get_u8(out.rx) &&
           r.get_u8(out.l2) && r.get_u8(out.r2);
}

uint32_t clock_ms(uint64_t now_ns) { return static_cast<uint32_t>((now_ns / 1'000'000ULL) & 0xFFFFFFFFULL); }

bool match_prefix_ci(const std::string& text, size_t pos, const char* prefix, size_t len) {
    if (pos + len > text.size()) return false;
    for (size_t i = 0; i < len; ++i) {
        char a = text[pos + i];
        char b = prefix[i];
        if (a >= 'a' && a <= 'z') a = static_cast<char>(a - 'a' + 'A');
        if (a != b) return false;
    }
    return true;
}

}  // namespace

bool parse_endpoint(const std::string& text, Endpoint& out) {
    if (!ensure_winsock()) return false;
    const std::string s = trim_ascii(text);
    if (s.empty()) return false;

    Endpoint tmp;
    if (s.front() == '[') {
        const size_t close = s.find(']');
        if (close == std::string::npos || close == 1) return false;
        const std::string addr_str = s.substr(1, close - 1);
        if (close + 1 == s.size()) {
            tmp.port = kDefaultPort;
        } else if (s[close + 1] == ':') {
            if (!parse_port(s.substr(close + 2), tmp.port)) return false;
        } else {
            return false;
        }
        in6_addr addr6{};
        if (inet_pton(AF_INET6, addr_str.c_str(), &addr6) != 1) return false;
        std::memcpy(tmp.ip.data(), &addr6, 16);
        out = tmp;
        return true;
    }

    const size_t first_colon = s.find(':');
    const size_t last_colon = s.rfind(':');
    if (first_colon == std::string::npos) {
        // IPv4 without port.
        in_addr addr4{};
        if (inet_pton(AF_INET, s.c_str(), &addr4) != 1) return false;
        const uint8_t* p = reinterpret_cast<const uint8_t*>(&addr4);
        tmp.ip = make_v4_mapped(p[0], p[1], p[2], p[3]);
        tmp.port = kDefaultPort;
        out = tmp;
        return true;
    }
    if (first_colon == last_colon) {
        // IPv4 with port.
        const std::string addr_str = s.substr(0, first_colon);
        if (!parse_port(s.substr(first_colon + 1), tmp.port)) return false;
        in_addr addr4{};
        if (inet_pton(AF_INET, addr_str.c_str(), &addr4) != 1) return false;
        const uint8_t* p = reinterpret_cast<const uint8_t*>(&addr4);
        tmp.ip = make_v4_mapped(p[0], p[1], p[2], p[3]);
        out = tmp;
        return true;
    }
    // Bare IPv6 without port.
    in6_addr addr6{};
    if (inet_pton(AF_INET6, s.c_str(), &addr6) != 1) return false;
    std::memcpy(tmp.ip.data(), &addr6, 16);
    tmp.port = kDefaultPort;
    out = tmp;
    return true;
}

std::string to_string(const Endpoint& e) {
    ensure_winsock();
    if (is_v4_mapped(e.ip)) {
        char buf[INET_ADDRSTRLEN]{};
        in_addr addr4{};
        std::memcpy(&addr4, e.ip.data() + 12, 4);
        if (!inet_ntop(AF_INET, &addr4, buf, sizeof(buf))) return {};
        return std::string(buf) + ":" + std::to_string(e.port);
    }
    char buf[INET6_ADDRSTRLEN]{};
    in6_addr addr6{};
    std::memcpy(&addr6, e.ip.data(), 16);
    if (!inet_ntop(AF_INET6, &addr6, buf, sizeof(buf))) return {};
    return "[" + std::string(buf) + "]:" + std::to_string(e.port);
}

std::string encode(const Code& c) {
    std::vector<uint8_t> raw;
    const size_t count = std::min(c.at.size(), kMaxCodeEndpoints);
    raw.reserve(15 + count * 18);
    put_u8(raw, 1u);
    put_u8(raw, c.host ? 1u : 0u);
    put_u64(raw, c.session);
    put_u8(raw, static_cast<uint8_t>(count));
    for (size_t i = 0; i < count; ++i) {
        put_bytes(raw, c.at[i].ip.data(), 16);
        put_u16(raw, c.at[i].port);
    }
    const uint32_t sum = crc32(raw.data(), raw.size());
    put_u32(raw, sum);
    return "KAIDO3-" + base32_encode(raw);
}

bool decode(const std::string& text, Code& out) {
    constexpr const char* kPrefix = "KAIDO3-";
    constexpr size_t kPrefixLen = 7;

    for (size_t pos = 0; pos + kPrefixLen <= text.size(); ++pos) {
        if (!match_prefix_ci(text, pos, kPrefix, kPrefixLen)) continue;
        size_t end = pos + kPrefixLen;
        while (end < text.size() && base32_value(text[end]) >= 0) ++end;
        if (end == pos + kPrefixLen) continue;

        std::vector<uint8_t> raw;
        if (!base32_decode(text.substr(pos + kPrefixLen, end - (pos + kPrefixLen)), raw)) continue;
        if (raw.size() < 15) continue;

        const size_t body_len = raw.size() - 4;
        const uint32_t expected_crc = crc32(raw.data(), body_len);
        Reader crc_reader{raw.data() + body_len, 4, 0};
        uint32_t got_crc = 0;
        if (!crc_reader.get_u32(got_crc) || got_crc != expected_crc) continue;

        Reader r{raw.data(), body_len, 0};
        uint8_t version = 0;
        uint8_t flags = 0;
        uint64_t session = 0;
        uint8_t count = 0;
        if (!r.get_u8(version) || !r.get_u8(flags) || !r.get_u64(session) || !r.get_u8(count)) continue;
        if (version != 1 || count > kMaxCodeEndpoints) continue;
        if (r.remaining() != static_cast<size_t>(count) * 18u) continue;

        Code parsed;
        parsed.host = (flags & 1u) != 0;
        parsed.session = session;
        parsed.at.reserve(count);
        bool ok = true;
        for (uint8_t i = 0; i < count; ++i) {
            Endpoint e;
            if (!r.get_bytes(e.ip.data(), 16) || !r.get_u16(e.port)) {
                ok = false;
                break;
            }
            parsed.at.push_back(e);
        }
        if (!ok) continue;
        out = std::move(parsed);
        return true;
    }
    return false;
}

uint64_t random_session() {
    uint64_t value = 0;
    for (int i = 0; i < 8; ++i) {
        const NTSTATUS st =
            BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(&value), sizeof(value), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
        if (st == 0 && value != 0) return value;
    }
    // Fallback if BCryptGenRandom returns 0 repeatedly or fails.
    static uint64_t fallback_seq = 1;
    uint64_t mix = GetTickCount64() ^ (reinterpret_cast<uintptr_t>(&fallback_seq) * 0x9E3779B97F4A7C15ULL) ^ fallback_seq++;
    return mix == 0 ? 1 : mix;
}

std::vector<Endpoint> local_addresses(uint16_t port) {
    std::vector<Endpoint> out;
    if (!ensure_winsock()) return out;

    ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    ULONG size = 16384;
    std::vector<uint8_t> buf;
    ULONG ret = ERROR_BUFFER_OVERFLOW;
    for (int attempt = 0; attempt < 4 && ret == ERROR_BUFFER_OVERFLOW; ++attempt) {
        buf.resize(size);
        ret = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()), &size);
    }
    if (ret != NO_ERROR) return out;

    std::vector<Endpoint> v6_stable;
    std::vector<Endpoint> v6_temp;
    std::vector<Endpoint> v4;

    for (auto* a = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()); a != nullptr; a = a->Next) {
        if (a->OperStatus != IfOperStatusUp) continue;
        if (a->IfType == IF_TYPE_SOFTWARE_LOOPBACK || a->IfType == IF_TYPE_TUNNEL) continue;

        for (auto* u = a->FirstUnicastAddress; u != nullptr; u = u->Next) {
            if (!u->Address.lpSockaddr) continue;
            const int family = u->Address.lpSockaddr->sa_family;
            if (family == AF_INET6) {
                if (u->DadState != IpDadStatePreferred) continue;
                const auto* sa = reinterpret_cast<const sockaddr_in6*>(u->Address.lpSockaddr);
                Endpoint e;
                std::memcpy(e.ip.data(), &sa->sin6_addr, 16);
                e.port = port;
                // Global unicast IPv6 only (2000::/3).
                if ((e.ip[0] & 0xE0u) != 0x20u) continue;
                if (u->SuffixOrigin == IpSuffixOriginRandom) {
                    v6_temp.push_back(e);
                } else {
                    v6_stable.push_back(e);
                }
            } else if (family == AF_INET) {
                const auto* sa = reinterpret_cast<const sockaddr_in*>(u->Address.lpSockaddr);
                const uint8_t* p = reinterpret_cast<const uint8_t*>(&sa->sin_addr);
                if (p[0] == 0 || p[0] == 127 || p[0] >= 224) continue;
                if (p[0] == 169 && p[1] == 254) continue;
                Endpoint e;
                e.ip = make_v4_mapped(p[0], p[1], p[2], p[3]);
                e.port = port;
                v4.push_back(e);
            }
        }
    }

    auto append_unique = [&out](const std::vector<Endpoint>& list) {
        for (const Endpoint& e : list) {
            if (out.size() >= kMaxLocalAddresses) return;
            if (std::find(out.begin(), out.end(), e) == out.end()) out.push_back(e);
        }
    };
    append_unique(v6_stable);
    append_unique(v6_temp);
    append_unique(v4);
    return out;
}

struct Session::Impl {
    struct OutMsg {
        uint32_t seq = 0;
        uint8_t type = 0;
        std::vector<uint8_t> data;
    };

    struct QueuedPacket {
        uint64_t release_ns = 0;
        Endpoint to;
        std::vector<uint8_t> data;
    };

    struct HashEntry {
        uint64_t tick = 0;
        uint32_t hash = 0;
        bool valid = false;
    };

    SOCKET sock = INVALID_SOCKET;
    uint16_t local_port = 0;
    Trouble trouble{};
    uint32_t rng_state = 1;
    uint64_t pause_at_ns = 0;

    State state = State::kOff;
    Lost lost_reason = Lost::kNone;
    bool is_host = false;
    uint64_t session_id = 0;
    Identity me{};

    std::vector<Endpoint> candidates;
    Endpoint peer_addr{};
    bool has_peer_addr = false;
    bool heard_peer = false;
    uint64_t mismatch_until_ns = 0;

    uint64_t last_now_ns = 0;
    uint64_t last_poll_ns = 0;
    bool has_poll_ns = false;
    uint64_t last_valid_rx_ns = 0;
    bool has_valid_rx = false;
    uint64_t last_hello_send_ns = 0;
    bool has_hello_send = false;
    uint64_t last_data_send_ns = 0;
    bool has_data_send = false;
    bool need_immediate_data = false;

    std::vector<QueuedPacket> tx_queue;

    // Question to the STUN server.
    bool stun_on = false, stun_answered = false, has_outside = false;
    Endpoint stun_server{}, outside{};
    std::array<uint8_t, 12> stun_id{};
    uint64_t stun_begin_ns = 0, stun_sent_ns = 0;
    int stun_tries = 0;

    // Message channel.
    uint32_t next_tx_msg_seq = 0;
    std::deque<OutMsg> tx_msgs;
    uint32_t rx_msg_ack = 0;
    std::deque<Message> rx_msgs;

    // Input channel.
    uint64_t own_base_tick = 0;
    std::deque<PadInput> own_inputs;
    uint64_t peer_inp_ack = 0;
    uint64_t peer_base_tick = 0;
    std::deque<PadInput> peer_inputs;
    PadInput peer_last{};
    uint64_t next_tick = 0;
    uint64_t last_taken_tick = 0;
    bool has_last_taken_tick = false;
    bool appended_input_since_poll = false;

    // Race & flow control.
    bool in_race = false;
    bool waiting_first_race_input = false;
    uint64_t race_begins_ns = 0;
    double lead_smooth = 0.0;        // ticks before the clock of the other PC
    uint64_t race_pushed = 0;        // own inputs of this race
    uint64_t since_stall = 0;        // and since the last tick that was left out for the sake of the other clock

    // Timing / RTT.
    bool has_rtt = false;
    double rtt_smooth = 0.0;
    double jitter_smooth = 0.0;
    bool has_peer_clock = false;
    uint32_t last_peer_clock_ms = 0;
    uint64_t last_peer_clock_rx_ns = 0;
    bool has_peer_next_tick = false;
    uint64_t peer_next_tick = 0;
    double peer_advantage = 0.0;
    uint64_t last_peer_data_rx_ns = 0;

    // State hashes.
    std::array<HashEntry, kHashHistory> own_hashes{};
    std::array<HashEntry, kHashHistory> peer_hashes{};
    bool has_own_hash = false;
    uint64_t latest_own_hash_tick = 0;
    uint32_t latest_own_hash = 0;

    uint32_t lcg_next() {
        rng_state = rng_state * 1664525u + 1013904223u;
        return rng_state;
    }

    void close_socket() {
        if (sock != INVALID_SOCKET) {
            closesocket(sock);
            sock = INVALID_SOCKET;
        }
        local_port = 0;
    }

    void reset_session_state() {
        candidates.clear();
        peer_addr = {};
        has_peer_addr = false;
        heard_peer = false;
        mismatch_until_ns = 0;

        last_poll_ns = 0;
        has_poll_ns = false;
        last_valid_rx_ns = 0;
        has_valid_rx = false;
        last_hello_send_ns = 0;
        has_hello_send = false;
        last_data_send_ns = 0;
        has_data_send = false;
        need_immediate_data = false;

        tx_queue.clear();

        next_tx_msg_seq = 0;
        tx_msgs.clear();
        rx_msg_ack = 0;
        rx_msgs.clear();

        own_base_tick = 0;
        own_inputs.clear();
        peer_inp_ack = 0;
        peer_base_tick = 0;
        peer_inputs.clear();
        peer_last = {};
        next_tick = 0;
        last_taken_tick = 0;
        has_last_taken_tick = false;
        appended_input_since_poll = false;

        in_race = false;
        waiting_first_race_input = false;
        race_begins_ns = 0;
        race_pushed = since_stall = 0;

        has_rtt = false;
        rtt_smooth = 0.0;
        jitter_smooth = 0.0;
        has_peer_clock = false;
        last_peer_clock_ms = 0;
        last_peer_clock_rx_ns = 0;
        has_peer_next_tick = false;
        peer_next_tick = 0;
        peer_advantage = 0.0;
        last_peer_data_rx_ns = 0;

        own_hashes = {};
        peer_hashes = {};
        has_own_hash = false;
        latest_own_hash_tick = 0;
        latest_own_hash = 0;
    }

    uint64_t own_end_tick() const { return own_base_tick + own_inputs.size(); }
    uint64_t peer_end_tick() const { return peer_base_tick + peer_inputs.size(); }

    void add_candidate(const Endpoint& e) {
        if (candidates.size() >= kMaxCandidates) return;
        if (std::find(candidates.begin(), candidates.end(), e) == candidates.end()) candidates.push_back(e);
    }

    void enter_lost(Lost reason) {
        state = State::kLost;
        lost_reason = reason;
        tx_queue.clear();
    }

    void send_raw(const Endpoint& to, const uint8_t* data, size_t size) {
        if (sock == INVALID_SOCKET || size == 0 || size > kMaxPacket) return;
        sockaddr_in6 sa{};
        to_sockaddr(to, sa);
        const int sent = sendto(sock, reinterpret_cast<const char*>(data), static_cast<int>(size), 0,
                                reinterpret_cast<const sockaddr*>(&sa), sizeof(sa));
        if (sent == SOCKET_ERROR) {
            const int err = WSAGetLastError();
            if (err == WSAEWOULDBLOCK || err == WSAECONNRESET) return;
            if (state == State::kWaiting) return;  // ignore unreachable candidate addresses while waiting
        }
    }

    void send_packet(const Endpoint& to, std::vector<uint8_t> pkt, uint64_t now_ns, bool bypass_trouble = false) {
        if (sock == INVALID_SOCKET || pkt.empty() || pkt.size() > kMaxPacket) return;
        if (!bypass_trouble && (trouble.delay_ms > 0 || trouble.jitter_ms > 0 || trouble.loss_percent > 0 || trouble.pause_ms > 0)) {
            if (trouble.loss_percent > 0 && static_cast<int>((lcg_next() >> 16) % 100u) < trouble.loss_percent) {
                return;
            }
            int d = trouble.delay_ms;
            if (trouble.jitter_ms > 0) {
                const uint32_t span = static_cast<uint32_t>(2 * trouble.jitter_ms + 1);
                const int offset = static_cast<int>((lcg_next() >> 16) % span) - trouble.jitter_ms;
                d += offset;
            }
            if (d < 0) d = 0;
            QueuedPacket q;
            q.release_ns = now_ns + static_cast<uint64_t>(d) * 1'000'000ULL;
            if (trouble.pause_ms > 0) {
                const uint64_t length = static_cast<uint64_t>(trouble.pause_ms) * 1'000'000ULL;
                if (now_ns >= pause_at_ns + length) pause_at_ns = now_ns + (1500 + (lcg_next() >> 16) % 1500) * 1'000'000ULL;
                else if (now_ns >= pause_at_ns) q.release_ns = std::max(q.release_ns, pause_at_ns + length);
            }
            q.to = to;
            q.data = std::move(pkt);
            tx_queue.push_back(std::move(q));
            return;
        }
        send_raw(to, pkt.data(), pkt.size());
    }

    void flush_tx_queue(uint64_t now_ns) {
        if (tx_queue.empty()) return;
        std::vector<QueuedPacket> remaining;
        remaining.reserve(tx_queue.size());
        for (auto& q : tx_queue) {
            if (q.release_ns <= now_ns) {
                send_raw(q.to, q.data.data(), q.data.size());
            } else {
                remaining.push_back(std::move(q));
            }
        }
        tx_queue = std::move(remaining);
    }

    void send_hello(const Endpoint& to, uint64_t now_ns, bool bypass_trouble = false) {
        std::vector<uint8_t> pkt;
        pkt.reserve(32);
        put_header(pkt, kKindHello, is_host, session_id);
        put_u64(pkt, me.program);
        put_u64(pkt, me.data);
        put_u8(pkt, heard_peer ? 1u : 0u);
        send_packet(to, std::move(pkt), now_ns, bypass_trouble);
    }

    void send_bye(uint8_t reason, int copies) {
        if (!has_peer_addr || sock == INVALID_SOCKET) return;
        std::vector<uint8_t> pkt;
        pkt.reserve(16);
        put_header(pkt, kKindBye, is_host, session_id);
        put_u8(pkt, reason);
        for (int i = 0; i < copies; ++i) send_raw(peer_addr, pkt.data(), pkt.size());
    }

    double compute_advantage(uint64_t now_ns) const {
        if (!has_peer_next_tick) return 0.0;
        const double age_ms =
            (now_ns >= last_peer_data_rx_ns) ? static_cast<double>(now_ns - last_peer_data_rx_ns) / 1'000'000.0 : 0.0;
        const double half_rtt = has_rtt ? rtt_smooth * 0.5 : 0.0;
        const double est_peer_next = static_cast<double>(peer_next_tick) + (half_rtt + age_ms) / kTickMs;
        return static_cast<double>(own_end_tick()) - est_peer_next;
    }

    int16_t encode_advantage(uint64_t now_ns) const {
        const double adv = compute_advantage(now_ns);
        const long q = std::lround(adv * 16.0);
        return static_cast<int16_t>(std::clamp(q, -32768L, 32767L));
    }

    void send_data(uint64_t now_ns) {
        if (!has_peer_addr || state != State::kConnected) return;

        std::vector<uint8_t> pkt;
        pkt.reserve(kMaxPacket);
        put_header(pkt, kKindData, is_host, session_id);

        // Message channel: ack + count + oldest unacked messages fitting in 700 bytes.
        put_u32(pkt, rx_msg_ack);
        const size_t msg_count_pos = pkt.size();
        put_u8(pkt, 0);
        uint8_t msg_count = 0;
        size_t msg_bytes = 0;
        for (const auto& m : tx_msgs) {
            const size_t entry = 4 + 1 + 2 + m.data.size();
            if (msg_bytes + entry > kMaxMsgBytes || msg_count == 255) break;
            put_u32(pkt, m.seq);
            put_u8(pkt, m.type);
            put_u16(pkt, static_cast<uint16_t>(m.data.size()));
            if (!m.data.empty()) put_bytes(pkt, m.data.data(), m.data.size());
            msg_bytes += entry;
            ++msg_count;
        }
        pkt[msg_count_pos] = msg_count;

        // Input channel: ack + first_tick + count + up to 40 unacked inputs.
        put_u64(pkt, peer_end_tick());
        const uint64_t first_tick = std::max(peer_inp_ack, own_base_tick);
        put_u64(pkt, first_tick);
        const size_t inp_count_pos = pkt.size();
        put_u8(pkt, 0);
        uint8_t inp_count = 0;
        const uint64_t end = own_end_tick();
        for (uint64_t t = first_tick; t < end && inp_count < kMaxInputsPerPacket; ++t) {
            put_input(pkt, own_inputs[static_cast<size_t>(t - own_base_tick)]);
            ++inp_count;
        }
        pkt[inp_count_pos] = inp_count;

        // Trailer: own clock, advantage, newest hash, timing.
        put_u64(pkt, own_end_tick());
        put_i16(pkt, encode_advantage(now_ns));
        if (has_own_hash) {
            put_u64(pkt, latest_own_hash_tick);
            put_u32(pkt, latest_own_hash);
        } else {
            put_u64(pkt, 0);
            put_u32(pkt, 0);
        }

        const uint32_t my_ms = clock_ms(now_ns);
        uint32_t echo_ms = 0;
        uint32_t age_ms = 0;
        if (has_peer_clock) {
            echo_ms = last_peer_clock_ms;
            if (now_ns >= last_peer_clock_rx_ns) {
                const uint64_t age = (now_ns - last_peer_clock_rx_ns) / 1'000'000ULL;
                age_ms = static_cast<uint32_t>(std::min<uint64_t>(age, 0xFFFFFFFFULL));
            }
        }
        put_u32(pkt, my_ms);
        put_u32(pkt, echo_ms);
        put_u32(pkt, age_ms);

        last_data_send_ns = now_ns;
        has_data_send = true;
        need_immediate_data = false;
        appended_input_since_poll = false;
        send_packet(peer_addr, std::move(pkt), now_ns);
    }

    static bool hash_lookup(const std::array<HashEntry, kHashHistory>& table, uint64_t tick, uint32_t& out_hash) {
        const size_t slot = static_cast<size_t>((tick / static_cast<uint64_t>(kHashEvery)) % kHashHistory);
        if (table[slot].valid && table[slot].tick == tick) {
            out_hash = table[slot].hash;
            return true;
        }
        return false;
    }

    static void hash_store(std::array<HashEntry, kHashHistory>& table, uint64_t tick, uint32_t hash) {
        const size_t slot = static_cast<size_t>((tick / static_cast<uint64_t>(kHashEvery)) % kHashHistory);
        table[slot] = HashEntry{tick, hash, true};
    }

    void trigger_desync(uint64_t tick, uint32_t local_h, uint32_t peer_h) {
        log_error("net: state hash mismatch at tick %llu (local=0x%08X peer=0x%08X)",
                  static_cast<unsigned long long>(tick), local_h, peer_h);
        send_bye(kByeDesync, 3);
        enter_lost(Lost::kDesync);
    }

    void handle_hello(const Endpoint& src, Reader& r, uint64_t now_ns) {
        uint64_t peer_prog = 0;
        uint64_t peer_data = 0;
        uint8_t peer_heard = 0;
        if (!r.get_u64(peer_prog) || !r.get_u64(peer_data) || !r.get_u8(peer_heard)) return;
        if (r.remaining() != 0 || peer_heard > 1) return;

        if (state == State::kLost) {
            if (now_ns < mismatch_until_ns) send_hello(src, now_ns, true);
            return;
        }

        if (peer_prog != me.program) {
            if (state == State::kWaiting || (state == State::kConnected && src == peer_addr)) {
                enter_lost(Lost::kOtherProgram);
                mismatch_until_ns = now_ns + kMismatchEchoNs;
                send_hello(src, now_ns, true);
            }
            return;
        }
        if (peer_data != me.data) {
            if (state == State::kWaiting || (state == State::kConnected && src == peer_addr)) {
                enter_lost(Lost::kOtherData);
                mismatch_until_ns = now_ns + kMismatchEchoNs;
                send_hello(src, now_ns, true);
            }
            return;
        }

        if (state == State::kWaiting) {
            add_candidate(src);
            heard_peer = true;
            if (peer_heard != 0) {
                state = State::kConnected;
                peer_addr = src;
                has_peer_addr = true;
                last_valid_rx_ns = now_ns;
                has_valid_rx = true;
                send_data(now_ns);
            } else {
                send_hello(src, now_ns);
            }
            return;
        }

        if (state == State::kConnected) {
            if (src == peer_addr) {
                last_valid_rx_ns = now_ns;
                has_valid_rx = true;
                send_data(now_ns);
            } else {
                // Unknown source: answer with a hello but do not move the connection.
                send_hello(src, now_ns);
            }
        }
    }

    void handle_bye(const Endpoint& src, Reader& r) {
        uint8_t reason = 0;
        if (!r.get_u8(reason) || r.remaining() != 0) return;
        if (reason != kByeLeft && reason != kByeDesync) return;
        if (state != State::kConnected && state != State::kWaiting) return;
        if (state == State::kConnected && src != peer_addr) return;
        enter_lost(reason == kByeDesync ? Lost::kDesync : Lost::kLeft);
    }

    void handle_data(const Endpoint& src, Reader& r, uint64_t now_ns) {
        if (state != State::kWaiting && state != State::kConnected) return;

        // Parse entire packet and validate all bounds before mutating session state.
        uint32_t msg_ack = 0;
        uint8_t msg_count = 0;
        if (!r.get_u32(msg_ack) || !r.get_u8(msg_count)) return;

        struct ParsedMsg {
            uint32_t seq = 0;
            uint8_t type = 0;
            std::vector<uint8_t> data;
        };
        std::vector<ParsedMsg> msgs;
        msgs.reserve(msg_count);
        size_t msg_bytes = 0;
        for (uint8_t i = 0; i < msg_count; ++i) {
            ParsedMsg m;
            uint16_t len = 0;
            if (!r.get_u32(m.seq) || !r.get_u8(m.type) || !r.get_u16(len)) return;
            if (len > kMaxMessage) return;
            const size_t entry = 4 + 1 + 2 + len;
            if (msg_bytes + entry > kMaxMsgBytes) return;
            m.data.resize(len);
            if (!r.get_bytes(m.data.data(), len)) return;
            msg_bytes += entry;
            msgs.push_back(std::move(m));
        }

        uint64_t inp_ack = 0;
        uint64_t first_tick = 0;
        uint8_t inp_count = 0;
        if (!r.get_u64(inp_ack) || !r.get_u64(first_tick) || !r.get_u8(inp_count)) return;
        if (inp_count > kMaxInputsPerPacket) return;

        std::array<PadInput, kMaxInputsPerPacket> inputs{};
        for (uint8_t i = 0; i < inp_count; ++i) {
            if (!get_input(r, inputs[i])) return;
        }

        uint64_t rx_next_tick = 0;
        int16_t rx_adv_q16 = 0;
        uint64_t rx_hash_tick = 0;
        uint32_t rx_hash = 0;
        uint32_t rx_my_clock = 0;
        uint32_t rx_echo_clock = 0;
        uint32_t rx_echo_age = 0;
        if (!r.get_u64(rx_next_tick) || !r.get_i16(rx_adv_q16) || !r.get_u64(rx_hash_tick) || !r.get_u32(rx_hash) ||
            !r.get_u32(rx_my_clock) || !r.get_u32(rx_echo_clock) || !r.get_u32(rx_echo_age)) {
            return;
        }
        if (r.remaining() != 0) return;

        // Valid data packet: promote waiting -> connected, or roam to new address.
        if (state == State::kWaiting) {
            state = State::kConnected;
            peer_addr = src;
            has_peer_addr = true;
            need_immediate_data = true;
        } else if (src != peer_addr) {
            peer_addr = src;
        }
        last_valid_rx_ns = now_ns;
        has_valid_rx = true;

        // Process outgoing message acks.
        while (!tx_msgs.empty() && tx_msgs.front().seq < msg_ack) tx_msgs.pop_front();

        // Process incoming messages strictly in order.
        for (auto& m : msgs) {
            if (m.seq == rx_msg_ack) {
                Message out_m;
                out_m.type = m.type;
                out_m.data = std::move(m.data);
                rx_msgs.push_back(std::move(out_m));
                ++rx_msg_ack;
            }
        }

        // Process peer's ack of our inputs.
        if (inp_ack > peer_inp_ack) {
            peer_inp_ack = std::min(inp_ack, own_end_tick());
            const uint64_t keep_from = std::min(next_tick, peer_inp_ack);
            while (own_base_tick < keep_from && !own_inputs.empty()) {
                own_inputs.pop_front();
                ++own_base_tick;
            }
        }

        // Process incoming peer inputs in order, bounded to kMaxPeerQueuedInputs.
        bool received_input = false;
        for (uint8_t i = 0; i < inp_count; ++i) {
            const uint64_t tick = first_tick + i;
            if (tick == peer_end_tick()) {
                if (peer_inputs.size() < kMaxPeerQueuedInputs) {
                    peer_inputs.push_back(inputs[i]);
                    peer_last = inputs[i];
                    received_input = true;
                }
            }
        }
        if (received_input && waiting_first_race_input) {
            waiting_first_race_input = false;
            last_valid_rx_ns = now_ns;
        }

        // Peer progress & advantage.
        peer_next_tick = rx_next_tick;
        peer_advantage = static_cast<double>(rx_adv_q16) / 16.0;
        has_peer_next_tick = true;
        last_peer_data_rx_ns = now_ns;

        // Timing & RTT estimation.
        last_peer_clock_ms = rx_my_clock;
        last_peer_clock_rx_ns = now_ns;
        has_peer_clock = true;
        if (rx_echo_clock != 0) {
            const uint32_t now_ms = clock_ms(now_ns);
            const uint32_t elapsed_ms = now_ms - rx_echo_clock;
            if (elapsed_ms >= rx_echo_age) {
                const uint32_t sample_ms = elapsed_ms - rx_echo_age;
                if (sample_ms < 5000u) {
                    const double sample = static_cast<double>(sample_ms);
                    if (!has_rtt) {
                        rtt_smooth = sample;
                        jitter_smooth = 0.0;
                        has_rtt = true;
                    } else {
                        const double dev = std::fabs(sample - rtt_smooth);
                        rtt_smooth = rtt_smooth * 0.875 + sample * 0.125;
                        jitter_smooth = jitter_smooth * 0.75 + dev * 0.25;
                    }
                }
            }
        }

        // State hash verification.
        if (rx_hash_tick != 0 || rx_hash != 0) {
            if ((rx_hash_tick % static_cast<uint64_t>(kHashEvery)) == 0) {
                hash_store(peer_hashes, rx_hash_tick, rx_hash);
                uint32_t local_h = 0;
                if (hash_lookup(own_hashes, rx_hash_tick, local_h) && local_h != rx_hash) {
                    trigger_desync(rx_hash_tick, local_h, rx_hash);
                }
            }
        }
    }

    void stun_ask(uint64_t now_ns, bool again) {
        if (!again) {
            const uint64_t a = random_session(), b = random_session();
            std::memcpy(stun_id.data(), &a, 8);
            std::memcpy(stun_id.data() + 8, &b, 4);
            stun_answered = false;
            stun_tries = 0;
        }
        uint8_t q[20] = {0x00, 0x01, 0x00, 0x00, 0x21, 0x12, 0xA4, 0x42};   // binding request without attributes
        std::memcpy(q + 8, stun_id.data(), stun_id.size());
        send_raw(stun_server, q, sizeof q);
        stun_sent_ns = now_ns;
        ++stun_tries;
    }

    void stun_poll(uint64_t now_ns) {
        if (!stun_on || state != State::kWaiting || now_ns < stun_sent_ns) return;
        if (now_ns - stun_begin_ns > kStunEndNs) {
            stun_on = false;
            return;
        }
        const uint64_t since = now_ns - stun_sent_ns;
        if (!stun_answered && stun_tries < kStunTries) {
            if (since >= kStunRetryNs) stun_ask(now_ns, true);
        } else if (since >= kStunRepeatNs) {
            stun_ask(now_ns, false);
        }
    }

    // Binding success response: attributes {type, length, value padded to 4 bytes}, big endian.
    void handle_stun(const Endpoint& src, const uint8_t* p, size_t n) {
        const auto be16 = [&](size_t at) { return static_cast<uint32_t>(p[at] << 8 | p[at + 1]); };
        if (!stun_on || stun_answered || src != stun_server || be16(0) != 0x0101u) return;
        if (20 + be16(2) != n || std::memcmp(p + 8, stun_id.data(), stun_id.size()) != 0) return;
        for (size_t at = 20; at + 4 <= n;) {
            const uint32_t type = be16(at), len = be16(at + 2);
            const size_t v = at + 4;
            if (v + len > n) return;
            if (type == 0x0020u && len >= 8 && p[v + 1] == 0x01) {   // XOR-MAPPED-ADDRESS, IPv4
                Endpoint e;
                e.port = static_cast<uint16_t>(be16(v + 2) ^ (kStunCookie >> 16));
                uint8_t ip[4];
                for (int i = 0; i < 4; ++i) ip[i] = static_cast<uint8_t>(p[v + 4 + static_cast<size_t>(i)] ^ (kStunCookie >> (24 - 8 * i)));
                if (e.port == 0 || ip[0] == 0 || ip[0] >= 224) return;
                e.ip = make_v4_mapped(ip[0], ip[1], ip[2], ip[3]);
                outside = e;
                has_outside = stun_answered = true;
                return;
            }
            at = v + ((len + 3u) & ~3u);
        }
    }

    void receive_all(uint64_t now_ns) {
        if (sock == INVALID_SOCKET) return;
        uint8_t buf[kMaxPacket];
        for (;;) {
            sockaddr_in6 from{};
            int from_len = sizeof(from);
            const int n = recvfrom(sock, reinterpret_cast<char*>(buf), static_cast<int>(sizeof(buf)), 0,
                                   reinterpret_cast<sockaddr*>(&from), &from_len);
            if (n == SOCKET_ERROR) {
                const int err = WSAGetLastError();
                if (err == WSAEWOULDBLOCK || err == WSAECONNRESET) break;
                break;
            }
            if (n < 15) continue;
            if (n >= 20 && buf[0] < 0x40 && buf[4] == 0x21 && buf[5] == 0x12 && buf[6] == 0xA4 && buf[7] == 0x42) {
                Endpoint src;
                from_sockaddr(from, src);
                handle_stun(src, buf, static_cast<size_t>(n));
                continue;
            }

            if (state == State::kOff) continue;
            if (state == State::kLost && now_ns >= mismatch_until_ns) continue;

            Reader r{buf, static_cast<size_t>(n), 0};
            uint8_t magic[4]{};
            uint8_t proto = 0;
            uint8_t kind = 0;
            uint8_t role = 0;
            uint64_t sess = 0;
            if (!r.get_bytes(magic, 4) || !r.get_u8(proto) || !r.get_u8(kind) || !r.get_u8(role) || !r.get_u64(sess)) {
                continue;
            }
            if (std::memcmp(magic, kMagic, 4) != 0) continue;
            if (proto != kProtocol) continue;
            if (sess != session_id) continue;
            if (role > 1 || role == (is_host ? 1u : 0u)) continue;

            Endpoint src;
            from_sockaddr(from, src);
            if (kind == kKindHello) {
                handle_hello(src, r, now_ns);
            } else if (kind == kKindData) {
                handle_data(src, r, now_ns);
            } else if (kind == kKindBye) {
                handle_bye(src, r);
            }
        }
    }
};

Session::Session() : p_(std::make_unique<Impl>()) {}

Session::~Session() {
    if (p_ && p_->state == State::kConnected) leave();
    if (p_) p_->close_socket();
}

bool Session::open(uint16_t port, bool any_address, std::string& err) {
    err.clear();
    if (!ensure_winsock()) {
        err = "WSAStartup failed";
        return false;
    }
    p_->close_socket();

    SOCKET s = socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) {
        err = "socket failed: " + std::to_string(WSAGetLastError());
        return false;
    }

    DWORD v6only = 0;
    if (setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, reinterpret_cast<const char*>(&v6only), sizeof(v6only)) ==
        SOCKET_ERROR) {
        err = "setsockopt IPV6_V6ONLY failed: " + std::to_string(WSAGetLastError());
        closesocket(s);
        return false;
    }

    u_long nonblock = 1;
    if (ioctlsocket(s, FIONBIO, &nonblock) == SOCKET_ERROR) {
        err = "ioctlsocket FIONBIO failed: " + std::to_string(WSAGetLastError());
        closesocket(s);
        return false;
    }

    BOOL conn_reset = FALSE;
    DWORD bytes_returned = 0;
    WSAIoctl(s, SIO_UDP_CONNRESET, &conn_reset, sizeof(conn_reset), nullptr, 0, &bytes_returned, nullptr, nullptr);

    sockaddr_in6 addr{};
    addr.sin6_family = AF_INET6;
    addr.sin6_port = htons(port);
    if (any_address) {
        addr.sin6_addr = in6addr_any;
    } else {
        const auto lo = make_v4_mapped(127, 0, 0, 1);
        std::memcpy(&addr.sin6_addr, lo.data(), 16);
    }

    if (bind(s, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR) {
        err = "bind failed: " + std::to_string(WSAGetLastError());
        closesocket(s);
        return false;
    }

    sockaddr_in6 bound{};
    int bound_len = sizeof(bound);
    if (getsockname(s, reinterpret_cast<sockaddr*>(&bound), &bound_len) == SOCKET_ERROR) {
        err = "getsockname failed: " + std::to_string(WSAGetLastError());
        closesocket(s);
        return false;
    }

    p_->sock = s;
    p_->local_port = ntohs(bound.sin6_port);
    p_->rng_state = static_cast<uint32_t>(p_->local_port) * 2654435761u ^ 0x9E3779B9u;
    if (p_->rng_state == 0) p_->rng_state = 1;
    return true;
}

uint16_t Session::port() const { return p_->local_port; }

void Session::set_trouble(const Trouble& t) { p_->trouble = t; }

void Session::start(bool host, uint64_t session, const Identity& me, const std::vector<Endpoint>& peers) {
    if (p_->state == State::kWaiting && p_->session_id == session && p_->is_host == host) {
        p_->me = me;
        for (const auto& e : peers) p_->add_candidate(e);
        p_->has_hello_send = false;
        return;
    }
    p_->reset_session_state();
    p_->is_host = host;
    p_->session_id = session;
    p_->me = me;
    for (const auto& e : peers) p_->add_candidate(e);
    p_->state = State::kWaiting;
    p_->lost_reason = Lost::kNone;
}

void Session::ask_outside(const Endpoint& server, uint64_t now_ns) {
    p_->stun_server = server;
    p_->stun_on = true;
    p_->stun_begin_ns = now_ns;
    p_->stun_ask(now_ns, false);
}

bool Session::outside(Endpoint& out) const {
    if (p_->has_outside) out = p_->outside;
    return p_->has_outside;
}

void Session::leave() {
    if (p_->state == State::kConnected && p_->has_peer_addr) p_->send_bye(kByeLeft, 3);
    p_->reset_session_state();
    p_->state = State::kOff;
    p_->lost_reason = Lost::kNone;
}

void Session::poll(uint64_t now_ns) {
    // Restart silence timer if the PC stalled between poll() calls (e.g. loading).
    if (p_->has_poll_ns && now_ns > p_->last_poll_ns && (now_ns - p_->last_poll_ns) > kPollGapResetNs) {
        p_->last_valid_rx_ns = now_ns;
        if (p_->waiting_first_race_input) p_->race_begins_ns = now_ns;
    }
    p_->last_poll_ns = now_ns;
    p_->has_poll_ns = true;
    p_->last_now_ns = now_ns;

    p_->flush_tx_queue(now_ns);
    p_->receive_all(now_ns);

    p_->stun_poll(now_ns);
    if (p_->state == State::kWaiting) {
        if (!p_->has_hello_send || (now_ns >= p_->last_hello_send_ns && (now_ns - p_->last_hello_send_ns) >= kHelloIntervalNs)) {
            for (const auto& e : p_->candidates) p_->send_hello(e, now_ns);
            p_->last_hello_send_ns = now_ns;
            p_->has_hello_send = true;
        }
        return;
    }

    if (p_->state == State::kConnected) {
        if (!p_->has_valid_rx) {
            p_->last_valid_rx_ns = now_ns;
            p_->has_valid_rx = true;
        }
        if (p_->waiting_first_race_input) {
            if (now_ns >= p_->race_begins_ns && (now_ns - p_->race_begins_ns) > kRaceStartTimeoutNs) {
                p_->enter_lost(Lost::kTimeout);
                return;
            }
        } else {
            if (now_ns >= p_->last_valid_rx_ns && (now_ns - p_->last_valid_rx_ns) > kTimeoutNs) {
                p_->enter_lost(Lost::kTimeout);
                return;
            }
        }

        const uint64_t interval = p_->in_race ? kRaceSendIntervalNs : kIdleSendIntervalNs;
        const bool time_due = !p_->has_data_send || (now_ns >= p_->last_data_send_ns && (now_ns - p_->last_data_send_ns) >= interval);
        if (p_->need_immediate_data || (p_->in_race && p_->appended_input_since_poll) || time_due) {
            p_->send_data(now_ns);
        }
    }
}

State Session::state() const { return p_->state; }
Lost Session::lost() const { return p_->lost_reason; }
bool Session::host() const { return p_->is_host; }
uint64_t Session::session() const { return p_->session_id; }
double Session::rtt_ms() const { return p_->has_rtt ? p_->rtt_smooth : 0.0; }

void Session::send(uint8_t type, std::vector<uint8_t> data) {
    if (data.size() > kMaxMessage) return;
    Impl::OutMsg m;
    m.seq = p_->next_tx_msg_seq++;
    m.type = type;
    m.data = std::move(data);
    p_->tx_msgs.push_back(std::move(m));
    p_->need_immediate_data = true;
    if (p_->state == State::kConnected && p_->has_peer_addr) p_->send_data(p_->last_now_ns);
}

bool Session::receive(Message& out) {
    if (p_->rx_msgs.empty()) return false;
    out = std::move(p_->rx_msgs.front());
    p_->rx_msgs.pop_front();
    return true;
}

bool Session::push(const PadInput& own, uint64_t now_ns) {
    Impl& p = *p_;
    if (p.state != State::kConnected) return false;
    p.last_now_ns = now_ns;
    if (p.own_end_tick() >= p.peer_end_tick() + kMaxAhead) return false;
    if (p.waiting_first_race_input && p.race_pushed >= 1) return false;   // both start together
    if (p.has_peer_next_tick) {
        const bool settle = p.race_pushed < kSettleTicks;
        const double lead = (p.compute_advantage(now_ns) - p.peer_advantage) * 0.5;
        p.lead_smooth = settle ? lead : p.lead_smooth + (lead - p.lead_smooth) * 0.02;   // a late packet is no reason to stand still
        if (p.since_stall >= (settle ? kStallCooldownSettle : kStallCooldownTicks) && p.lead_smooth >= (settle ? 1.0 : 1.5)) {
            p.since_stall = 0;
            p.lead_smooth -= 1.0;
            return false;
        }
    }
    p.own_inputs.push_back(own);
    p.appended_input_since_poll = true;
    ++p.race_pushed;
    ++p.since_stall;
    return true;
}

size_t Session::ahead() const { return static_cast<size_t>(p_->own_end_tick() - p_->next_tick); }

void Session::ahead(size_t i, PadInput out[2]) const {
    const PadInput& mine = p_->own_inputs[static_cast<size_t>(p_->next_tick - p_->own_base_tick) + i];
    const size_t at = static_cast<size_t>(p_->next_tick - p_->peer_base_tick) + i;
    const PadInput& theirs = at < p_->peer_inputs.size() ? p_->peer_inputs[at] : p_->peer_last;
    out[p_->is_host ? 0 : 1] = mine;
    out[p_->is_host ? 1 : 0] = theirs;
}

bool Session::take(PadInput out[2]) {
    if (p_->next_tick >= p_->own_end_tick() || p_->next_tick >= p_->peer_end_tick()) return false;
    const PadInput mine = p_->own_inputs[static_cast<size_t>(p_->next_tick - p_->own_base_tick)];
    const PadInput theirs = p_->peer_inputs[static_cast<size_t>(p_->next_tick - p_->peer_base_tick)];
    if (p_->is_host) {
        out[0] = mine;
        out[1] = theirs;
    } else {
        out[0] = theirs;
        out[1] = mine;
    }

    p_->last_taken_tick = p_->next_tick;
    p_->has_last_taken_tick = true;
    ++p_->next_tick;

    while (p_->peer_base_tick < p_->next_tick && !p_->peer_inputs.empty()) {
        p_->peer_inputs.pop_front();
        ++p_->peer_base_tick;
    }
    const uint64_t keep_own_from = std::min(p_->next_tick, p_->peer_inp_ack);
    while (p_->own_base_tick < keep_own_from && !p_->own_inputs.empty()) {
        p_->own_inputs.pop_front();
        ++p_->own_base_tick;
    }
    return true;
}

uint64_t Session::next_tick() const { return p_->next_tick; }

void Session::set_state_hash(uint32_t hash) {
    if (!p_->has_last_taken_tick || p_->state != State::kConnected) return;
    const uint64_t t = p_->last_taken_tick;
    if ((t % static_cast<uint64_t>(kHashEvery)) != 0) return;

    Impl::hash_store(p_->own_hashes, t, hash);
    p_->latest_own_hash_tick = t;
    p_->latest_own_hash = hash;
    p_->has_own_hash = true;

    uint32_t peer_h = 0;
    if (Impl::hash_lookup(p_->peer_hashes, t, peer_h) && peer_h != hash) {
        p_->trigger_desync(t, hash, peer_h);
    }
}

void Session::race_begins() {
    p_->in_race = true;
    p_->race_pushed = p_->since_stall = 0;
    p_->waiting_first_race_input = true;
    p_->race_begins_ns = p_->last_now_ns;
}

void Session::race_ends() {
    p_->in_race = false;
    p_->waiting_first_race_input = false;
}

}  // namespace net
