#pragma once
// Sounds of the player's car: engine, turbo, road, tyres, wall hits, exhaust flame. One step per logic tick turns the state of
// the car into messages for the Synth, as the game's car sound objects do (native/docs/sound.md).
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "audio/sound_bank.h"
#include "audio/synth.h"
#include "formats/toc.h"
#include "game/car_physics.h"
#include "vfs/file_source.h"

namespace audio {

struct CarSoundSetup {
    uint32_t car_id = 0;
    int part_levels[3] = {};  // car record +0xB, +0xD, +0xF
    int weather = 0;          // 0..5
    bool outside_only = false;   // system save +0x21D70: the seat has the sounds of the other views
};

// Camera of this tick (world space).
struct Listener {
    float eye[3] = {};
    float target[3] = {};
    float up[3] = {0, 1, 0};
    bool seat = false;   // view from the driver's seat: the sounds have banks of their own
};

class CarSound {
public:
    // Reads the banks and the engine's curves. Does not touch a Synth.
    bool load(const IFileSource& game, const BuildToc& toc, const CarSoundSetup& setup, std::string& err);
    // Gives the banks to the synth's ports and starts from silence. The CarSound must outlive their use (detach).
    void attach(Synth& synth);
    void detach(Synth& synth);
    void step(Synth& synth, const game::CarPhysicsState& st, const game::CarSpec& spec, const Listener& cam);

private:
    static constexpr int kLayers = 6;
    struct Point { float x, y; };
    struct Layer {
        int key = 0;
        std::vector<Point> volume, bend;
    };
    struct LayerTable {
        int master = 0;
        std::vector<Layer> layers;
    };
    struct LayerPlayer {             // which layers sound
        std::array<int, kLayers> on{};
    };
    // Distance volume (0..127), pan (-64..63) and pitch shift (doppler) of the car as heard from the camera.
    struct Heard { int volume = 127, pan = 0, doppler = 0; };

    static bool read_table(const IFileSource& game, uint32_t va, LayerTable& out, std::string& err);
    void listen(const float pos[3], const Listener& cam);
    // Voice messages with the distance volume, the pan and (when asked) the doppler applied. The program is the message id.
    void start(Synth& s, int port, int ch, int prog, int key);
    void stop(Synth& s, int port, int ch, int prog, int key);
    void set(Synth& s, int port, int ch, int prog, int key, int velocity, int bend, bool doppler);
    void play_layers(Synth& s, const LayerTable& t, LayerPlayer& p, int port, int ch, int prog, float x, float gain, float scale, bool doppler);

    void engine(Synth& s, const game::CarPhysicsState& st, const game::CarSpec& spec);
    void turbo(Synth& s, const game::CarPhysicsState& st, const game::CarSpec& spec);
    void road(Synth& s, const game::CarPhysicsState& st);
    void bumps(Synth& s, const game::CarPhysicsState& st);
    void tyres(Synth& s, const game::CarPhysicsState& st);
    void hits(Synth& s, const game::CarPhysicsState& st);
    void blow_off(Synth& s, const game::CarPhysicsState& st, const game::CarSpec& spec);
    void flame(Synth& s, const game::CarPhysicsState& st);

    // Banks of the ports 1, 3, 5, 6, 7, and those of 2, 4, 9 for the view from the seat.
    SoundBank road_bank_, car_bank_, blow_bank_, dirt_bank_, engine_bank_;
    SoundBank road_seat_bank_, car_seat_bank_, engine_seat_bank_;
    bool seat_ = false;               // the cues of the seat are in use
    bool outside_only_ = false;
    void change_view(Synth& s, bool seat);
    LayerTable load_table_, base_table_, dirt_table_, dirt_seat_table_;
    std::vector<Point> road_curve_;   // speed (km/h) -> 0..100
    int road_bend_hi_ = 0, road_bend_lo_ = 0;
    float blow_off_level_ = 0.0f;     // car data base +0x3C8

    // State, reset by attach().
    struct State {
        Heard heard;
        bool have_cam = false;
        float prev_eye[3] = {}, prev_pos[3] = {};
        float throttle = 0.0f;
        bool first = true;
        LayerPlayer load, base, dirt;
        bool turbo_on = false;
        float boost_prev = 0.0f;
        int turbo_bend = 0, turbo_hold = 0;
        bool road_on = false;
        float dirt_smooth = 0.0f;
        int dirt_hold = 0;
        bool bump[2] = {};
        struct Skid { bool on = false; int frames = 0, off = 0, release = 0; };
        Skid skid[3];
        int skid_count = 0, skid_level = 0, skid_bend = 0;
        int hit_wait = 0, scrape_off = 0, air_frames = 0;
        bool scrape_on = false;
        int blow_hold = 0;
    } s_;
};

}  // namespace audio
