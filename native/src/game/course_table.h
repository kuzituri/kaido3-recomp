#pragma once
// Course table of the executable (0x3B0A90, 16 bytes per entry: {package group, course resources, checkpoint lists, scene record}).
// Spec: native/docs/scenes/race_courses.md. Everything is read from the ELF and BUILD.DAT at run time.
#include <array>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "formats/car_db.h"
#include "vfs/file_source.h"

namespace game {

constexpr int kCourseOval = 7;       // TEST COURSE (kind 0x13)
constexpr int kCourseGymkhana = 8;   // kind 0x14
constexpr int kCourseLimit = 21;

// What the race descriptor holds: course id (race+4), direction (race+5), weather (race+6), night (race+7).
struct CourseSelect {
    int course = kCourseOval;
    int dir = 0;       // 0 downhill / clockwise, 1 hillclimb / anticlockwise
    int weather = 0;   // 0 fine, 1 rain, 2 snow, 3 fog, 4 heavy rain, 5 blizzard
    int night = 0;
    int start_entry = -1, goal_entry = -1;   // race+8 / +0xA: entries of the checkpoint lists; -1 = the whole course
    uint32_t ca_open = 0;   // race+0xC: CA areas of this night (bits 1..7); loose ground lies on the road there
};

// FUN_00229FE0: the kind of a course id. 1..0xA long courses, 0xB..0x12 short courses, 0x13 test course, 0x14 gymkhana.
inline bool course_has_variants(int course) { return course < 13 && course != kCourseOval && course != kCourseGymkhana; }

struct CourseClass {      // sections that share one texture-rule package
    uint32_t types = 0;
    uint32_t first = 0, last = 0;
};

struct CourseInfo {
    CourseSelect sel;
    int index = 0;                 // table index
    uint32_t road = 0;             // road mesh and wall edges
    uint32_t line = 0;             // course line
    uint32_t textures = 0;         // pictures, sky, hills
    uint32_t sun_picture = 0;
    uint32_t scene_record = 0;     // address of the scene record (sun, fog)
    std::vector<CourseClass> classes;
    int start_section = 0, start_point = 0;   // start slot on the course line
    int goal_section = 0, goal_point = 0;     // entry of the GOAL gate
    std::vector<std::array<int, 2>> splits;   // the entries between start and goal of a long course: {section, point}
    std::vector<uint32_t> gates;              // models of the START and the GOAL gate (none on the test course)
    std::vector<std::array<int, 4>> caps;     // CA ATTACK: {section, point} of the first and of the last road piece of each cap
    uint32_t hides = 0;                       // walls and hills that hide sections behind them
    uint32_t banner_places = 0, banner_models = 0, banner_pictures = 0;   // banners over the road (0 = none)
};

// FUN_0022A0C0: course id of an entry of the TEST RUN lists (0..10 LONG COURSE, 11..18 SHORT COURSE).
inline int course_of_list(int i) {
    static constexpr int kIds[19] = {1, 9, 0, 4, 10, 3, 12, 2, 6, 5, 11, 20, 13, 14, 15, 16, 18, 19, 17};
    return kIds[std::clamp(i, 0, 18)];
}

// FUN_0022A200: weather (race+6) of a weather icon (fine, fog, rain, storm); courses 5 and 6 have snow in place of rain.
inline int course_weather(int course, int icon) {
    const bool snow = course == 5 || course == 6;
    return icon == 1 ? 3 : icon == 2 ? (snow ? 2 : 1) : icon == 3 ? (snow ? 5 : 4) : 0;
}

// FUN_0034ED00: the same for the icons of the GYMKHANA (fine, fog, rain, snow, storm, blizzard).
inline int gymkhana_weather(int icon) {
    static constexpr int kWeather[6] = {0, 3, 1, 2, 4, 5};
    return kWeather[std::clamp(icon, 0, 5)];
}

// FUN_0022A3D0.
inline int course_index(const CourseSelect& s) {
    if (s.course == kCourseOval || s.course == kCourseGymkhana) return s.course * 8 + s.weather;
    if (!course_has_variants(s.course)) return s.course * 8;
    static constexpr int kWeather[6] = {0, 1, 1, 2, 3, 3};
    return s.course * 8 + 4 * (s.night ? 1 : 0) + kWeather[std::clamp(s.weather, 0, 5)];
}

inline bool load_course_info(const IFileSource& game, const CourseSelect& sel, CourseInfo& out, std::string& err) {
    out = CourseInfo{};
    out.sel = sel;
    if (sel.course < 0 || sel.course >= kCourseLimit) {
        err = "course table: bad course id " + std::to_string(sel.course);
        return false;
    }
    const auto word = [&](uint32_t va, uint32_t& v) {
        uint8_t b[4];
        if (!cardb::elf_read(game, va, b, 4, err)) return false;
        v = static_cast<uint32_t>(b[0]) | static_cast<uint32_t>(b[1]) << 8 | static_cast<uint32_t>(b[2]) << 16 | static_cast<uint32_t>(b[3]) << 24;
        return true;
    };
    out.index = course_index(sel);
    const uint32_t entry = 0x3B0A90u + 16u * static_cast<uint32_t>(out.index);
    uint32_t base = 0, res = 0, lists = 0, n = 0;
    if (!word(entry, base) || !word(base + 4, out.hides) || !word(entry + 4, res) || !word(entry + 8, lists) || !word(entry + 12, out.scene_record)) return false;
    if (!word(res, out.road) || !word(res + 4, out.line) || !word(res + 0x0C, out.sun_picture) || !word(res + 0x10, out.textures) ||
        !word(res + 0x2C, n))
        return false;
    if (n == 0 || n > 8) {
        err = "course table: unexpected record of course " + std::to_string(sel.course);
        return false;
    }
    for (uint32_t i = 0; i < n; ++i) {
        CourseClass c;
        const uint32_t p = res + 0x30 + 0x24 * i;
        if (!word(p, c.types) || !word(p + 4, c.first) || !word(p + 8, c.last)) return false;
        out.classes.push_back(c);
    }
    // Start (FUN_0034D250, FUN_001B5300): checkpoint list (1 - dir) * 2, entry 9 (long), 1 (short, test) or 0 for the other direction; the
    // car stands three points before the line. It drives against the order of the points in direction 0.
    uint32_t list = 0, sec = 0, pt = 0;
    const uint32_t which = sel.start_entry >= 0 ? static_cast<uint32_t>(std::min(sel.start_entry, 9))
                                                : sel.dir ? 0u : (course_has_variants(sel.course) ? 9u : 1u);
    if (!word(lists + (sel.dir ? 0u : 16u) + 4u, list) || !word(list + 16u * which, sec) || !word(list + 16u * which + 4u, pt)) return false;
    out.start_section = static_cast<int>(sec);
    out.start_point = static_cast<int>(pt) + (sel.dir ? -3 : 3);
    // Development: KAIDO_DEV_START="section,point" puts the car elsewhere on the line (like a changed checkpoint entry in the game).
    if (const char* e = std::getenv("KAIDO_DEV_START")) {
        int s = 0, p = 0;
        if (std::sscanf(e, "%d,%d", &s, &p) == 2) {
            out.start_section = s;
            out.start_point = p + (sel.dir ? -3 : 3);
        }
    }
    // Entry = {section, point, number, model}. The START gate is the one of the start entry, the GOAL gate comes from the next list, at
    // its other end.
    const uint32_t last = course_has_variants(sel.course) ? 9u : 1u;
    const uint32_t goal_at = sel.goal_entry >= 0 ? static_cast<uint32_t>(std::min(sel.goal_entry, 9)) : sel.dir ? last : 0u;
    uint32_t start_gate = 0, goal_gate = 0, goals = 0;
    if (!word(list + 16u * which + 12u, start_gate) || !word(lists + (sel.dir ? 0u : 16u) + 12u, goals) ||
        !word(goals + 16u * goal_at + 12u, goal_gate) || !word(goals + 16u * goal_at, sec) || !word(goals + 16u * goal_at + 4u, pt))
        return false;
    out.goal_section = static_cast<int>(sec);
    out.goal_point = static_cast<int>(pt);
    for (uint32_t i = 1; last == 9u && sel.start_entry < 0 && sel.goal_entry < 0 && i < last; ++i) {   // FUN_001B7F80
        const uint32_t at = goals + 16u * (sel.dir ? i : last - i);
        if (!word(at, sec) || !word(at + 4u, pt)) return false;
        out.splits.push_back({static_cast<int>(sec), static_cast<int>(pt)});
    }
    uint32_t caps = 0;
    if (!word(lists + 0x20u, n) || !word(lists + 0x24u, caps)) return false;
    for (uint32_t i = 0; i < std::min(n, 256u); ++i) {   // {number, section, point, section, point}
        std::array<int, 4> c{};
        for (uint32_t k = 0; k < 4; ++k) {
            uint32_t v = 0;
            if (!word(caps + 20u * i + 4u * (k + 1), v)) return false;
            c[k] = static_cast<int>(v);
        }
        out.caps.push_back(c);
    }
    for (uint32_t g : {start_gate, goal_gate})
        if (g != 0 && g != 0xFFFFFFFFu) out.gates.push_back(g);
    // Banners (FUN_0013A3D0): places by course, models by weather and night, pictures by race event (the first one without an event).
    uint32_t places = 0;
    if (!word(0x3B1510u + 4u * static_cast<uint32_t>(sel.course), places)) return false;
    if (places != 0 && places != 0xFFFFFFFFu) {
        const uint32_t look = static_cast<uint32_t>(std::clamp(sel.weather, 0, 5) + (sel.night ? 6 : 0));
        if (!word(0x3B1570u + 4u * look, out.banner_models) || !word(0x3B15A0u, out.banner_pictures)) return false;
        out.banner_places = places;
    }
    return true;
}

// Development: KAIDO_DEV_COURSE="course,dir,weather,night[,CA areas]" replaces the course of a race request.
inline void dev_course(CourseSelect& s) {
    const char* e = std::getenv("KAIDO_DEV_COURSE");
    if (e) std::sscanf(e, "%d,%d,%d,%d,%i", &s.course, &s.dir, &s.weather, &s.night, reinterpret_cast<int*>(&s.ca_open));
}

// Course line package: {u32 sections, 0, offset table, ...}; a section starts with its point count, the centre line is at
// +0x4C + 4 n, the two edges follow, 12 bytes per point (FUN_001923E0).
class CourseLine {
public:
    explicit CourseLine(const std::vector<uint8_t>& d) : d_(d) {}
    int sections() const { return static_cast<int>(u32(0)); }
    int count(int sec) const { return static_cast<int16_t>(u32(base(sec)) & 0xFFFF); }
    // edge: 0 centre, 1 right, 2 left of a car that drives against the order of the points. A point past the end of a section
    // is taken from the next one.
    bool point(int sec, int i, int edge, float out[3]) const {
        while (sec >= 0 && sec < sections() && i >= count(sec)) i -= count(sec++);
        while (sec > 0 && i < 0) i += count(--sec);
        if (sec < 0 || sec >= sections() || i < 0) return false;
        const size_t o = base(sec) + 0x4C + 4 * static_cast<size_t>(count(sec)) * (1 + 3 * edge) + 12 * static_cast<size_t>(i);
        if (o + 12 > d_.size()) return false;
        std::memcpy(out, d_.data() + o, 12);
        return true;
    }

private:
    uint32_t u32(size_t o) const {
        uint32_t v = 0;
        if (o + 4 <= d_.size()) std::memcpy(&v, d_.data() + o, 4);
        return v;
    }
    size_t base(int sec) const { return u32(u32(8) + 4 * static_cast<size_t>(sec)); }
    const std::vector<uint8_t>& d_;
};

}  // namespace game
