#pragma once
// Opening movie (MOV\MV0\00_OP.PSS), native/docs/scenes/opening_movie.md. Frame numbers are the global
// logic-tick numbers of the run (oracle vsync numbers): picture k is shown from frame 960 + 2k, the
// odd frames weave pictures k and k+1 (movie_ps.hlsl). Audio starts with picture 0 and is pushed in
// step with the 60 Hz tick (800 stereo frames per tick).
#include <chrono>
#include <cstdint>
#include <deque>
#include <string>
#include <utility>
#include <vector>

#include "formats/mpeg2_decoder.h"
#include "formats/pss.h"
#include "platform/audio_out.h"
#include "render/renderer.h"
#include "scenes/scene.h"
#include "vfs/file_source.h"

constexpr int kMovieFirstFrame = 960;  // picture 0; frames before it belong to the boot scene
constexpr int kMovieLastFrame = 7356;  // last frame with picture content
// 7357: half-brightness transition. The last picture (3198) on the even rows, black on the odd rows
// (oracle: 40.4 dB with the kernel; the raw picture gives 24 dB). Black from 7358.
constexpr int kMovieTransitionFrame = 7357;
constexpr int kMovieTransitionPicture = 3198;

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

private:
    struct Picture {
        int index;
        GpuTexture tex;
    };

    bool decode_to(int picture, std::string& err);
    bool take_pictures(std::string& err);
    bool push_audio(int frame, std::string& err);
    bool fill_pcm(size_t frames, std::string& err);
    bool audio_feed(const std::vector<uint8_t>& payload, std::string& err);
    const GpuTexture* find(int picture) const;
    void release_before(int picture);

    const IFileSource* game_;
    MovieOptions options_;
    Renderer* renderer_ = nullptr;
    PssDemuxer demux_;
    Mpeg2Decoder decoder_;
    AudioOut audio_;
    uint32_t ticks_ = 0;
    bool failed_ = false;

    // Video
    std::deque<Picture> pictures_;  // decoded pictures still needed (GPU textures)
    int decoded_ = 0;              // pictures decoded so far (index of the next one)
    bool video_eof_ = false;
    std::vector<uint8_t> rgba_;
    GpuTexture black_;  // all-black picture: the second picture of the transition frame

    // Audio: SShd/SSbd container parsed from the audio payloads, then 1024-byte blocks [L 512][R 512].
    std::vector<uint8_t> hdr_;
    bool header_done_ = false;
    uint32_t body_left_ = 0;
    std::vector<uint8_t> block_;
    std::deque<int16_t> pcm_;  // interleaved stereo samples not yet pushed
    bool audio_eof_ = false;

    // Statistics (--stats)
    uint64_t decode_ns_ = 0;
    uint64_t decode_max_ns_ = 0;
    uint64_t decode_calls_ = 0;
};
