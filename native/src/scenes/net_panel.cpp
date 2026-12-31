#include "scenes/net_panel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

#include "audio/sound_system.h"
#include "render/renderer.h"
#include "scenes/info_text.h"
#include "ui/net_glyphs.h"

namespace versus {
namespace {

using garage::InfoText;
constexpr float kPi = 3.14159265f;
struct Rgb {
    float r, g, b;   // of 255
};
constexpr Rgb kNavy{8, 18, 100}, kPaper{200, 202, 208}, kButton{158, 160, 168}, kGold{196, 152, 38}, kBlack{0, 0, 0};
constexpr int kInk = 0, kLight = 1, kRed = 3, kBlue = 4;   // colours of the fonts

void corner(GsVertex& v, float x, float y, Rgb c, float a, float tu = 0, float tv = 0, float flags = 0) {
    v = GsVertex{x, y, tu, tv, c.r, c.g, c.b, a, flags};
}

void round_box(GsBatch& gs, const GpuTexture& out, float x, float y, float w, float h, float r, Rgb c, float a) {
    std::vector<std::array<float, 2>> rim;
    constexpr int kSteps = 8;
    const float cx[4] = {x + w - r, x + r, x + r, x + w - r}, cy[4] = {y + h - r, y + h - r, y + r, y + r};
    for (int q = 0; q < 4; ++q)
        for (int i = 0; i <= kSteps; ++i) {
            const float t = (static_cast<float>(q) + static_cast<float>(i) / kSteps) * kPi / 2;
            rim.push_back({cx[q] + r * std::cos(t), cy[q] + r * std::sin(t)});
        }
    for (size_t i = 0; i < rim.size(); ++i) {
        const auto &p = rim[i], &q = rim[(i + 1) % rim.size()];
        GsVertex t[3];
        corner(t[0], x + w / 2, y + h / 2, c, a);
        corner(t[1], p[0], p[1], c, a);
        corner(t[2], q[0], q[1], c, a);
        gs.add_triangle(out, nullptr, GsBlend::kNormal, t);
    }
}

// UTF-8 to the glyph codes of the fonts 19068 and 19069.
InfoText::Glyphs glyphs(const std::string& s, int bank) {
    InfoText::Glyphs g;
    for (size_t i = 0; i < s.size();) {
        const uint8_t b = static_cast<uint8_t>(s[i]);
        const int n = b < 0x80 ? 1 : b < 0xE0 ? 2 : 3;
        uint32_t c = n == 1 ? b : b & (n == 2 ? 0x1Fu : 0x0Fu);
        for (int k = 1; k < n; ++k) c = c << 6 | (static_cast<uint8_t>(s[i + static_cast<size_t>(k)]) & 0x3Fu);
        i += static_cast<size_t>(n);
        const auto it = std::lower_bound(std::begin(ui::kNetGlyphs), std::end(ui::kNetGlyphs), c, [](const ui::NetGlyph& e, uint32_t v) { return e.unicode < v; });
        if (it != std::end(ui::kNetGlyphs) && it->unicode == c) g.push_back(it->code | static_cast<uint32_t>(bank) << 16);
    }
    return g;
}

// A line of text; centred on x with `centre`.
void net_text(const home::HomeArt& kit, GsBatch& gs, const GpuTexture& out, float x, float y, const std::string& s, bool big, int bank, float a, bool centre) {
    const InfoText::Glyphs g = glyphs(s, bank);
    const auto font = big ? InfoText::kBig : InfoText::kSmall;
    float pen = centre ? std::floor(x - static_cast<float>(InfoText::width(kit, g, font)) / 2) : x;
    for (const uint32_t c : g) {
        if ((c & 0xFFFF) != 0) {
            const GpuTexture* tex = InfoText::cell(kit, c, font);
            const float w = static_cast<float>(tex->w), h = static_cast<float>(tex->h);
            const Rgb k{128, 128, 128};
            GsVertex t[3];
            corner(t[0], pen, y, k, a, 0, 0, 1);
            corner(t[1], pen + w, y, k, a, 1, 0, 1);
            corner(t[2], pen, y + h, k, a, 0, 1, 1);
            gs.add_triangle(out, tex, GsBlend::kNormal, t);
            corner(t[0], pen + w, y + h, k, a, 1, 1, 1);
            gs.add_triangle(out, tex, GsBlend::kNormal, t);
        }
        pen += static_cast<float>(InfoText::width(kit, {c}, font));
    }
}

}  // namespace

NetPanel::Page NetPanel::page() const {
    if (link_->connected()) return Page::kConnected;
    if (link_->waiting()) return link_->host() ? Page::kHost : Page::kGuest;
    return Page::kMenu;
}

std::vector<NetPanel::Item> NetPanel::items() const {
    switch (page_) {
    case Page::kMenu: return {Item::kBeHost, Item::kRead, Item::kClose};
    case Page::kHost: return {Item::kRead, Item::kCopy, Item::kStop, Item::kClose};
    case Page::kGuest: return {Item::kCopy, Item::kStop, Item::kClose};
    case Page::kConnected: break;
    }
    return {Item::kClose, Item::kLeave};
}

void NetPanel::open() {
    shown_ = true;
    age_ = blink_ = cursor_ = 0;
    page_ = page();
    note_.clear();
}

void NetPanel::watch() {
    if (!link_) return;
    const bool on = link_->connected(), lost = link_->lost().has_value();
    if (on && !was_connected_) audio::sound().cue(audio::kCueOk);
    if (lost && !was_lost_) {
        if (!shown_) open();
        page_ = page();
        cursor_ = 0;
        switch (*link_->lost()) {
        case net::Lost::kLeft: note_ = "相手が切断しました。"; break;
        case net::Lost::kOtherProgram: note_ = "相手のゲームの版が違います。同じ版にそろえてください。"; break;
        case net::Lost::kOtherData: note_ = "相手のゲームのデータが違います。"; break;
        case net::Lost::kDesync: note_ = "2台のレースの内容がずれたので、切断しました。"; break;
        default: note_ = "相手からの通信が途切れました。"; break;
        }
    }
    was_connected_ = on;
    was_lost_ = lost;
    if (shown_ && page() != page_) {
        page_ = page();
        cursor_ = 0;
        note_.clear();
    }
}

void NetPanel::ok(Item item) {
    using Read = net::VersusLink::Read;
    note_.clear();
    audio::sound().cue(audio::kCueOk);
    switch (item) {
    case Item::kBeHost:
        if (!link_->host_new()) note_ = "通信を始められませんでした。";
        break;
    case Item::kRead:
        switch (link_->read_code()) {
        case Read::kNoCode: note_ = "コードがありません。コピーしてから選んでください。"; break;
        case Read::kOwn: note_ = "これは自分のコードです。相手に送ってください。"; break;
        case Read::kOld: note_ = "終わった接続のコードです。ホストの新しいコードが必要です。"; break;
        case Read::kError: note_ = "通信を始められませんでした。"; break;
        case Read::kAnswered: note_ = "返事のコードを読み取りました。接続しています。"; break;
        case Read::kJoined: break;
        }
        break;
    case Item::kCopy: link_->give_code(); break;
    case Item::kStop:
    case Item::kLeave: link_->leave(); break;
    case Item::kClose: shown_ = false; break;
    }
    if (page() != page_) {
        page_ = page();
        cursor_ = 0;
    }
}

void NetPanel::tick(const PadFrame& in) {
    ++age_;
    ++blink_;
    const std::vector<Item> all = items();
    const int n = static_cast<int>(all.size());
    const int step = (in.triggered & pad::kDown) != 0 ? 1 : (in.triggered & pad::kUp) != 0 ? -1 : 0;
    if (step != 0) {
        cursor_ = (cursor_ + step + n) % n;
        blink_ = 0;
        audio::sound().cue(audio::kCueMove);
    } else if ((in.triggered & (pad::kCross | pad::kCircle)) != 0) {
        ok(all[static_cast<size_t>(cursor_)]);
    } else if ((in.triggered & (pad::kTriangle | pad::kSquare | pad::kStart)) != 0) {
        audio::sound().cue(audio::kCueCancel);
        shown_ = false;
    }
}

void NetPanel::draw(GsBatch& gs, const GpuTexture& out, bool hint) const {
    if (!link_ || !kit_) return;
    if (hint) {
        const char* s = link_->connected() ? "START  ネット対戦　　接続中" : link_->waiting() ? "START  ネット対戦　　相手を待っています" : "START  ネット対戦";
        const float w = static_cast<float>(InfoText::width(*kit_, glyphs(s, kInk), InfoText::kSmall)) + 24;
        round_box(gs, out, 46, 342, w, 20, 10, kPaper, 100);
        net_text(*kit_, gs, out, 58, 344, s, false, link_->connected() ? kBlue : kInk, 128, false);
    }
    if (!shown_) return;
    const float a = std::min(static_cast<float>(age_) / 8.0f, 1.0f);
    round_box(gs, out, 0, 0, static_cast<float>(Renderer::kTargetW), static_cast<float>(Renderer::kTargetH), 0.01f, kBlack, 56 * a);
    const std::vector<Item> all = items();
    const float x = 60, w = 520, h = 162 + 32 * static_cast<float>(all.size()), y = std::floor((400 - h) / 2);
    round_box(gs, out, x, y, w, h, 14, kNavy, 124 * a);
    round_box(gs, out, x + 2, y + 2, w - 4, h - 4, 12, kPaper, 128 * a);
    if (a < 1.0f) return;
    net_text(*kit_, gs, out, x + w / 2, y + 12, "ネット対戦", true, kInk, 128, true);

    std::vector<std::string> body;
    const Item now = all[static_cast<size_t>(cursor_)];
    if (link_->preparing()) {
        body = {"コードを準備しています。"};
    } else if (page_ == Page::kMenu) {
        if (now == Item::kBeHost) body = {"接続コードを作って、クリップボードに入れます。", "チャットなどで相手に送ってください。"};
        else if (now == Item::kRead) body = {"ホストから届いた接続コードを、先にコピーしてください。", "コピーしたら、これを選んでください。"};
        else body = {"2台のPCをつないで、VS BATTLEで対戦できます。"};
    } else if (page_ == Page::kHost) {
        body = {"接続コードをクリップボードに入れました。", "対戦する相手だけに送ってください。", "相手から返事のコードが届いたら、コピーしてから読み取ります。"};
    } else if (page_ == Page::kGuest) {
        body = {"ホストに接続しています。", "つながらないときは、クリップボードに入れた返事のコードを", "ホストに送ってください。"};
    } else {
        char s[64];
        std::snprintf(s, sizeof s, "%s　　通信の応答 %.0f ms", link_->host() ? "ホスト (1P)" : "ゲスト (2P)", link_->rtt_ms());
        body = {"相手とつながりました。VS BATTLEを選べます。", s};
    }
    float ty = y + 44;
    for (const std::string& s : body) net_text(*kit_, gs, out, x + w / 2, ty, s, false, kInk, 128, true), ty += 20;
    std::string note = note_;
    if (note.empty() && link_->address_changed()) note = "アドレスが変わりました。もう一度コピーして送ってください。";
    else if (note.empty() && link_->waiting() && !link_->preparing() && link_->only_near()) note = "外のアドレスが不明です。同じネットワークならつながります。";
    net_text(*kit_, gs, out, x + w / 2, y + 110, note, false, kRed, 128, true);

    const float pulse = 0.65f + 0.35f * std::cos(static_cast<float>(blink_ % 60) / 60.0f * 2 * kPi);
    for (size_t i = 0; i < all.size(); ++i) {
        const float by = y + 138 + 32 * static_cast<float>(i), bw = 360, bx = x + (w - bw) / 2;
        round_box(gs, out, bx, by, bw, 26, 13, kButton, 128);
        if (static_cast<int>(i) == cursor_) round_box(gs, out, bx, by, bw, 26, 13, kGold, 128 * pulse);
        const char* s = "";
        switch (all[i]) {
        case Item::kBeHost: s = "ホストになる (1P)"; break;
        case Item::kRead: s = page_ == Page::kHost ? "返事のコードを読み取る" : "ホストのコードを読み取る (2P)"; break;
        case Item::kCopy: s = page_ == Page::kHost ? "コードをもう一度コピーする" : "返事のコードをもう一度コピーする"; break;
        case Item::kStop: s = "接続をやめる"; break;
        case Item::kLeave: s = "切断する"; break;
        case Item::kClose: s = "閉じる"; break;
        }
        net_text(*kit_, gs, out, x + w / 2, by + 5, s, false, kInk, 128, true);
    }
}

void NetPanel::draw_wait(GsBatch& gs, const GpuTexture& out, bool can_cancel) const {
    if (!kit_) return;
    round_box(gs, out, 120, 180, 400, 88, 14, kNavy, 128);
    round_box(gs, out, 122, 182, 396, 84, 12, kPaper, 128);
    net_text(*kit_, gs, out, 320, can_cancel ? 200.0f : 213.0f, "相手の準備を待っています", true, kInk, 128, true);
    if (can_cancel) net_text(*kit_, gs, out, 320, 236, "△ 車を選びなおす", false, kInk, 128, true);
}

void NetPanel::draw_stand(GsBatch& gs, const GpuTexture& out) const {
    if (!kit_) return;
    round_box(gs, out, 220, 210, 200, 28, 14, kNavy, 100);
    net_text(*kit_, gs, out, 320, 216, "相手を待っています", false, kLight, 128, true);
}

// ------------------------------------------------------------------ the icon
namespace {

struct P2 {
    float x, y;
};
float segment(P2 p, P2 a, P2 b) {
    const float dx = b.x - a.x, dy = b.y - a.y, l = dx * dx + dy * dy;
    const float t = l > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / l, 0.0f, 1.0f) : 0.0f;
    return std::hypot(p.x - a.x - t * dx, p.y - a.y - t * dy);
}
float line(P2 p, const std::vector<P2>& v) {
    float d = 1e9f;
    for (size_t i = 0; i + 1 < v.size(); ++i) d = std::min(d, segment(p, v[i], v[i + 1]));
    return d;
}
float polygon(P2 p, const std::vector<P2>& v) {   // distance, negative inside
    float d = 1e9f;
    bool in = false;
    for (size_t i = 0, j = v.size() - 1; i < v.size(); j = i++) {
        d = std::min(d, segment(p, v[i], v[j]));
        if ((v[i].y > p.y) != (v[j].y > p.y) && p.x < (v[j].x - v[i].x) * (p.y - v[i].y) / (v[j].y - v[i].y) + v[i].x) in = !in;
    }
    return in ? -d : d;
}

}  // namespace

std::vector<uint8_t> NetPanel::icon() {
    using Ink = std::array<int, 3>;
    constexpr Ink kK{0, 0, 0}, kW{255, 255, 255}, kY{235, 175, 20};
    const std::vector<P2> body{{0, 9}, {1, 6.5f}, {7, 4.6f}, {12, 1.2f}, {15, .3f}, {21, .4f}, {26, 3.6f}, {30, 4.4f}, {30.6f, 9}, {29, 11.4f}, {1.5f, 11.4f}};
    const std::vector<P2> front{{9.6f, 4.6f}, {13, 2}, {16, 1.5f}, {16, 4.4f}}, rear{{17.2f, 1.5f}, {20.6f, 1.6f}, {24, 4.3f}, {17.2f, 4.4f}}, lamp{{1.6f, 7.4f}, {5.6f, 6}, {5, 7.8f}, {1.6f, 8.6f}};
    const std::vector<P2> v{{21.5f, 30.5f}, {25.5f, 41}, {29.5f, 30.5f}};
    std::vector<P2> s;
    for (int i = 0; i <= 12; ++i) {   // two arcs
        const float t = (-20.0f - 250.0f * static_cast<float>(i) / 12) * kPi / 180;
        s.push_back({38.2f + 3.6f * std::cos(t), 33.1f + 2.7f * std::sin(t)});
    }
    for (int i = 0; i <= 12; ++i) {
        const float t = (-90.0f + 250.0f * static_cast<float>(i) / 12) * kPi / 180;
        s.push_back({38.2f + 3.8f * std::cos(t), 38.4f + 2.7f * std::sin(t)});
    }
    s.erase(s.begin() + 11, s.begin() + 14);   // the slanted middle
    const auto ink = [&](P2 p, Ink& c) {
        if (std::min(line(p, v), line(p, s)) < 1.9f) return c = kY, true;
        if (std::min(line(p, v), line(p, s)) < 3.3f) return c = kK, true;
        for (int side = 0; side < 2; ++side) {
            const P2 q{(side == 0 ? p.x - 33.4f : 30.6f - p.x) / 1.25f, (p.y - 43.5f) / 1.25f};
            for (const float x : {6.6f, 24.2f}) {
                const float d = std::hypot(q.x - x, q.y - 11);
                if (d < 2.3f) return c = kW, true;
                if (d < 3.5f) return c = kK, true;
            }
            if (polygon(q, lamp) < 0) return c = kY, true;
            if (polygon(q, front) < 0 || polygon(q, rear) < 0) return c = kW, true;
            const float d = polygon(q, body);
            if (d < 0) return c = kK, true;
            if (d < 0.9f) return c = kW, true;
        }
        const float dx = p.x - 32, dy = p.y - 21.5f, r = std::hypot(dx, dy + 3.5f);
        if (std::hypot(dx, dy) < 3.0f) return c = kY, true;
        if (dy + 3.5f < 0 && std::abs(dx) <= -(dy + 3.5f) * 1.05f + 1.0f)
            for (const float at : {5.0f, 10.0f, 15.0f})
                if (std::abs(r - at) < 1.6f) return c = kK, true;
        return false;
    };
    constexpr int kSub = 4;
    std::vector<uint8_t> px(static_cast<size_t>(kIconSize) * kIconSize * 4);
    for (int y = 0; y < kIconSize; ++y)
        for (int x = 0; x < kIconSize; ++x) {
            int sum[3] = {}, n = 0;
            for (int k = 0; k < kSub * kSub; ++k) {
                Ink c{};
                const P2 p{(static_cast<float>(x) + (static_cast<float>(k % kSub) + .5f) / kSub) * 64 / kIconSize, (static_cast<float>(y) + (static_cast<float>(k / kSub) + .5f) / kSub) * 64 / kIconSize};
                if (p.x < 1 || p.y < 1 || p.x > 63 || p.y > 63 || !ink(p, c)) continue;
                for (int i = 0; i < 3; ++i) sum[i] += c[static_cast<size_t>(i)];
                ++n;
            }
            uint8_t* o = &px[(static_cast<size_t>(y) * kIconSize + static_cast<size_t>(x)) * 4];
            for (int i = 0; i < 3; ++i) o[i] = static_cast<uint8_t>(n ? sum[i] / n : 0);
            o[3] = static_cast<uint8_t>(128 * n / (kSub * kSub));   // 128 = opaque, as the pictures of the game
        }
    return px;
}

}  // namespace versus
