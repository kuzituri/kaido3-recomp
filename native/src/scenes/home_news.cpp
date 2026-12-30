#include "scenes/home_news.h"

#include <algorithm>
#include <cmath>
#include <functional>

#include "formats/car_db.h"
#include "formats/toc.h"
#include "game/day_advance.h"
#include "game/day_internal.h"
#include "platform/log.h"
#include "render/model_xform.h"
#include "scenes/car_pages_art.h"
#include "scenes/category_art.h"
#include "scenes/day_shop_art.h"
#include "scenes/info_text.h"
#include "scenes/mode_select_submenu.h"
#include "scenes/rival_info.h"

namespace homenews {
namespace {

using garage::InfoText;
namespace day_impl = game::day_impl;

constexpr uint32_t kTocFirst = 19634, kTocRaceTitle = 19729;   // instances 0x58..0x68, 0x69
constexpr uint32_t toc_of(uint32_t instance) { return instance == 0x69 ? kTocRaceTitle : kTocFirst + instance - 0x58; }

constexpr uint32_t kTocHeader = 19301, kTocHelp = 19241;
constexpr int32_t kOfx = 27648, kOfyFb0 = 29184;
constexpr int kPropAlpha = 15, kPropBank = 23;
constexpr uint32_t kCommaPart = 9;       // comma of the millions, the group of the digits is the first child of part 11
constexpr uint32_t kDigitsPart = 11, kMakerPart = 13, kNamePart = 14, kTypePart = 15;
constexpr uint32_t kFirstDigit = 4;      // picture of the digit 0
constexpr int kValueDigits = 6;          // the digits after them are the zeros of the 1,000 CP
constexpr int kTypeBank = 4;
constexpr uint32_t kMsgCar = 0x16, kMsgCarType = 0x142, kMsgCourseTitle = 0x403;
constexpr uint32_t kLatinNames = 0x15;   // FUN_00319F10: the course names in Latin letters follow the Japanese ones
constexpr size_t kDbMaker = 0x2F5;
constexpr size_t kSpecialCar = 0x3880;
constexpr uint32_t kPartsMark = 12;      // package 0x62: PARTS, or CAR

size_t event_at(day_impl::Sys& s, int pos) {
    return day_impl::kEvents + 0x8C + static_cast<size_t>(day_impl::List(s, day_impl::kEvents, 0x80, 0x84, 0x88).data(pos)) * 0x1C;
}

// Position of the event (type, kind) in the queue, or -1.
int find_event(day_impl::Sys& s, int type, int kind) {
    const int n = day_impl::List(s, day_impl::kEvents, 0x80, 0x84, 0x88).size();
    for (int i = 0; i < n; ++i) {
        const size_t o = event_at(s, i);
        if (s.u8(o) == type && s.s32(o + 4) == 1 && s.s32(o + 8) == kind) return i;
    }
    return -1;
}

// FUN_00240410: picture of an ADVANCE race; the races without a picture of their own show the first.
uint32_t advance_picture(int race) {
    constexpr int kRaces[] = {1, 2, 4, 6, 8, 10, 12, 13, 15, 16, 18, 19, 21, 22, 24, 25, 27, 28, 29};
    const auto it = std::find(std::begin(kRaces), std::end(kRaces), race);
    return it == std::end(kRaces) ? 0u : static_cast<uint32_t>(it - std::begin(kRaces));
}

}  // namespace

bool NewsArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t i = 0x58; i <= 0x69; ++i) {
        const uint32_t t = toc_of(i);
        if (kit.pk_.count(t) != 0) continue;
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, t, data, err) || !kit.pk_[t].parse(std::move(data), err)) {
            err = "NEWS package " + std::to_string(t) + ": " + err;
            return false;
        }
    }
    return true;
}

bool NewsArt::next(const saveio::SaveData& save, uint32_t& rng, News& out) {
    out = News{};
    if (!save.usable()) return false;
    auto& sys = const_cast<std::vector<uint8_t>&>(save.sys);   // the view is only read here
    day_impl::Sys s(sys);
    constexpr struct { int type, kinds; } kTypes[2] = {{6, 8}, {7, 3}};
    for (const auto& t : kTypes) {
        for (int kind = 0; kind < t.kinds; ++kind) {
            const int pos = find_event(s, t.type, kind);
            if (pos < 0) continue;
            out.type = t.type;
            out.kind = kind;
            out.slot = s.s32(event_at(s, pos) + 16);
            day_impl::Rand rand(rng);
            for (int& p : out.picture) p = static_cast<int>(rand() % 5u);
            return true;
        }
    }
    return false;
}

void NewsArt::remove(saveio::SaveData& save, const News& n) {
    day_impl::Sys s(save.sys);
    const int pos = find_event(s, n.type, n.kind);
    if (pos >= 0) day_impl::List(s, day_impl::kEvents, 0x80, 0x84, 0x88).remove(pos);
}

void NewsArt::open(Renderer& r, const IFileSource& game, const saveio::SaveData& save, const News& n) {
    std::string err;
    close(r);
    if (n.type == 7) {
        tables_ = game::day_tables(game);
        if (!parts_ok_) parts_ok_ = parts_.load(game, err);
        return;
    }
    if (!dealer_ok_) dealer_ok_ = game::load_dealer_data(game, dealer_, err);
    if (!dealer_ok_) {
        log_info("news: %s", err.c_str());
        return;
    }
    const std::vector<game::UsedListing> cars = game::used_listings(save);
    if (n.slot < 0 || n.slot >= static_cast<int>(cars.size())) return;
    game::UsedListing car = cars[static_cast<size_t>(n.slot)];
    car.kind = n.kind;
    price_ = game::used_price(car, dealer_);
    model_ = car.record[8] | (car.record[9] << 8);
    const size_t db = static_cast<size_t>(model_) * cardb::kCarDbRecBytes + kDbMaker;
    maker_ = db < dealer_.car_db.size() ? dealer_.car_db[db] : 0;
    saveio::SaveData sv = save;
    if (sv.sys.size() < kSpecialCar + car.record.size()) return;
    std::copy(car.record.begin(), car.record.end(), sv.sys.begin() + kSpecialCar);
    sv.select_car(-1);
    car_ok_ = g3d_.load(r, game, sv, err);
    if (!car_ok_) log_info("news: no 3D car: %s", err.c_str());
}

void NewsArt::close(Renderer& r) {
    if (car_ok_) g3d_.unload(r);
    car_ok_ = false;
}

void NewsArt::used_car(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const News& n) const {
    const uint32_t row = n.kind == 7 ? 1u : n.kind == 2 ? 2u : 0u;
    const uint32_t pk = toc_of(0x5B + row), words = toc_of(0x5E + row);
    const UiPackage& p = kit.pkg(pk);
    int type = 0;
    uint32_t idx = 0;
    p.part(kDigitsPart, type, idx);
    if (const UiComp* digits = type == 1 ? p.comp_of(static_cast<int>(p.groups[idx].id)) : nullptr) {
        for (int i = 0; i < static_cast<int>(digits->n); ++i) {
            const uint32_t part = digits->first + static_cast<uint32_t>(i);
            int value = 0;
            if (i < kValueDigits) {
                const double ten = std::pow(10.0, static_cast<int>(digits->n) - i - 4);
                value = static_cast<int>(price_ / ten);
                if (value < 1) cx.ov[{pk, part}][kPropAlpha] = 0.0;
            }
            cx.frame_ov[{pk, part}] = kFirstDigit + static_cast<uint32_t>(value % 10);
        }
    }
    if (price_ < 1000) cx.ov[{pk, kCommaPart}][kPropAlpha] = 0.0;
    cx.frame_ov[{words, 0u}] = static_cast<uint32_t>(n.picture[0]);
    cx.frame_ov[{words, 1u}] = static_cast<uint32_t>(n.picture[1]) + 5u;
    kit.walk(cx, pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    dayshop::DayShopArt::put_msg(kit, cx, pk, kMakerPart, static_cast<uint32_t>(maker_));
    dayshop::DayShopArt::put_msg(kit, cx, pk, kNamePart, kMsgCar + static_cast<uint32_t>(model_));
    dayshop::DayShopArt::put_msg(kit, cx, pk, kTypePart, kMsgCarType + static_cast<uint32_t>(model_), {}, kTypeBank);
    // The words of the seller stand in a turned group.
    const size_t from = cx.out->size();
    kit.walk(cx, words, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    const UiPackage& w = kit.pkg(words);
    const UiComp* root = w.comp_of(-1);
    if (root == nullptr) return;
    w.part(root->first, type, idx);
    if (type != 1) return;
    const UiGroup& g = w.groups[idx];
    const double turn = g.rot * 3.14159265358979323846 / 180.0, c = std::cos(turn), s = std::sin(turn);
    const double px = kOfx + 16.0 * (g.x - 0.5), py = kOfyFb0 + 16.0 * g.y;
    for (size_t i = from; i < cx.out->size(); ++i) {
        for (GsVtx& v : (*cx.out)[i].verts) {
            const double dx = v.x - px, dy = v.y - py;
            v.x = static_cast<int32_t>(std::lround(px + dx * c - dy * s));
            v.y = static_cast<int32_t>(std::lround(py + dx * s + dy * c));
        }
    }
}

void NewsArt::race(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const News& n) const {
    const bool cup = n.kind == 2;
    const uint32_t data = toc_of(0x62);
    const uint32_t pic = cup ? static_cast<uint32_t>(n.slot) : advance_picture(n.slot);
    const auto draw = [&](uint32_t instance) { kit.walk(cx, toc_of(instance), -1, 0.0, 0.0, 1.0, 1.0, 1.0, true); };
    if (tables_ == nullptr || (n.kind != 1 && n.kind != 2)) return;
    const uint8_t* rec = tables_->rival(n.kind, static_cast<size_t>(n.slot));
    const int item = static_cast<int16_t>(rec[0x50] | (rec[0x51] << 8)), item_type = rec[0x52];
    const int32_t money = rec[0x38] | (rec[0x39] << 8) | (rec[0x3A] << 16) | (rec[0x3B] << 24);

    // By depth: plate, photo, its frame and the lines, badge, title.
    const uint32_t plate = cup ? 0x61 : 0x65, photo = cup ? 0x68 : 0x69, badge = cup ? 0x63 : 0x66;
    cx.layer_filter = home::HomeArt::Ctx::LayerFilter::kOnly15;
    draw(plate);
    cx.layer_filter = home::HomeArt::Ctx::LayerFilter::kAll;
    cx.frame_ov[{toc_of(photo), 0u}] = pic;
    draw(photo);
    cx.layer_filter = home::HomeArt::Ctx::LayerFilter::kSkip15;
    draw(plate);
    cx.layer_filter = home::HomeArt::Ctx::LayerFilter::kAll;
    if (cup) cx.frame_ov[{data, kPartsMark}] = item_type == 3 ? 1u : 2u;
    draw(0x62);
    const auto put = [&](uint32_t part, const InfoText::Glyphs& g) {
        double x = 0.0, y = 0.0;
        if (dayshop::DayShopArt::origin(kit, data, part, -1, x, y))
            InfoText::put(kit, cx, data, part, x, y, g, InfoText::font_of(kit, data, part));
    };
    const uint32_t slot = static_cast<uint32_t>(n.slot);
    put(0, InfoText::message(kit, (cup ? 0x27Cu : 0x286u) + slot));
    put(1, InfoText::message(kit, (cup ? 0xF0Du : 0xEEFu) + slot));
    put(2, InfoText::message(kit, kMsgCourseTitle, {}, 1));
    put(3, InfoText::message(kit, garage::RivalTable::course_name_message(rec[0x14]) + kLatinNames));
    put(4, InfoText::money(kit, money, 0, 4));
    const game::PartList* parts = parts_ok_ ? &parts_ : nullptr;
    put(5, garage::CategoryArt::item_name(kit, parts, item_type == 1 ? 1 : 0, item));
    InfoText::Glyphs second = garage::CategoryArt::item_name(kit, parts, item_type == 1 ? 0 : item_type, item);
    if (item_type == 2 && parts != nullptr)   // maker and level of a part in blue
        for (size_t i = garage::CarPagesArt::part_label(kit, *parts, parts->part(item)).size(); i < second.size(); ++i)
            second[i] = (second[i] & 0xFFFFu) | static_cast<uint32_t>(kTypeBank) << 16;
    put(6, second);
    cx.frame_ov[{toc_of(badge), 0u}] = pic;
    draw(badge);
    if (cup) cx.frame_ov[{toc_of(0x64), 0u}] = pic;   // ADVANCE has one title for all races
    draw(cup ? 0x64 : 0x67);
}

void NewsArt::draw(const home::HomeArt& kit, GsBatch& gs, const GpuTexture& fb, int64_t L, const News& n) {
    if (L < n.from) return;
    std::vector<GsDraw> list;
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.first = n.from;
    cx.night = false;
    cx.n8 = kit.eight_icons();
    cx.ip = kit.icons_pkg_;
    cx.show = true;
    cx.fb = &fb;
    cx.out = &list;
    kit.overrides(cx);

    if (n.type == 6) {
        const uint32_t backdrop = toc_of(n.kind == 7 ? 0x59 : n.kind == 2 ? 0x5A : 0x58);
        const auto under = [&](const GpuTexture& target) {
            std::vector<GsDraw> d;
            home::HomeArt::Ctx b = cx;
            b.fb = &target;
            b.out = &d;
            kit.walk(b, backdrop, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
            for (const GsDraw& e : d) emit_draw(e, gs);
        };
        if (car_ok_) {
            g3d_.emit(gs, modelxf::turntable_yaw_deg(static_cast<int>(L - n.from + 1)), garage::kStageAll, [&]() { under(g3d_.target()); });
            const float W = static_cast<float>(Renderer::kTargetW), H = static_cast<float>(Renderer::kTargetH);
            const float cf = field_phase_odd() ? 192.0f : 64.0f;   // 64 composite, +128 odd-field phase
            const auto vtx = [&](float x, float y) { return GsVertex{x * W, y * H, x, y, 128, 128, 128, 128, cf}; };
            const GsVertex c1[3] = {vtx(0, 0), vtx(1, 0), vtx(0, 1)}, c2[3] = {vtx(1, 0), vtx(0, 1), vtx(1, 1)};
            gs.add_triangle(fb, &g3d_.target(), GsBlend::kNormal, c1);
            gs.add_triangle(fb, &g3d_.target(), GsBlend::kNormal, c2);
        } else {
            under(fb);
        }
        used_car(kit, cx, n);
    } else {
        race(kit, cx, n);
    }

    kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    kit.help_panel(cx, home::HomeArt::HelpBar::kClosed);
    cx.ov[{kTocHelp, 0u}][kPropBank] = 1.0;   // only OK is lit
    cx.ov[{kTocHelp, 2u}][kPropBank] = 1.0;
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    kit.cp_text(cx);
    const int64_t c = L - n.from + 1;
    constexpr int64_t kIn = 20;
    if (c < kIn - 1) kit.emit_black(cx, static_cast<int>(128.0 * static_cast<double>(kIn - c) / static_cast<double>(kIn)));
    if (n.leave_at >= 0 && L > n.leave_at) kit.emit_black(cx, modesel::sub_fade_alpha(L - n.leave_at));
    for (const GsDraw& d : list) emit_draw(d, gs);
}

}  // namespace homenews
