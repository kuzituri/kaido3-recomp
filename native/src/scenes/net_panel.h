#pragma once
// The window of the network play over the mode select (native/docs/netplay.md): host or guest, the connection codes, the state of the connection,
// leaving it. Not part of the original game; it writes with the fonts of the game. Also the picture of the VS icon while two PCs are connected.
#include <cstdint>
#include <string>
#include <vector>

#include "input/pad_state.h"
#include "net/versus_link.h"
#include "render/gs_batch.h"
#include "scenes/home_art.h"

namespace versus {

class NetPanel {
public:
    void init(net::VersusLink* link, const home::HomeArt* kit) { link_ = link, kit_ = kit; }
    bool shown() const { return shown_; }
    void open();
    void tick(const PadFrame& in);      // while it is shown
    void watch();                       // in every tick of the mode select: a new or a lost connection
    // Onto the output frame. hint: the line under the icons of the mode select.
    void draw(GsBatch& gs, const GpuTexture& out, bool hint) const;
    void draw_wait(GsBatch& gs, const GpuTexture& out, bool can_cancel) const;   // the own car is chosen, the other player is not ready
    void draw_stand(GsBatch& gs, const GpuTexture& out) const;                   // the race waits for the other player

    static constexpr int kIconSize = 128;
    static std::vector<uint8_t> icon();   // RGBA8, kIconSize squared, drawn over the plate of the icons

private:
    enum class Page { kMenu, kHost, kGuest, kConnected };
    enum class Item { kBeHost, kRead, kCopy, kStop, kLeave, kClose };
    Page page() const;
    std::vector<Item> items() const;
    void ok(Item item);

    net::VersusLink* link_ = nullptr;
    const home::HomeArt* kit_ = nullptr;
    bool shown_ = false, was_connected_ = false, was_lost_ = false;
    Page page_ = Page::kMenu;
    int cursor_ = 0, age_ = 0, blink_ = 0;
    std::string note_;
};

}  // namespace versus
