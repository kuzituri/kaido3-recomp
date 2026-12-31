#pragma once
// HOME screen (screen 0x0D): assets, motion-bank overrides, object-tree walk and text placement of one reference label.
// Port of native/tools/home_scene.py (HomeScene: overrides, items, _sprite / _texts_* / _cp_text / overlay). The
// progressive emitters are the same as the select screen's (mode_select_art.cpp, compose_modesel 'prog' Geom).
// Spec and traced facts: native/docs/scenes/home.md (sections 4, 8 and 9); the C++ port: home_cpp_port.md.
//
// Game data is read at runtime from the TOC: packages 19329, 19673 or 19328 (by icon variant), 19304, 19301, 19241;
// motion bank 19297; glyph widths 19073; messages 19074 / 19075; fonts 19072 (Latin atlas), 19068 / 19069 (glyph
// fonts), 19067 (narrow car-panel font). Nothing is embedded; the save values come from saveio::SaveData.
#include <climits>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "formats/save_data.h"
#include "game/car_tuning.h"
#include "scenes/home_state.h"
#include "scenes/load_waits.h"
#include "scenes/mode_select_art.h"
#include "ui/gs_draw.h"
#include "ui/ui_resource.h"
#include "vfs/file_source.h"

class Renderer;

namespace garage {
class GarageArt;  // reuses the HOME kit (walker, emitters, text helpers) for the GARAGE 2D art
class TuneUpArt;  // and for the TUNE UP 2D art (tune_up_art.h)
class TestRunArt; // and for the TEST RUN 2D art (test_run_art.h)
class ParkingArt;
class BattleNoticeArt; class CategoryArt; // and for the pages after a won race
class PracticeArt;// and for PRACTICE (0x1A) 2D art
class CarSelectArt; // and for PLAYER'S CAR (car_select_art.h)
class InfoArt;      // and for the information screens (info_screens.h)
class InfoText;
class CarPagesArt;  // and for the pages of PLAYER'S CAR (car_pages_art.h)
}

namespace race {
class RaceHud;
class BattleHud;
}

namespace versus {
class VersusScene;
class VersusRace;
}
namespace record {
class RecordArt;
}
namespace tour {
class TourArt;
class EndingArt;
}
namespace theater {
class TheaterArt;
class ReplayTheaterArt;
}

namespace option {
class OptionArt;
}

namespace setting {
class SettingArt;
}

namespace romset {
class RomArt;
}

namespace partslib {
class PartsArt;
}

namespace partsshop {
class PartsShopArt;
}

namespace dressup {
class DressUpArt;
}
namespace bodycolor {
class BodyColorArt;
}
namespace stickertune {
class StickerTuneArt;
}

namespace doll {
class DollArt;
}

namespace shop {
class ShopArt;
}

namespace dayshop {
class DayShopArt;
class UsedDealerArt;
class TuningDealerArt;
}

namespace plateedit {
class PlateArt;
}

namespace dayres {
class DayResultArt;
}

namespace homenews {
class NewsArt;
}

namespace evpopup {
struct EventPopup;
struct SeqLens;
class EventPopupArt;
}

namespace nameentry {
class NameEntryArt;
}

namespace tieup {
class TieUpArt;
}

namespace home {

// Timing (home.md 8.6 / 8.7): the first HOME draw label is the label of the CONTINUE press + 55 (both captures).
inline int64_t first_delay_from_select() { return load_waits::frames(55, 41); }   // the fade takes 40
constexpr int kFadeLen = 20;             // fade-in overlay A = int(128 (20 - c) / 20), c = L - first + 1 (c = 1..18)
constexpr int kTextShowC = 60;           // texts / car panel appear from the sequence counter c = 60
constexpr int kBlinkStartC = 61;         // highlight blink starts at c = 61 (first + 1 + 61 label)
constexpr int kInputUnlockC = 61;        // P[0] = 1 at c = 61 (home.md 8.6): pad read from c = 61 on

class HomeArt {
    friend class garage::GarageArt;  // GARAGE art (garage_art.h) uses the same walker and text helpers
    friend class garage::TuneUpArt;  // TUNE UP art (tune_up_art.h) too
    friend class garage::TestRunArt; // TEST RUN art (test_run_art.h) too
    friend class garage::ParkingArt;
    friend class garage::BattleNoticeArt; // the pages after a won race (battle_notice.h) too
    friend class garage::CategoryArt;
    friend class garage::PracticeArt;// PRACTICE art (practice.h) too
    friend class garage::CarSelectArt;
    friend class garage::InfoArt;
    friend class garage::CarPagesArt;
    friend class garage::InfoText;
    friend class race::RaceHud;      // race HUD (race_hud.h) too
    friend class race::BattleHud;    // battle HUD (battle_hud.h) too
    friend class record::RecordArt;
    friend class versus::VersusScene;
    friend class versus::VersusRace;
    friend class tour::TourArt;
    friend class tour::EndingArt;
    friend class theater::TheaterArt;
    friend class theater::ReplayTheaterArt;
    friend class option::OptionArt;
    friend class setting::SettingArt;
    friend class romset::RomArt;
    friend class partslib::PartsArt;
    friend class partsshop::PartsShopArt;
    friend class dressup::DressUpArt;
    friend class bodycolor::BodyColorArt;
    friend class stickertune::StickerTuneArt;
    friend class doll::DollArt;
    friend class shop::ShopArt;
    friend class dayshop::DayShopArt;
    friend class dayshop::UsedDealerArt;
    friend class dayshop::TuningDealerArt;
    friend class plateedit::PlateArt;
    friend class dayres::DayResultArt;
    friend class evpopup::EventPopupArt;
    friend class homenews::NewsArt;
    friend class nameentry::NameEntryArt;
    friend class tieup::TieUpArt;
public:
    // Loads all packages and fonts. The icon variant (19673 or 19328) and the save values come from `save`.
    bool load(Renderer& r, const IFileSource& game, std::shared_ptr<const saveio::SaveData> save, std::string& err);
    void unload(Renderer& r);

    // GS draws of reference label L for the progressive candidate, `st` = HomeTimeline state of L (cursor, art,
    // blink, OK-fade). Fade-in and OK-fade overlays included. Labels below `first` and labels after the OK-fade
    // (k > 40) draw nothing (the caller shows black).
    void label_draws(int64_t L, int64_t first, const HomeState& st, const GpuTexture& fb, std::vector<GsDraw>& out,
                     const EndGamePopup* popup = nullptr, const evpopup::EventPopup* ev = nullptr,
                     const evpopup::SeqLens* ev_lens = nullptr) const;

    void refresh_variant();
    bool eight_icons() const { return save().eight_icons(); }
    const saveio::SaveData& save() const {
        static const saveio::SaveData kZero = saveio::SaveData::zeroed();
        return save_ ? *save_ : kZero;
    }
    void cars_changed() { cars_.clear(); }   // drop cached car data after the owned cars are reordered

private:
    // Draw context of one label: the timeline values, the overrides of the object properties and the output list.
    struct Ctx {
        int64_t L = 0;
        int64_t first = 0;
        HomeState st;
        int cursor = 0;
        uint32_t ip = 0;                       // icon package (TOC id of the row)
        bool n8 = true;
        bool night = true;                     // taken from the save at draw time
        int header_night = -1;                 // the time of day of the common header; -1: that of the save
        bool show = false;                     // texts and car panel: c >= 60
        uint32_t car_pkid = 19304;             // car panel package of the stats texts (19304 HOME, 19305 GARAGE)
        int32_t cp_add = 0;      // added to the money of the save for the header
        int car_index = INT_MIN;               // owned car of the stats block, INT_MIN = the current one
        std::map<std::pair<uint32_t, uint32_t>, std::map<int, double>> ov;
        std::map<std::pair<uint32_t, uint32_t>, uint32_t> frame_ov;
        std::map<std::pair<uint32_t, uint32_t>, uint32_t> colour_ov;   // 0xBBGGRR
        std::map<std::pair<uint32_t, uint32_t>, uint32_t> shape_rgb_ov; // 0xRRGGBB for all vertices of a shape
        std::map<std::pair<uint32_t, uint32_t>, std::map<int, double>> shape_vtx_ov; // vertex coords: 0x1C+i (x), 0x2C+i (y)
        const GpuTexture* fb = nullptr;
        std::vector<GsDraw>* out = nullptr;
        enum class LayerFilter : uint8_t { kAll, kOnly15, kSkip15 };
        LayerFilter layer_filter = LayerFilter::kAll;
    };
    const UiPackage& pkg(uint32_t toc_id) const;
    double node_default(uint32_t pkid, uint32_t p, int prop) const;
    void play_seq(Ctx& cx, uint32_t pkid, int seq_id, int64_t cc, bool loop, bool tangents = false) const;   // tangents: the exact curve of the original
    void overrides(Ctx& cx) const;
    void walk(Ctx& cx, uint32_t pkid, int gid, double gx, double gy, double gsx, double gsy, double galpha, bool shapes) const;
    bool frame_of(uint32_t pkid, uint32_t p, uint32_t sp_id, const HomeState& st, uint32_t& fidx) const;
    void emit_sprite(Ctx& cx, uint32_t pkid, uint32_t p, const UiSprite& sp, const std::map<int, double>& P, double x,
                     double y, double sx, double sy, double alpha, double gx, double gy, double gsx, double gsy) const;
    void emit_shape(Ctx& cx, uint32_t pkid, uint32_t p, size_t off, double alpha, double nx, double ny, double rot_deg, double sx, double sy,
                    double gx, double gy, double gsx, double gsy) const;
    void emit_quad(Ctx& cx, bool field_stage, const GpuTexture* tex, double x0, double y0, double x1, double y1,
                   const double uv[4], const int rgba[4]) const;
    void emit_glyph(Ctx& cx, const GpuTexture* tex, double pen, double y_top, int a128) const;
    void emit_black(Ctx& cx, int a128) const;
    enum class HelpBar { kOpen, kClosed, kTwoShadows };   // closed: no room for the text line
    void help_panel(Ctx& cx, HelpBar bar = HelpBar::kOpen) const;

    // text helpers: a box (text helper object) of package pkid, placed and aligned as the reference
    struct Box {
        int x = 0, y = 0, w = 0, h = 0;
        uint32_t kind = 0;
    };
    Box box(uint32_t pkid, uint32_t p) const;
    void line(Ctx& cx, const std::vector<uint32_t>& codes, const std::vector<int>& advs, const Box& b, int cw, int ch,
              int ydy, int bank_kind /*0 glyph19069 1 glyph19068 2 atlas 3 small*/, int bank, int tint = -1) const;
    std::vector<uint32_t> msg(uint32_t mid) const;
    std::vector<uint16_t> raw_msg(uint32_t mid) const;   // with its control codes and the end code
    int adv(uint32_t code) const;
    int glyph_adv(uint32_t code, bool big) const;   // glyph fonts 19069 (16 px) and 19068 (22 px)
    void texts_19329(Ctx& cx) const;
    void texts_icons(Ctx& cx) const;
    void car_block(Ctx& cx, const game::CarStats* override_stats = nullptr, bool marks = true) const;   // the stats block: badges, names and numbers
    void car_block_of(Ctx& cx, uint32_t car_id, const uint8_t* record) const;  // FUN_00222AF0 for an explicit car record
    void car_block_draw(Ctx& cx, uint32_t car_id, const game::CarStats& s, const game::CarStats* base, bool marks) const;
    struct CarInfo {
        uint32_t car_id = 0;
        game::CarStats stats;
        std::vector<uint8_t> record;   // the car record these numbers were made from
    };
    const CarInfo& car(int index) const;   // index as in SaveData::current_index()
    void small_row(Ctx& cx, uint32_t part, const std::vector<uint32_t>& codes, int bank) const;
    void help_text(Ctx& cx) const;
    void cp_text(Ctx& cx) const;

    const GpuTexture* picture_texture(uint32_t pkid, uint32_t pic, int bank) const;
    const GpuTexture* cell_texture(int font, uint32_t code, int bank, int tint = -1) const;  // tint 0xRRGGBB: atlas font only

    std::shared_ptr<const saveio::SaveData> save_;
    bool n8_ = true;
    uint32_t icons_pkg_ = 19673;
    std::map<uint32_t, UiPackage> pk_;      // by TOC id: 19329, icons, 19304, 19301, 19241
    std::map<int, modesel::MotionSeq> seqs_;
    std::vector<uint16_t> widths_;
    UiMessages msgs_, msgs0_;               // 19075 (ids >= 709) and 19074 (ids < 709)
    std::vector<uint8_t> atlas_idx_;        // 19072 Latin atlas: 512x128 PSMT4 indices
    int atlas_w_ = 0, atlas_h_ = 0;
    std::vector<uint8_t> atlas_clut_;       // 16 colours x 7 banks (64 bytes each)
    std::vector<uint8_t> f68_, f69_, small_;// raw TOC data of the glyph fonts and of the narrow font
    std::vector<uint8_t> small_idx_;        // 19067: 256x192 PSMT4 indices
    int small_w_ = 0, small_h_ = 0;
    std::vector<uint8_t> small_clut_;       // 6 banks x 64 bytes

    Renderer* r_ = nullptr;
    const IFileSource* game_ = nullptr;
    mutable std::map<int, CarInfo> cars_;
    mutable std::map<std::tuple<uint32_t, uint32_t, int>, GpuTexture> pic_tex_;
    mutable std::map<std::tuple<int, uint32_t, int, int>, GpuTexture> cell_tex_;
};

}  // namespace home
