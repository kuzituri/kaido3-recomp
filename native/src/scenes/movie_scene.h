#pragma once
// Attract sequence after the boot screens (native/docs/scenes/opening_movie.md and title.md): the opening movie
// (MOV\MV0\00_OP.PSS) and the title (MOV\MV0\01_TITLE.PSS), no input. One cycle of 8592 frames from frame 960:
//   o = (f - 960) mod 8592
//   o in [0, 6397]     00_OP, movie frame o (6397 = half-field transition: picture 3198 even rows, black odd rows)
//   o in [6398, 6613]  black
//   o in [6614, 8368]  01_TITLE, local t = o - 6614 (t = 1754, frame 9328, = half-field transition: picture 876
//                      on the odd rows, black on the even rows)
//   o in [8369, 8591]  black
// Frame numbers are the global logic-tick numbers (oracle vsync numbers). The field copy (movie_ps.hlsl) is applied
// to every frame: output row parity selects picture A (even rows) or B (odd rows). Each clip (one PSS stream played
// from its start) is opened 4 ticks before its first frame, so its audio is ready before the device needs it.
// Audio is one device timeline (800 stereo frames per tick, 1600-frame prime): the 00_OP clip's sample 0 is at
// device frame 0 (frame 960), the title's at (7574 - 960) * 800. The title audio is cut at its picture cut (9328).
#include <chrono>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "formats/mpeg2_decoder.h"
#include "formats/pss.h"
#include "platform/audio_out.h"
#include "render/renderer.h"
#include "scenes/scene.h"
#include "vfs/file_source.h"

struct MovieOptions {
    bool audio_device = true;  // open the SDL playback stream
    std::string audio_dump;    // WAV file of the frames pushed (empty = none)
};

class MovieScene : public Scene {
public:
    MovieScene(const IFileSource& game, MovieOptions options) : game_(&game), options_(std::move(options)) {}
    ~MovieScene() override;

    bool load(Renderer& r, std::string& err) override;
    void unload(Renderer& r) override;
    void tick() override;
    void draw(SpriteBatch& batch) override { (void)batch; }
    bool movie(MoviePass& out) const override;
    void report() const override;

    // Global frame of the last tick (tick N is frame N-1, as in BootScene).
    int current_frame() const { return static_cast<int>(ticks_) - 1; }

    static constexpr int kStartFrame = 960;  // global frame of 00_OP picture 0 (the first movie frame)

    // True when the movie of global frame f is the title (01_TITLE), false for 00_OP. In the black gaps the
    // clip that ended last is reported (00_OP before the title, the title before the next 00_OP).
    static bool is_title_frame(int f);

private:
    enum class Kind { kOpening, kTitle };

    struct Picture {
        int index;
        GpuTexture tex;
    };

    // One PSS stream played from its first frame (picture 0 at frame `start`).
    struct Clip {
        Kind kind = Kind::kOpening;
        int start = 0;            // global frame of local frame 0
        int last_local = 0;       // last local frame with picture content (video end)
        uint64_t audio_start = 0; // device frame of audio sample 0
        uint64_t audio_end = 0;   // device frame where the audio is cut (UINT64_MAX = natural end)
        PssDemuxer demux;
        Mpeg2Decoder decoder;
        std::deque<Picture> pictures;  // decoded pictures still needed (GPU textures)
        int decoded = 0;               // pictures decoded so far (index of the next one)
        bool video_eof = false;
        // Audio: SShd/SSbd container parsed from the payloads, then 1024-byte blocks [L 512][R 512].
        std::vector<uint8_t> hdr;
        bool header_done = false;
        uint32_t body_left = 0;
        std::vector<uint8_t> block;
        std::deque<int16_t> pcm;  // interleaved stereo samples not yet pushed
        bool audio_eof = false;
    };

    // Where frame f falls in the cycle.
    struct Slot {
        bool visible = false;
        Kind kind = Kind::kOpening;
        int start = 0;
        int local = 0;
    };

    static Slot slot_at(int f);
    static int clip_start(size_t n);  // n-th clip of the sequence: 00_OP, 01_TITLE, 00_OP, ...
    static uint64_t audio_device_start(int start);
    Clip* clip_for(int start) const;
    bool open_clip(size_t n, std::string& err);
    bool decode_to(Clip& c, int picture, std::string& err);
    bool take_pictures(Clip& c, std::string& err);
    bool audio_feed(Clip& c, const std::vector<uint8_t>& payload, std::string& err);
    bool fill_pcm(Clip& c, size_t frames, std::string& err);
    bool push_audio(int frame, std::string& err);
    void retire_clip(Clip& c);
    static const GpuTexture* find(const Clip& c, int picture);
    void release_before(Clip& c, int picture);

    const IFileSource* game_;
    MovieOptions options_;
    Renderer* renderer_ = nullptr;
    AudioOut audio_;
    uint32_t ticks_ = 0;
    bool failed_ = false;
    size_t next_clip_ = 0;  // index of the next clip to open
    std::vector<std::unique_ptr<Clip>> clips_;
    GpuTexture black_;  // all-black picture: the missing field of the half-field transitions

    // Statistics (--stats)
    uint64_t decode_ns_ = 0;
    uint64_t decode_max_ns_ = 0;
    uint64_t decode_calls_ = 0;
    uint64_t decoded_total_ = 0;
    uint64_t demux_bytes_ = 0;
};
