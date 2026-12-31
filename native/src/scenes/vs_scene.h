#pragma once
// VS BATTLE (screen 0x2F, native/docs/scenes/vs_battle.md): course, conditions, rules and the kind of car of each player. The cars themselves are
// chosen on the pages of RECORD CHALLENGE (GarageScene::start_record_cars), the race runs in GarageScene::start_versus.
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>

#include "render/gs_batch.h"
#include "render/renderer.h"
#include "scenes/course_preview.h"
#include "scenes/home_art.h"
#include "scenes/load_waits.h"
#include "scenes/record_course.h"
#include "scenes/scene.h"

namespace versus {

// The pages behind the course, as a function of the reference label L.
struct Rules {
    enum class Page { kMode, kAsk, kSource };   // states 2, 3, 4 (player 1) and 9 (player 2)
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel };
    enum class Goal { kNone, kCourse, kCars };
    enum Mode { kSpeed, kCa, kSp };
    static constexpr int64_t kFadeOut = 40, kFadeIn = 20;
    static constexpr int64_t kModeIn = 41, kSourceIn = 37, kOut = 17, kAskIn = 26, kAskOut = 24, kGap = 2;

    void open(int64_t from, Page at, int who);
    void update(int64_t L);
    Event tick(int64_t L, uint16_t edges);
    int64_t length_in() const { return page == Page::kAsk ? kAskIn : still ? 0 : page == Page::kMode ? kModeIn : kSourceIn + (player == 1 ? load_waits::frames(19) : 0); }
    bool steady(int64_t L) const { return out < 0 && leave < 0 && L > page_from + length_in(); }

    int64_t first = 0;
    Page page = Page::kMode, next = Page::kMode;
    int64_t page_from = 0, out = -1, blink = 0, leave = -1;
    bool still = false;      // the page was there under the question
    int mode = kSpeed, ask = 0, source = 0;
    int player = 0, next_player = 0;
    Goal goal = Goal::kNone;
    bool guest = false;      // CANCEL leaves VS BATTLE

private:
    void turn(int64_t L, Page to, int who);
};

template <class T>
struct Log {
    std::array<T, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const T& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const T& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

struct Choice {
    int course = 0, dir = 0, weather = 0, night = 0;
    int mode = Rules::kSpeed;
    bool collide = true;
};

class VersusScene : public Scene {
public:
    enum class Goal { kNone, kSelect, kCars };
    VersusScene(bool log_events, const IFileSource& game, home::HomeArt& kit) : log_(log_events), game_(&game), kit_(&kit) {}
    bool load(Renderer& r, std::string& err) override;
    void unload(Renderer& r) override;
    void tick() override;
    void draw(SpriteBatch& batch) override { (void)batch; }
    void draw_gs(GsBatch& gs, uint64_t frame);

    void set_clock(uint64_t t) { clock_ = t; }
    void start(int64_t first_label);                   // from the mode select or after a race
    void set_guest(bool on) { guest_ = on; }           // over the network: player 2 at this PC, chooses only a car, with the first pad
    void to_source(int64_t first_label, int player);   // CANCEL of a car, or the car of player 1 is chosen
    int player() const { return rules_.player; }
    int source() const { return rules_.source; }       // 0 NORMAL CAR, 1 the cars of the save
    Choice choice() const;
    Goal goal() const;
    int64_t exit_label() const;

private:
    void show(int64_t L, const Rules& v, std::vector<GsDraw>& out) const;

    bool log_;
    bool guest_ = false;
    const IFileSource* game_;
    home::HomeArt* kit_;
    Renderer* r_ = nullptr;
    record::Course course_;
    Log<record::Course> course_log_;
    Rules rules_;
    Log<Rules> rules_log_;
    int64_t course_from_ = -1, rules_from_ = -1;       // first labels of the two halves; the later one is on
    garage::CoursePreview preview_;
    uint64_t clock_ = 0;
    GpuTexture fb_, out_;
};

}  // namespace versus
