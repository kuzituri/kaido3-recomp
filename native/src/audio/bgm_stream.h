#pragma once
// Music: headerless stereo ADPCM streams of BUILD.DAT, read in pieces while they play. See native/docs/sound.md.
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "audio/spu_voice.h"
#include "formats/toc.h"
#include "vfs/file_source.h"

namespace audio {

class BgmStream {
public:
    ~BgmStream();

    // Reads the song index. threaded: a worker reads ahead (live play); otherwise mix() reads what it needs itself, so that
    // the output does not depend on the disk's speed (fixed-step runs).
    bool open(const IFileSource& game, const BuildToc& toc, bool threaded, std::string& err);
    void close();

    void prepare(int song, bool loop);  // reads the start of a song ahead of its play(): a slow disk then does not delay it
    void play(int song, bool loop);  // from the start; replaces the song that plays
    void stop();                     // key-off: the short release of the game's voices, then silence
    bool playing() const;            // false once a song that does not loop has ended, or after stop()
    void set_paused(bool on) { paused_ = on; }   // silent, goes on where it stopped; play() and stop() end it
    void set_volume(uint16_t vol) { vol_ = vol; }  // volume register value, 0x3998 = full
    size_t songs() const { return songs_.size(); }

    // Adds `frames` interleaved stereo frames to `out`. Called from the audio thread or the main thread, never both.
    void mix(int32_t* out, size_t frames);

private:
    struct Song { uint32_t rate = 0, size = 0; uint64_t offset = 0; };  // offset: absolute in BUILD.DAT
    struct Pcm;      // decoder state and decoded samples of the song that plays (bgm_stream.cpp)

    bool fill(Pcm& p);   // reads and decodes the next chunk; false at the end of a song that does not loop, or on a read error
    void worker();

    const IFileSource* game_ = nullptr;
    std::vector<Song> songs_;
    std::shared_ptr<Pcm> pcm_;
    std::shared_ptr<Pcm> next_;   // prepared, not playing yet
    int next_song_ = -1;
    bool next_loop_ = false;
    uint16_t vol_ = 0x3998;
    std::atomic<bool> paused_{false};
    bool threaded_ = false;
    bool quit_ = false;
    std::thread thread_;
    mutable std::mutex mu_;
    std::condition_variable cv_;
};

}  // namespace audio
