#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>

#include "net/versus_link.h"

#include <SDL3/SDL.h>
#include <math.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <memory>
#include <thread>

#include "platform/log.h"

namespace net {
namespace {

enum MessageType : uint8_t { kCar = 1, kRace = 2 };
constexpr size_t kCarBytes = 0xD8 + 4 + keymap::kSlots + 2, kRaceBytes = 6;
constexpr int kCars = 264, kCourses = 19, kMakers = 18;
constexpr uint64_t kSecond = 1000000000ull;

uint64_t fnv(uint64_t h, const uint8_t* p, size_t n) {
    for (size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 0x100000001b3ull;
    return h;
}

void put_car(std::vector<uint8_t>& out, const CarChoice& c) {
    out.insert(out.end(), c.record.begin(), c.record.end());
    for (int v : {c.maker, c.drive, c.stock ? 1 : 0, c.automatic ? 1 : 0}) out.push_back(static_cast<uint8_t>(v));
    out.insert(out.end(), c.setup.map.slot.begin(), c.setup.map.slot.end());
    out.push_back(c.setup.right_stick ? 1 : 0);
    out.push_back(c.setup.ramp ? 1 : 0);
}

// The other PC is not trusted: a number out of range refuses the whole message.
bool get_car(const uint8_t* p, CarChoice& c) {
    std::copy_n(p, c.record.size(), c.record.begin());
    const int car = c.record[8] | c.record[9] << 8;
    if (car >= kCars) return false;
    p += c.record.size();
    c.maker = p[0], c.drive = p[1], c.stock = p[2] != 0, c.automatic = p[3] != 0;
    if (c.maker >= kMakers || c.drive > 15) return false;
    p += 4;
    for (uint8_t& s : c.setup.map.slot) {
        s = *p++;
        if (s > keymap::kNoFunction) return false;
    }
    c.setup.right_stick = p[0] != 0;
    c.setup.ramp = p[1] != 0;
    return true;
}

bool get_race(const uint8_t* p, RaceChoice& r) {
    r.course = p[0], r.dir = p[1], r.weather = p[2], r.night = p[3], r.mode = p[4], r.collide = p[5] != 0;
    return r.course < kCourses && r.dir < 2 && r.weather < 4 && r.night < 2 && r.mode < 3;
}

// Public STUN server (developers.cloudflare.com/realtime/turn: free, without an account). It gets a question of 20 bytes and sees only the address it came from.
constexpr char kStunHost[] = "stun.cloudflare.com", kStunPort[] = "3478";

// The name lookup may hang without a network: it gets its own thread, and nobody waits for it for long.
bool stun_server(Endpoint& out) {
    auto done = std::make_shared<std::promise<Endpoint>>();
    std::future<Endpoint> f = done->get_future();
    std::thread([done] {
        Endpoint e;
        addrinfo want{}, *list = nullptr;
        want.ai_family = AF_INET;
        want.ai_socktype = SOCK_DGRAM;
        if (getaddrinfo(kStunHost, kStunPort, &want, &list) == 0) {
            if (list) {
                const auto* a = reinterpret_cast<const sockaddr_in*>(list->ai_addr);
                e.ip[10] = e.ip[11] = 0xFF;
                std::copy_n(reinterpret_cast<const uint8_t*>(&a->sin_addr), 4, e.ip.begin() + 12);
                e.port = ntohs(a->sin_port);
            }
            freeaddrinfo(list);
        }
        done->set_value(e);
    }).detach();
    if (f.wait_for(std::chrono::milliseconds(1500)) != std::future_status::ready) return false;
    out = f.get();
    return out.port != 0;
}


}  // namespace

// Large files are read once, when the first connection is wanted.
const Identity& VersusLink::identity() {
    if (me_) return *me_;
    Identity id;
    std::vector<uint8_t> data;
    {
        std::ifstream f(std::filesystem::path(reinterpret_cast<const char8_t*>(setup_.program.c_str())), std::ios::binary);
        data.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    }
    id.program = fnv(0xcbf29ce484222325ull, data.data(), data.size());
    id.data = 0xcbf29ce484222325ull;
    for (const char* name : {"BUILD.TOC", "SLPM_660.22"}) {
        uint64_t size = 0;
        if (!setup_.game || !setup_.game->size(name, size) || size > 64u << 20) continue;
        data.assign(static_cast<size_t>(size), 0);
        setup_.game->read(name, 0, data.data(), size);
        id.data = fnv(id.data, data.data(), data.size());
    }
    me_ = id;
    return *me_;
}

bool VersusLink::open(std::string& err) {
#if defined(_MSC_VER)
    _set_FMA3_enable(0);   // sin, cos, ... give the same last bit on every processor
#endif
    peer_car_.reset();
    race_.reset();
    racing_ = was_connected_ = false;
    lost_at_ = 0;
    told_ = {};
    s_.reset();
    s_.emplace();
    s_->set_trouble(setup_.trouble);
    if (s_->open(setup_.port, !setup_.local_only, err) || s_->open(0, !setup_.local_only, err)) return true;
    s_.reset();
    return false;
}

std::vector<Endpoint> VersusLink::addresses() {
    std::vector<Endpoint> all = local_addresses(s_->port());
    Endpoint out, server;
    if (setup_.local_only) return all;
    if (!s_->outside(out) && stun_server(server)) {
        const uint64_t begin = SDL_GetTicksNS();
        s_->ask_outside(server, begin);
        for (uint64_t now = begin; now - begin < 3 * kSecond / 2 && !s_->outside(out); now = SDL_GetTicksNS()) {
            s_->poll(now);
            SDL_Delay(5);
        }
    }
    if (s_->outside(out) && std::find(all.begin(), all.end(), out) == all.end()) all.push_back(out);
    return all;
}

bool VersusLink::ask_outside() {
    std::string err;
    if (!start_host(random_session(), err)) return false;
    addresses();
    Endpoint out;
    const bool ok = s_->outside(out);
    leave();
    return ok;
}

bool VersusLink::start_host(uint64_t session, std::string& err) {
    if (!open(err)) return false;
    s_->start(true, session, identity(), {});
    return true;
}

bool VersusLink::start_join(uint64_t session, const std::vector<Endpoint>& at, std::string& err) {
    if (!open(err)) return false;
    s_->start(false, session, identity(), at);
    return true;
}

void VersusLink::leave() {
    if (s_) s_->leave();
    s_.reset();
    racing_ = false;
}

// A box stops the main loop. The connection goes on in a thread meanwhile: players send each other the codes with a box open.
bool VersusLink::box(const std::string& text, const char* yes, bool error) {
    std::atomic<bool> stop = false;
    std::thread line;
    if (s_) line = std::thread([&] {
        while (!stop) {
            s_->poll(SDL_GetTicksNS());
            SDL_Delay(10);
        }
    });
    int id = 0;
    if (setup_.quiet) {
        log_info("net: box: %s", text.c_str());
        SDL_Delay(2000);
        id = 1;
    } else {
        const SDL_MessageBoxButtonData buttons[] = {{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, yes ? "閉じる" : "OK"}, {0, 1, yes ? yes : ""}};
        const SDL_MessageBoxData data{error ? SDL_MESSAGEBOX_ERROR : SDL_MESSAGEBOX_INFORMATION, SDL_GetKeyboardFocus(), "KAIDO native - ネット対戦", text.c_str(), yes ? 2 : 1, buttons, nullptr};
        if (!SDL_ShowMessageBox(&data, &id)) id = 0;
    }
    stop = true;
    if (line.joinable()) line.join();
    return id == 1;
}

// Puts the own code on the clipboard. Returns what to add to the box.
std::string VersusLink::give_code() {
    SDL_SetClipboardText(encode({s_->session(), s_->host(), addresses()}).c_str());
    told_ = {};
    return s_->outside(told_) ? "" : "\n\n（外から見たアドレスは調べられませんでした。同じネットワーク、VPN、IPv6 ならつながります。）";
}

void VersusLink::key() {
    if (connected()) {
        if (box("相手とつながっています。切断しますか？", "切断する")) leave();
        return;
    }
    std::string text, err;
    if (char* clip = SDL_GetClipboardText()) {
        text = clip;
        SDL_free(clip);
    }
    Code c;
    bool found = decode(text, c);
    const bool waiting = s_ && s_->state() == State::kWaiting;
    const bool same = found && waiting && s_->session() == c.session;
    if (found && c.host && std::find(hosted_.begin(), hosted_.end(), c.session) != hosted_.end()) found = false;   // the own code, still on the clipboard
    if (same && !s_->host()) {   // the port must stay the one the other player was told
        const std::string note = give_code();
        box("接続を待っています。\n\n返事のコードをもう一度クリップボードに入れました。相手（ホスト）に送ってください。" + note);
    } else if (same && !c.host) {
        s_->start(true, c.session, identity(), c.at);
        box("相手の返事のコードを読みました。接続を待っています。");
    } else if (found && c.host) {
        if (!start_join(c.session, c.at, err)) {
            box("通信を始められませんでした。\n" + err, nullptr, true);
            return;
        }
        const std::string note = give_code();
        box("相手（ホスト）のコードで接続を始めました。\n\nつながらないときは、クリップボードに入った返事のコードを相手に送ってください。\n相手がそれをコピーして F8 を押すと、つながりやすくなります。" + note);
    } else {
        if (found && !box("クリップボードにあるのは、終わった接続の返事のコードです。\n\n相手がホストのときは、相手の新しいコードをコピーしてから F8 を押してください。\n自分がホスト（1P）になることもできます。", "ホストになる")) return;
        if (!waiting || !s_->host()) {
            const uint64_t session = random_session();
            if (!start_host(session, err)) {
                box("通信を始められませんでした。\n" + err, nullptr, true);
                return;
            }
            hosted_.push_back(session);
        }
        const std::string note = give_code();
        box("あなたがホスト（1P）です。\n\n接続コードをクリップボードに入れました。チャットなどで相手に送ってください。\n相手はコードをコピーして、ゲームの画面で F8 を押します。\n\n相手から返事のコードが来たら、それをコピーして F8 を押してください。\n\nコードにはこの PC のアドレスが入っています。対戦する相手だけに送ってください。" + note);
    }
}

void VersusLink::poll(uint64_t now_ns) {
    if (!s_) return;
    s_->poll(now_ns);
    if (connected() && !was_connected_) {
        was_connected_ = true;
        log_info("net: connected as %s", host() ? "host (player 1)" : "guest (player 2)");
    }
    Message m;
    while (s_->receive(m)) {
        CarChoice c;
        RaceChoice r;
        if (m.type == kCar && host() && m.data.size() == kCarBytes && get_car(m.data.data(), c)) {
            peer_car_ = c;
        } else if (m.type == kRace && !host() && m.data.size() == kRaceBytes + kCarBytes && get_race(m.data.data(), r) && get_car(m.data.data() + kRaceBytes, c)) {
            race_.emplace(r, c);
        } else {
            log_error("net: bad message of type %d (%zu bytes)", m.type, m.data.size());
            leave();
            return;
        }
    }
    if (s_->state() == State::kLost && lost_at_ == 0) {
        lost_at_ = now_ns;
        race_ends();
        log_info("net: connection ended, reason %d", static_cast<int>(s_->lost()));
    }
}

std::string VersusLink::status(uint64_t now_ns) const {
    if (!s_) return "";
    switch (s_->state()) {
    case State::kWaiting:
        if (Endpoint now; told_.port != 0 && s_->outside(now) && !(now == told_)) return "NET: THE ADDRESS HAS CHANGED. PRESS F8 AND SEND THE NEW CODE";
        return s_->host() ? "NET: WAITING FOR THE OTHER PLAYER" : "NET: CONNECTING...";
    case State::kConnected:
        if (racing_) return waits_from_ != 0 && now_ns - waits_from_ > kSecond / 2 ? "NET: WAITING FOR THE OTHER PLAYER" : "";
        {
            char b[64];
            std::snprintf(b, sizeof b, "NET: CONNECTED  %s  %.0f ms", s_->host() ? "HOST 1P" : "GUEST 2P", s_->rtt_ms());
            return b;
        }
    case State::kLost:
        if (now_ns - lost_at_ > 10 * kSecond) return "";
        switch (s_->lost()) {
        case Lost::kLeft: return "NET: THE OTHER PLAYER HAS LEFT";
        case Lost::kOtherProgram: return "NET: THE OTHER PC HAS ANOTHER VERSION OF THE PROGRAM";
        case Lost::kOtherData: return "NET: THE OTHER PC HAS OTHER GAME DATA";
        case Lost::kDesync: return "NET: THE RACES OF THE TWO PCS DIFFER";
        default: return "NET: CONNECTION LOST";
        }
    case State::kOff: break;
    }
    return "";
}

void VersusLink::send_car(const CarChoice& c) {
    std::vector<uint8_t> d;
    put_car(d, c);
    if (connected()) s_->send(kCar, std::move(d));
}

CarChoice VersusLink::take_car() {
    const CarChoice c = peer_car_.value_or(CarChoice{});
    peer_car_.reset();
    return c;
}

void VersusLink::send_race(const RaceChoice& r, const CarChoice& c) {
    std::vector<uint8_t> d;
    for (int v : {r.course, r.dir, r.weather, r.night, r.mode, r.collide ? 1 : 0}) d.push_back(static_cast<uint8_t>(v));
    put_car(d, c);
    if (connected()) s_->send(kRace, std::move(d));
}

bool VersusLink::take_race(RaceChoice& r, CarChoice& c) {
    if (!race_) return false;
    r = race_->first;
    c = race_->second;
    race_.reset();
    return true;
}

void VersusLink::race_begins() {
    if (racing_) race_ends();
    racing_ = true;
    waits_from_ = 0;
    shown_ = stood_ = guessed_ = longest_ = spent_ = spent_max_ = 0;
    for (PadTracker& t : trackers_) t = PadTracker{};
    if (s_) {
        s_->race_begins();
        s_->poll(SDL_GetTicksNS());   // what was sent just now goes out before the loading
    }
}

void VersusLink::report() const {
    if (shown_ == 0) return;
    const double n = static_cast<double>(shown_);
    log_info("net: race: %.0f ticks, clock stood still %llu times (longest %.0f ms), %.1f ticks ahead of the other player, round trip %.0f ms, steps %.2f ms (worst %.1f)", n,
             static_cast<unsigned long long>(stood_), static_cast<double>(longest_) / 1e6, static_cast<double>(guessed_) / n, s_ ? s_->rtt_ms() : 0.0,
             static_cast<double>(spent_) / 1e6 / n, static_cast<double>(spent_max_) / 1e6);
}

void VersusLink::race_ends() {
    report();
    shown_ = 0;
    racing_ = false;
    if (s_) s_->race_ends();
}

bool VersusLink::clock(const PadInput& own, uint64_t now_ns) {
    if (!s_->push(own, now_ns)) {
        if (waits_from_ == 0) waits_from_ = now_ns;
        ++stood_;
        return false;
    }
    if (waits_from_ != 0 && shown_ > 0) longest_ = std::max(longest_, now_ns - waits_from_);
    waits_from_ = 0;
    ++shown_;
    return true;
}

bool VersusLink::next(PadFrame out[2]) {
    PadInput in[2];
    if (!s_ || !s_->take(in)) return false;
    for (int i = 0; i < 2; ++i) out[i] = trackers_[i].advance(s_->next_tick(), in[i]);
    return true;
}

std::vector<std::array<PadFrame, 2>> VersusLink::ahead() const {
    std::vector<std::array<PadFrame, 2>> all(s_ ? s_->ahead() : 0);
    PadTracker t[2] = {trackers_[0], trackers_[1]};
    for (size_t k = 0; k < all.size(); ++k) {
        PadInput in[2];
        s_->ahead(k, in);
        for (size_t i = 0; i < 2; ++i) all[k][i] = t[i].advance(s_->next_tick() + k + 1, in[i]);
    }
    return all;
}

void VersusLink::shown(uint64_t ns) {
    if (!racing()) return;
    guessed_ += s_->ahead();
    spent_ += ns;
    spent_max_ = std::max(spent_max_, ns);
    if (setup_.log_ticks && shown_ % 600 == 0) report();
}

void VersusLink::ticked(uint32_t state_hash) {
    if (!racing()) return;
    s_->set_state_hash(state_hash);
    if (setup_.log_ticks) log_info("nethash %08x", state_hash);
}

}  // namespace net
