#include "audio/bgm_stream.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "platform/log.h"

namespace audio {
namespace {

constexpr const char* kDataPath = "BUILD.DAT";
constexpr size_t kIndexEntry = 0xBD2u;
constexpr size_t kDataEntry = 0xBD3u;
constexpr uint64_t kSectorSize = 2048u;
constexpr size_t kIndexHeaderSize = 16u;
constexpr size_t kIndexRecordSize = 0x50u;
constexpr uint64_t kChunkSize = 0x4000u;
constexpr uint64_t kChanChunkSize = 0x2000u;
constexpr uint64_t kFillChunks = 8u;
constexpr size_t kBlockBytes = 16u;
constexpr size_t kBlockSamples = 28u;
constexpr uint16_t kBgmAdsr1 = 0x000Fu;
constexpr uint16_t kBgmAdsr2 = 0x1FEAu;
constexpr uint32_t kMaxPitch = 0x3FFFu;
constexpr uint32_t kFracOne = 0x1000u;

uint32_t read_u32_le(const uint8_t* p) {
    return static_cast<uint32_t>(p[0])
         | (static_cast<uint32_t>(p[1]) << 8)
         | (static_cast<uint32_t>(p[2]) << 16)
         | (static_cast<uint32_t>(p[3]) << 24);
}

size_t ahead_frames_of(uint32_t rate) {
    return static_cast<size_t>(rate) * 3u;
}

size_t start_frames_of(uint32_t rate) {
    return static_cast<size_t>(rate) / 4u;
}

size_t count_producible_frames(size_t avail, size_t max_frames, uint32_t frac, uint32_t pitch, bool primed, size_t& out_src_needed) {
    size_t src_needed = 0;
    size_t produced = 0;
    uint32_t sim_frac = frac;
    bool sim_primed = primed;
    while (produced < max_frames) {
        size_t need = sim_primed ? 0u : 1u;
        const uint32_t next_frac = sim_frac + pitch;
        need += static_cast<size_t>(next_frac >> 12);
        if (src_needed + need > avail) {
            break;
        }
        src_needed += need;
        sim_primed = true;
        sim_frac = next_frac & (kFracOne - 1u);
        ++produced;
    }
    out_src_needed = src_needed;
    return produced;
}

}  // namespace

struct BgmStream::Pcm {
    Song song;
    bool loop = false;

    // Decoder state (owned exclusively by the single thread calling fill).
    uint64_t chunk = 0;
    int32_t h1_l = 0, h2_l = 0;
    int32_t h1_r = 0, h2_r = 0;
    bool eof_local = false;
    bool read_error_logged = false;
    std::vector<uint8_t> raw_buf;
    std::vector<int16_t> decode_buf;

    // Shared queue and control flags (guarded by BgmStream::mu_).
    std::vector<int16_t> fifo;
    size_t fifo_read = 0;  // stereo frames consumed from fifo
    bool eof = false;
    bool released = false;

    // Playback state (owned exclusively by mix).
    int16_t s_l[4] = {};
    int16_t s_r[4] = {};
    uint32_t frac = 0;
    bool primed = false;
    bool started = false;
    bool key_off_applied = false;
    int tail_zeros = 0;
    Adsr env;
    std::vector<int16_t> local_buf;

    size_t fifo_frames() const {
        return (fifo.size() / 2u) - fifo_read;
    }

    void pop_frames(size_t count, std::vector<int16_t>& dst) {
        dst.resize(count * 2u);
        if (count == 0u) {
            return;
        }
        const size_t src_idx = fifo_read * 2u;
        std::memcpy(dst.data(), fifo.data() + src_idx, count * 2u * sizeof(int16_t));
        fifo_read += count;
        const size_t total_frames = fifo.size() / 2u;
        if (fifo_read >= total_frames) {
            fifo.clear();
            fifo_read = 0u;
        } else if (fifo_read >= 65536u && fifo_read * 2u >= total_frames) {
            fifo.erase(fifo.begin(), fifo.begin() + static_cast<std::ptrdiff_t>(fifo_read * 2u));
            fifo_read = 0u;
        }
    }
};

BgmStream::~BgmStream() {
    close();
}

bool BgmStream::open(const IFileSource& game, const BuildToc& toc, bool threaded, std::string& err) {
    close();

    if (toc.count() <= kDataEntry) {
        err = "bgm: BUILD.TOC is missing BGM index/data entries";
        return false;
    }

    uint64_t file_size = 0;
    if (!game.size(kDataPath, file_size)) {
        err = "bgm: failed to query BUILD.DAT size";
        return false;
    }

    const TocRecord& data_rec = toc.record(kDataEntry);
    const uint64_t data_offset = static_cast<uint64_t>(data_rec.lbn) * kSectorSize;
    const uint64_t data_size = static_cast<uint64_t>(data_rec.packed);
    if (data_offset > file_size || data_size > file_size - data_offset) {
        err = "bgm: BGM data entry extends past end of BUILD.DAT";
        return false;
    }

    std::vector<uint8_t> idx;
    if (!toc.read_entry(game, kIndexEntry, idx, err)) {
        return false;
    }
    if (idx.size() < kIndexHeaderSize) {
        err = "bgm: index entry is shorter than 16-byte header";
        return false;
    }

    const uint32_t count = read_u32_le(idx.data() + 8);
    if (static_cast<uint64_t>(count) > (idx.size() - kIndexHeaderSize) / kIndexRecordSize) {
        err = "bgm: index song count exceeds entry size";
        return false;
    }

    std::vector<Song> songs;
    songs.reserve(count);
    uint64_t rel_offset = 0;

    for (uint32_t k = 0; k < count; ++k) {
        const uint8_t* rec = idx.data() + kIndexHeaderSize + static_cast<size_t>(k) * kIndexRecordSize;
        const uint32_t rate = read_u32_le(rec + 4);
        const uint32_t size = read_u32_le(rec + 8);
        const uint32_t aligned = read_u32_le(rec + 12);

        if (rate == 0u) {
            err = "bgm: song " + std::to_string(k) + " has zero sample rate";
            return false;
        }
        if (size > aligned) {
            err = "bgm: song " + std::to_string(k) + " size exceeds aligned size";
            return false;
        }

        const uint64_t half_size = static_cast<uint64_t>(size) / 2u;
        const uint64_t full_chunks = half_size / kChanChunkSize;
        const uint64_t rem_bytes = half_size % kChanChunkSize;
        const uint64_t min_aligned = full_chunks * kChunkSize + (rem_bytes > 0u ? (kChanChunkSize + rem_bytes) : 0u);
        if (aligned < min_aligned) {
            err = "bgm: song " + std::to_string(k) + " aligned size cannot hold both channels";
            return false;
        }
        if (rel_offset > data_size || aligned > data_size - rel_offset) {
            err = "bgm: song " + std::to_string(k) + " extends past BGM data entry";
            return false;
        }

        Song s;
        s.rate = rate;
        s.size = size;
        s.offset = data_offset + rel_offset;
        songs.push_back(s);
        rel_offset += aligned;
    }

    game_ = &game;
    songs_ = std::move(songs);
    threaded_ = threaded;
    {
        std::lock_guard<std::mutex> lock(mu_);
        quit_ = false;
    }
    if (threaded_) {
        thread_ = std::thread(&BgmStream::worker, this);
    }
    return true;
}

void BgmStream::close() {
    {
        std::lock_guard<std::mutex> lock(mu_);
        quit_ = true;
        pcm_.reset();
        next_.reset();
    }
    cv_.notify_all();
    if (thread_.joinable()) {
        thread_.join();
    }
    game_ = nullptr;
    songs_.clear();
    threaded_ = false;
}

void BgmStream::prepare(int song, bool loop) {
    if (!threaded_ || song < 0 || static_cast<size_t>(song) >= songs_.size()) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (next_ && next_song_ == song && next_loop_ == loop) {
            return;
        }
        next_ = std::make_shared<Pcm>();
        next_->song = songs_[static_cast<size_t>(song)];
        next_->loop = loop;
        next_song_ = song;
        next_loop_ = loop;
    }
    cv_.notify_one();
}

void BgmStream::play(int song, bool loop) {
    if (song < 0 || static_cast<size_t>(song) >= songs_.size()) {
        return;
    }
    auto next = std::make_shared<Pcm>();
    next->song = songs_[static_cast<size_t>(song)];
    next->loop = loop;
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (next_ && next_song_ == song && next_loop_ == loop) {
            next = std::move(next_);
        }
        next_.reset();
        pcm_ = std::move(next);
        paused_ = false;
    }
    if (threaded_) {
        cv_.notify_one();
    }
}

void BgmStream::stop() {
    std::lock_guard<std::mutex> lock(mu_);
    if (paused_) pcm_.reset();   // nothing is heard that could fade
    paused_ = false;
    if (pcm_) {
        pcm_->released = true;
    }
}

bool BgmStream::playing() const {
    std::lock_guard<std::mutex> lock(mu_);
    return pcm_ != nullptr && !pcm_->released;
}

bool BgmStream::fill(Pcm& p) {
    if (p.eof_local || game_ == nullptr) {
        return false;
    }

    const uint64_t half_size = static_cast<uint64_t>(p.song.size) / 2u;
    const uint64_t full_chunks = half_size / kChanChunkSize;
    const uint64_t rem_bytes = half_size % kChanChunkSize;
    const uint64_t total_chunks = full_chunks + (rem_bytes > 0u ? 1u : 0u);

    if (total_chunks == 0u || half_size < kBlockBytes) {
        std::lock_guard<std::mutex> lock(mu_);
        p.eof = true;
        p.eof_local = true;
        return false;
    }

    if (p.chunk >= total_chunks) {
        if (p.loop) {
            p.chunk = 0;
            p.h1_l = 0;
            p.h2_l = 0;
            p.h1_r = 0;
            p.h2_r = 0;
        } else {
            std::lock_guard<std::mutex> lock(mu_);
            p.eof = true;
            p.eof_local = true;
            return false;
        }
    }

    const uint64_t chunks_to_read = std::min<uint64_t>(kFillChunks, total_chunks - p.chunk);
    const bool last_is_partial = (p.chunk + chunks_to_read == total_chunks) && (rem_bytes > 0u);
    const uint64_t read_len = last_is_partial
        ? ((chunks_to_read - 1u) * kChunkSize + kChanChunkSize + rem_bytes)
        : (chunks_to_read * kChunkSize);
    const uint64_t read_offset = p.song.offset + p.chunk * kChunkSize;

    p.raw_buf.resize(static_cast<size_t>(read_len));
    if (!game_->read(kDataPath, read_offset, p.raw_buf.data(), read_len)) {
        if (!p.read_error_logged) {
            log_error("bgm: read error in %s at offset 0x%llx (%llu bytes)",
                      kDataPath,
                      static_cast<unsigned long long>(read_offset),
                      static_cast<unsigned long long>(read_len));
            p.read_error_logged = true;
        }
        std::lock_guard<std::mutex> lock(mu_);
        p.eof = true;
        p.eof_local = true;
        return false;
    }

    p.decode_buf.clear();
    const size_t max_samples = static_cast<size_t>(chunks_to_read) * static_cast<size_t>(kChanChunkSize / kBlockBytes) * kBlockSamples * 2u;
    if (p.decode_buf.capacity() < max_samples) {
        p.decode_buf.reserve(max_samples);
    }

    for (uint64_t c = 0; c < chunks_to_read; ++c) {
        const uint64_t abs_chunk = p.chunk + c;
        const uint64_t chan_bytes = (abs_chunk < full_chunks) ? kChanChunkSize : rem_bytes;
        const size_t blocks = static_cast<size_t>(chan_bytes / kBlockBytes);
        const uint8_t* chunk_ptr = p.raw_buf.data() + static_cast<size_t>(c * kChunkSize);
        const uint8_t* l_ptr = chunk_ptr;
        const uint8_t* r_ptr = chunk_ptr + static_cast<size_t>(kChanChunkSize);

        for (size_t b = 0; b < blocks; ++b) {
            int16_t lb[kBlockSamples];
            int16_t rb[kBlockSamples];
            adpcm_decode_block(l_ptr + b * kBlockBytes, p.h1_l, p.h2_l, lb);
            adpcm_decode_block(r_ptr + b * kBlockBytes, p.h1_r, p.h2_r, rb);
            for (size_t s = 0; s < kBlockSamples; ++s) {
                p.decode_buf.push_back(lb[s]);
                p.decode_buf.push_back(rb[s]);
            }
        }
    }

    p.chunk += chunks_to_read;
    bool hit_eof = false;
    if (p.chunk >= total_chunks) {
        if (p.loop) {
            p.chunk = 0;
            p.h1_l = 0;
            p.h2_l = 0;
            p.h1_r = 0;
            p.h2_r = 0;
        } else {
            hit_eof = true;
            p.eof_local = true;
        }
    }

    {
        std::lock_guard<std::mutex> lock(mu_);
        p.fifo.insert(p.fifo.end(), p.decode_buf.begin(), p.decode_buf.end());
        if (hit_eof) {
            p.eof = true;
        }
    }
    return !hit_eof;
}

void BgmStream::worker() {
    for (;;) {
        std::shared_ptr<Pcm> p;
        {
            std::unique_lock<std::mutex> lock(mu_);
            cv_.wait(lock, [&]() {
                if (quit_) {
                    return true;
                }
                // The song that plays comes first.
                for (const std::shared_ptr<Pcm>& q : {pcm_, next_}) {
                    if (q && !q->eof && !q->released && q->fifo_frames() < ahead_frames_of(q->song.rate)) {
                        p = q;
                        return true;
                    }
                }
                return false;
            });
            if (quit_) {
                return;
            }
        }
        if (p) {
            fill(*p);
        }
    }
}

void BgmStream::mix(int32_t* out, size_t frames) {
    if (out == nullptr || frames == 0u || paused_) {
        return;
    }

    std::shared_ptr<Pcm> p;
    bool is_released = false;
    {
        std::lock_guard<std::mutex> lock(mu_);
        p = pcm_;
        if (p) {
            is_released = p->released;
        }
    }
    if (!p) {
        return;
    }

    const uint16_t vol = vol_;
    const uint16_t vol_r = static_cast<uint16_t>(vol * 63u / 64u);   // the game plays every song with pan 0x3F of 0x40
    const uint32_t pitch = std::min<uint32_t>(pitch_of_rate(p->song.rate), kMaxPitch);
    const size_t start_frames = start_frames_of(p->song.rate);
    const size_t ahead_frames = ahead_frames_of(p->song.rate);
    const uint64_t max_steps = (static_cast<uint64_t>(p->frac) + static_cast<uint64_t>(frames) * pitch) >> 12;
    const size_t max_src_need = (p->primed ? 0u : 1u) + static_cast<size_t>(max_steps);

    if (!threaded_ && !is_released) {
        while (!p->eof_local) {
            size_t avail = 0;
            {
                std::lock_guard<std::mutex> lock(mu_);
                avail = p->fifo_frames();
            }
            const bool need_start = !p->started && avail < start_frames;
            if (!need_start && avail >= max_src_need) {
                break;
            }
            if (!fill(*p)) {
                break;
            }
        }
    }

    bool is_eof = false;
    bool notify = false;
    size_t out_can = 0;
    size_t local_frames = 0;
    bool waiting_start = false;

    {
        std::lock_guard<std::mutex> lock(mu_);
        is_eof = p->eof;
        is_released = p->released;
        const size_t avail = p->fifo_frames();

        if (is_released && !p->started) {
            if (pcm_ == p) {
                pcm_.reset();
            }
            return;
        }

        if (!p->started && !is_eof && avail < start_frames) {
            waiting_start = true;
            p->local_buf.clear();
        } else if (is_eof) {
            local_frames = std::min<size_t>(max_src_need, avail);
            p->pop_frames(local_frames, p->local_buf);
            out_can = frames;
        } else {
            out_can = count_producible_frames(avail, frames, p->frac, pitch, p->primed, local_frames);
            p->pop_frames(local_frames, p->local_buf);
        }

        if (threaded_ && !is_eof && !is_released && p->fifo_frames() < ahead_frames) {
            notify = true;
        }
    }

    if (notify) {
        cv_.notify_one();
    }

    if (waiting_start) {
        return;
    }

    if (!p->started && !is_released) {
        if (is_eof && local_frames == 0u) {
            std::lock_guard<std::mutex> lock(mu_);
            if (pcm_ == p) {
                pcm_.reset();
            }
            return;
        }
        p->env.key_on(kBgmAdsr1, kBgmAdsr2);
        p->started = true;
    }

    if (is_released && !p->key_off_applied) {
        p->env.key_off();
        p->key_off_applied = true;
    }

    size_t local_pos = 0;
    auto pop_sample = [&](int16_t& l_out, int16_t& r_out) {
        if (local_pos < local_frames) {
            l_out = p->local_buf[local_pos * 2u];
            r_out = p->local_buf[local_pos * 2u + 1u];
            ++local_pos;
        } else {
            l_out = 0;
            r_out = 0;
            if (is_eof) {
                ++p->tail_zeros;
            }
        }
    };

    bool drop_pcm = false;
    for (size_t f = 0; f < out_can; ++f) {
        if (p->env.phase() == Adsr::Phase::kOff) {
            drop_pcm = true;
            break;
        }
        if (!p->primed) {
            pop_sample(p->s_l[3], p->s_r[3]);
            p->primed = true;
        }
        if (is_eof && p->tail_zeros >= 3) {
            drop_pcm = true;
            break;
        }

        const int32_t lvl = p->env.level();
        int32_t sl = (interpolate4(p->s_l, p->frac) * lvl) >> 15;
        int32_t sr = (interpolate4(p->s_r, p->frac) * lvl) >> 15;
        out[f * 2u] += apply_volume(sl, vol);
        out[f * 2u + 1u] += apply_volume(sr, vol_r);

        p->env.step();
        p->frac += pitch;
        while (p->frac >= kFracOne) {
            p->s_l[0] = p->s_l[1];
            p->s_l[1] = p->s_l[2];
            p->s_l[2] = p->s_l[3];
            p->s_r[0] = p->s_r[1];
            p->s_r[1] = p->s_r[2];
            p->s_r[2] = p->s_r[3];
            pop_sample(p->s_l[3], p->s_r[3]);
            p->frac -= kFracOne;
        }
    }

    if (!drop_pcm && out_can < frames && p->key_off_applied) {
        for (size_t f = out_can; f < frames; ++f) {
            if (p->env.phase() == Adsr::Phase::kOff) {
                drop_pcm = true;
                break;
            }
            p->env.step();
        }
    }

    if (drop_pcm || p->env.phase() == Adsr::Phase::kOff) {
        std::lock_guard<std::mutex> lock(mu_);
        if (pcm_ == p) {
            pcm_.reset();
        }
    }
}

}  // namespace audio
