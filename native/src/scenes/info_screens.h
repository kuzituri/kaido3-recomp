#pragma once
// The information screens that open from the icon row of GARAGE with a black fade (info_screens.md): STATE PLAYER, PRIZE INFO, COURSE INFO, RIVAL INFO and SPONSOR INFO.
// All labels as in garage_state.h.
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

#include "render/renderer.h"
#include "scenes/info_text.h"
#include "scenes/course_info.h"
#include "scenes/garage_state.h"
#include "scenes/home_art.h"
#include "scenes/prize_info.h"
#include "scenes/rival_info.h"
#include "scenes/sponsor_info.h"
#include "ui/gs_draw.h"

namespace versus {
class VersusScene;
}
namespace record {
class RecordArt;
}

namespace garage {

// Black between the fade-out and the next screen, both ways (the original reads the packages from the disc).
inline int64_t info_open_delay(int item) { return load_waits::frames(item == kCourseInfoItem ? 33 : item == kPrizeInfoItem ? 18 : item == kRivalInfoItem ? 22 : item == kSponsorInfoItem ? 16 : 12, 1); }
inline int64_t info_close_delay() { return load_waits::frames(26, 1); }

constexpr uint32_t kInfoPackages[] = {19425, 19435, 19397, 19398, 19399, 19400, 19622, 19623, 19624, 19625, 19713, 19714, 19652,
                                      19401, 19402, 19403, 19404, 19488, 19449, 19451, 19512, 19314, 19694, 19699, 19700, 19701};

struct InfoView {
    int item = -1;          // the item of the GARAGE row, -1 = no such screen
    int64_t first = 0;      // first label of the screen
    int64_t leave = -1;     // label of the press that leaves it
    PrizeInfo prize;
    CourseInfo course;
    RivalInfo rival;
    SponsorInfo sponsor;
    // The picture is some labels behind the input: the states of the last labels.
    std::array<PrizeInfo, 16> log{};
    std::array<CourseInfo, 16> course_log{};
    std::array<RivalInfo, 16> rival_log{};
    std::array<SponsorInfo, 16> sponsor_log{};
    int64_t logged = -1;
    void keep(int64_t L) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) {
            const size_t i = static_cast<size_t>(l & 15);
            log[i] = prize;
            course_log[i] = course;
            rival_log[i] = rival;
            sponsor_log[i] = sponsor;
        }
        logged = L;
    }
    const PrizeInfo& prize_at(int64_t L) const { return logged < 0 ? prize : log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
    const CourseInfo& course_at(int64_t L) const { return logged < 0 ? course : course_log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
    const RivalInfo& rival_at(int64_t L) const { return logged < 0 ? rival : rival_log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
    const SponsorInfo& sponsor_at(int64_t L) const { return logged < 0 ? sponsor : sponsor_log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
    bool active() const { return item >= 0; }
    int64_t end() const { return leave < 0 ? -1 : leave + kCancelFade + (course.battle ? load_waits::frames(course.page == CourseInfo::Page::kGymkhana ? 33 : 65, 1) : info_close_delay()); }   // first label of GARAGE (of the parking area)
};

class InfoArt {
    friend class tour::TourArt;
    friend class record::RecordArt;
    friend class versus::VersusScene;
public:
    bool load(const IFileSource& game, std::string& err) { return table_.load(game, err) && rivals_.load(game, err) && sponsors_.load(game, err); }
    const RivalTable& rivals() const { return rivals_; }
    static int profile_lines(const home::HomeArt& kit, int id);
    // The whole screen: backdrop, contents, header, help bar and the fades.
    // Returns the number of draws that lie under the 3D model of the screen.
    size_t draw(const home::HomeArt& kit, int64_t L, const InfoView& v, const GpuTexture& fb, std::vector<GsDraw>& out,
                const GsDraw* film = nullptr) const;
    // COURSE INFO: the cover with the ring over the map while the original reads it.
    void course_cover(const home::HomeArt& kit, int64_t L, const CourseInfo& v, const GpuTexture& fb, std::vector<GsDraw>& out) const;

private:
    void player(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t c) const;
    size_t prize(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const PrizeInfo& v, bool leaving) const;
    size_t course(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const CourseInfo& v, const GsDraw* film) const;
    void battle_pages(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const RivalInfo& v, bool leaving) const;   // RIVAL BATTLE
    size_t rival(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const RivalInfo& v, bool leaving) const;
    void profile(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const RivalInfo& v, int64_t t) const;
    void sponsor(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const SponsorInfo& v, bool leaving) const;
    static void help_line(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t mid);   // panel at the bottom with its text
    static bool origin(const home::HomeArt& kit, uint32_t pkid, uint32_t part, int gid, double& x, double& y);
    static void centered_msg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid, const std::vector<TextArg>& args = {});
    static void popup_ok(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t from, int64_t out, uint32_t mid, const std::vector<TextArg>& args = {});
    static void popup_yes_no(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t from, int64_t out, int ask, int64_t blink_from, uint32_t mid,
                             const std::vector<TextArg>& args = {});
    static double kit_y(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, uint32_t part);   // y of a part, moved or not
    CourseTable table_;
    RivalTable rivals_;
    SponsorTable sponsors_;
    mutable game::CarStats stats_;   // of the rival whose profile was drawn last
    mutable int stats_id_ = -1;
};

constexpr int64_t kInfoInput = 32;   // the entry animation is over and the buttons work, from the first label

}  // namespace garage
