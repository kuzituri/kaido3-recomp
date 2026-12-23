#pragma once
// One film (a PSS stream) played from its first picture: pictures as textures, sound as 48 kHz stereo. The caller has the clock.
#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "formats/mpeg2_decoder.h"
#include "formats/pss.h"
#include "render/renderer.h"
#include "vfs/file_source.h"

class FilmClip {
public:
    static constexpr int kWidth = 640, kHeight = 448;

    bool open(const IFileSource& game, const std::string& path, std::string& err);
    void close(Renderer& r);   // releases the textures

    // Decodes up to picture `index`, or to the end of the film.
    bool decode_to(Renderer& r, int index, std::string& err);
    void release_before(Renderer& r, int index);
    const GpuTexture* picture(int index) const;   // nullptr = not there (yet, or any more)
    int decoded() const { return decoded_; }      // pictures so far
    bool ended() const { return video_eof_; }     // decoded() is the length of the film

    // Adds the next `frames` stereo frames to `out`; nothing after the end of the sound.
    bool add_sound(int16_t* out, size_t frames, std::string& err);
    bool silent() const { return audio_eof_ && pcm_.empty(); }
    uint64_t bytes_read() const { return demux_.bytes_read(); }

private:
    struct Picture {
        int index;
        GpuTexture tex;
    };
    bool take_pictures(Renderer& r, std::string& err);
    bool audio_feed(const std::vector<uint8_t>& payload, std::string& err);
    bool fill_pcm(size_t frames, std::string& err);

    PssDemuxer demux_;
    Mpeg2Decoder decoder_;
    std::deque<Picture> pictures_;
    int decoded_ = 0;
    bool video_eof_ = false;
    // Sound: SShd / SSbd header parsed from the payloads, then 1024-byte blocks [L 512][R 512].
    std::vector<uint8_t> hdr_;
    bool header_done_ = false;
    uint32_t body_left_ = 0;
    std::vector<uint8_t> block_;
    std::deque<int16_t> pcm_;
    bool audio_eof_ = false;
};
