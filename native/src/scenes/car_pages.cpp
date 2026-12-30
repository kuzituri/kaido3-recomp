#include "scenes/car_pages.h"

#include <cstring>
#include <utility>

#include "formats/car_db.h"
#include "formats/car_setup.h"
#include "formats/toc.h"
#include "game/car_tuning.h"
#include "input/pad_state.h"

namespace garage {
namespace {

constexpr uint32_t kMakerRankVa = 0x3DDB00;   // place of each maker in the order of the makers
constexpr size_t kPaints = 0x1AF4;            // of a car DB record

uint32_t colour_of(const uint8_t* hsv) {
    uint8_t rgb[3];
    carsetup::hsv_rgb(static_cast<uint16_t>(hsv[0] | hsv[1] << 8), hsv[2], hsv[3], rgb);
    return rgb[0] | static_cast<uint32_t>(rgb[1]) << 8 | static_cast<uint32_t>(rgb[2]) << 16;
}

}  // namespace

bool CarCatalog::load(const IFileSource& game, std::string& err) {
    BuildToc toc;
    std::vector<uint8_t> db;
    if (!toc.load(game, err) || !toc.read_entry(game, cardb::kCarDbToc, db, err)) return false;
    cars_.clear();
    for (size_t at = 0; at + cardb::kCarDbRecBytes <= db.size(); at += cardb::kCarDbRecBytes) {
        Facts f;
        f.maker = db[at + 0x2F5];
        f.drive = db[at + 0x2F6];
        std::memcpy(f.paints.data(), &db[at + kPaints], f.paints.size());
        cars_.push_back(f);
    }
    uint8_t rank[32 * 4];
    if (!cardb::elf_read(game, kMakerRankVa, rank, sizeof rank, err)) return false;
    for (size_t i = 0; i < maker_rank_.size(); ++i) maker_rank_[i] = rank[4 * i];
    return parts_.load(game, err);
}

CarSheet CarCatalog::sheet(const saveio::SaveData& s, int index) const {
    CarSheet out;
    saveio::SaveData sv = s;
    sv.select_car(index);
    out.index = index;
    out.car = static_cast<uint16_t>(sv.car_model());
    if (out.car < cars_.size()) {
        out.maker = cars_[out.car].maker;
        out.drive = cars_[out.car].drive;
    }
    if (const uint8_t* r = sv.car_record()) std::memcpy(out.rec.data(), r, out.rec.size());
    out.engine_match = game::parts_match(out.rec.data(), false);
    out.turbo_match = game::parts_match(out.rec.data(), true);
    out.spares = parts_.spares(s, out.rec.data());
    return out;
}

CarSheet CarCatalog::sheet(const saveio::SaveData& s, const uint8_t* rec) const {
    CarSheet out;
    out.index = -1;
    if (rec != nullptr) {
        std::memcpy(out.rec.data(), rec, out.rec.size());
        out.car = static_cast<uint16_t>(out.rec[0x08] | (out.rec[0x09] << 8));
        if (out.car < cars_.size()) {
            out.maker = cars_[out.car].maker;
            out.drive = cars_[out.car].drive;
        }
    }
    out.engine_match = game::parts_match(out.rec.data(), false);
    out.turbo_match = game::parts_match(out.rec.data(), true);
    out.spares = parts_.spares(s, out.rec.data());
    return out;
}

OwnedCars CarCatalog::owned(const saveio::SaveData& s) const {
    OwnedCars out;
    saveio::SaveData sv = s;
    for (int i = 0; i < s.owned_cars(); ++i) {
        sv.select_car(i);
        const uint8_t* r = sv.car_record();
        OwnedCar c;
        c.car = static_cast<uint16_t>(sv.car_model());
        if (r != nullptr && c.car < cars_.size()) {
            const Facts& f = cars_[c.car];
            c.maker = f.maker;
            c.drive = f.drive;
            c.paint = sv.car_s16(0);
            for (size_t k = 0; k < 2; ++k) {
                const size_t row = 16 * static_cast<size_t>(c.paint < 0 ? 0 : c.paint) + 4 * k;
                if (c.paint == -2) c.colour[k] = colour_of(r + 4);
                else if (c.paint >= 0 && row + 4 <= f.paints.size()) c.colour[k] = colour_of(&f.paints[row]);
            }
            std::memcpy(&c.mileage, r + 0xCC, sizeof c.mileage);
            std::memcpy(&c.price, r + 0xD4, sizeof c.price);
        }
        out.push_back(c);
    }
    return out;
}

std::vector<int> CarCatalog::sorted(const OwnedCars& cars, int by) const {
    // true = b belongs before a.
    const auto swapped = [&](int ia, int ib) {
        const OwnedCar &a = cars[static_cast<size_t>(ia)], &b = cars[static_cast<size_t>(ib)];
        if (by <= k4wd) {
            const int want = by == k4wd ? 4 : by;
            if ((a.drive == want) != (b.drive == want)) return a.drive != want;
        }
        if (by == kRange && a.mileage != b.mileage) return a.mileage < b.mileage;
        if (by == kPrice && a.price != b.price) return a.price < b.price;
        const int ra = maker_rank_[static_cast<size_t>(a.maker & 31)], rb = maker_rank_[static_cast<size_t>(b.maker & 31)];
        if (ra != rb) return rb < ra;
        if (a.car != b.car) return b.car < a.car;
        return b.paint < a.paint;
    };
    std::vector<int> o(cars.size());
    const int n = static_cast<int>(o.size());
    for (int i = 0; i < n; ++i) o[static_cast<size_t>(i)] = i;
    int gap = 1;
    while (gap <= n) gap = gap * 3 + 1;
    for (gap /= 3; gap >= 1; gap /= 3) {
        for (int i = gap; i < n; ++i) {
            const int v = o[static_cast<size_t>(i)];
            int k = i - gap;
            for (; k >= 0 && swapped(o[static_cast<size_t>(k)], v); k -= gap) o[static_cast<size_t>(k + gap)] = o[static_cast<size_t>(k)];
            o[static_cast<size_t>(k + gap)] = v;
        }
    }
    return o;
}

void CarPages::open_list(int64_t from, std::shared_ptr<const OwnedCars> owned, int cur, int shown) {
    *this = CarPages{};
    first = page_from = fade_from = from;
    cars = std::move(owned);
    current = cur;
    list.cursor = std::max(shown, 0);
    list.open(static_cast<int>(cars->size()), kLines, from + kListIn);
}

void CarPages::open_sheet(int64_t from, std::shared_ptr<const CarSheet> of, int cur) {
    *this = CarPages{};
    first = page_from = fade_from = from;
    page = Page::kSpec;
    sheet = std::move(of);
    current = cur;
}

bool CarPages::update(int64_t L) {
    if (page_out < 0 || L < next_from()) return false;
    const int64_t at = next_from();
    if (sheet) {
        page = next;
        page_from = at;
        page_out = turned = -1;
        aside_in = aside_out;
        if (page == Page::kSpare) spare.open(static_cast<int>(sheet->spares.size()), kSpareLines, at + length_in());
        return false;
    }
    const bool faded = fading();
    page = Page::kList;
    page_from = at;
    page_out = -1;
    still = !faded;
    if (faded) {
        fade_from = at;
        list = ListView{};
    }
    list.open(static_cast<int>(cars->size()), kLines, at + length_in());
    return faded;
}

void CarPages::resorted(std::shared_ptr<const OwnedCars> owned, int cur) {
    cars = std::move(owned);
    current = cur;
}

CarPages::Event CarPages::tick(int64_t L, uint16_t edges) {
    if (!open_at(L)) return Event::kNone;
    if (sheet) return tick_sheet(L, edges);
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross), cancel = pressed(pad::kTriangle);
    const int step = pressed(pad::kDown) ? 1 : pressed(pad::kUp) ? -1 : 0;
    if (page == Page::kSort) {
        if (ok || cancel) {
            sorted = ok;
            page_out = L;
            return ok ? Event::kOk : Event::kCancel;
        }
        return step == 0 ? Event::kNone : sorts.step(step, L) ? Event::kMove : Event::kBlocked;
    }
    if (cancel || (ok && !cars->empty())) {
        close(L);
        return cancel ? Event::kLeave : Event::kChosen;
    }
    if (pressed(pad::kR1)) {   // the menu grows over the list, which stays
        page = Page::kSort;
        page_from = L;
        still = sorted = false;
        sorts = ListView{};
        sorts.open(CarCatalog::kSorts, CarCatalog::kSorts, L + kSortIn);
        return Event::kOk;
    }
    if (step != 0) return list.step(step, L) ? Event::kMove : Event::kBlocked;
    const int page_step = pressed(pad::kR2) ? 1 : pressed(pad::kL2) ? -1 : 0;
    if (page_step != 0) return list.page(page_step, L) ? Event::kMove : Event::kBlocked;
    return Event::kNone;
}

void CarPages::aside(int64_t L, Page to, int dir) {
    next = to;
    aside_out = dir;
    page_out = L;
}

CarPages::Event CarPages::tick_sheet(int64_t L, uint16_t edges) {
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    if (pressed(pad::kCross) || pressed(pad::kTriangle)) {
        close(L);
        return pressed(pad::kCross) ? Event::kChosen : Event::kLeave;
    }
    if (pressed(pad::kRight) || pressed(pad::kLeft)) {
        const bool right = pressed(pad::kRight);
        if (page == (right ? sheet->in_shop ? Page::kParts : Page::kSpare : Page::kSpec)) return Event::kBlocked;
        if (sheet->in_shop && right && sheet->rec[0xC4] != 0) return Event::kBlocked;
        const Page over = right ? Page::kSpare : Page::kSpec;
        aside(L, page == Page::kParts || sheet->no_parts() ? over : Page::kParts, right ? 1 : -1);
        return Event::kMove;
    }
    const int step = pressed(pad::kDown) ? 1 : pressed(pad::kUp) ? -1 : 0, page_step = pressed(pad::kR2) ? 1 : pressed(pad::kL2) ? -1 : 0;
    if (step == 0 && page_step == 0) return Event::kNone;
    if (page == Page::kParts) {
        const int to = part + (step != 0 ? step : page_step);
        if (to < 0 || to >= kPartPages) return Event::kBlocked;
        part_before = part;
        part = to;
        turned = L;
        return Event::kMove;
    }
    if (page != Page::kSpare || sheet->spares.empty()) return Event::kNone;
    return (step != 0 ? spare.step(step, L) : spare.page(page_step, L)) ? Event::kMove : Event::kBlocked;
}

}  // namespace garage
