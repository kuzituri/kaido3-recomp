#include "formats/pss.h"

#include <algorithm>
#include <cstring>

namespace {

constexpr size_t kWindowBytes = 256 * 1024;
constexpr uint8_t kPackStart = 0xBA;
constexpr uint8_t kProgramEnd = 0xB9;
constexpr uint8_t kVideo = 0xE0;
constexpr uint8_t kPrivate1 = 0xBD;

}  // namespace

bool PssDemuxer::open(const IFileSource& src, const std::string& path, std::string& err) {
    src_ = &src;
    path_ = path;
    if (!src.size(path, size_)) {
        err = "cannot open " + path;
        return false;
    }
    return true;
}

bool PssDemuxer::fetch(uint64_t pos, size_t n, uint8_t* dst, std::string& err) {
    if (pos + n > size_) return false;
    const bool in_window = pos >= window_start_ && pos + n <= window_start_ + window_.size();
    if (!in_window) {
        if (n > kWindowBytes) {
            // Larger than the window (not expected for PES packets): read it directly.
            if (!src_->read(path_, pos, dst, n)) {
                err = "read failed in " + path_;
                return false;
            }
            return true;
        }
        const size_t want = static_cast<size_t>(std::min<uint64_t>(kWindowBytes, size_ - pos));
        window_.resize(want);
        if (!src_->read(path_, pos, window_.data(), want)) {
            err = "read failed in " + path_;
            return false;
        }
        window_start_ = pos;
    }
    std::memcpy(dst, window_.data() + (pos - window_start_), n);
    return true;
}

bool PssDemuxer::pump(std::string& err) {
    uint8_t h[16];
    for (;;) {
        if (pos_ + 4 > size_) {
            at_end_ = true;
            return false;
        }
        if (!fetch(pos_, 4, h, err)) {
            at_end_ = true;
            return false;
        }
        if (h[0] != 0 || h[1] != 0 || h[2] != 1) {  // not at a start code: resync byte by byte
            ++pos_;
            continue;
        }
        const uint8_t sid = h[3];
        if (sid == kProgramEnd) {
            at_end_ = true;
            return false;
        }
        if (sid == kPackStart) {
            if (!fetch(pos_, 14, h, err)) {
                at_end_ = true;
                return false;
            }
            pos_ += 14 + (h[13] & 0x07);  // pack_stuffing_length
            continue;
        }
        if (!fetch(pos_ + 4, 2, h + 4, err)) {
            at_end_ = true;
            return false;
        }
        const uint32_t plen = (static_cast<uint32_t>(h[4]) << 8) | h[5];
        const uint64_t body_pos = pos_ + 6;
        pos_ = body_pos + plen;
        file_pos_ = pos_;
        if (sid != kVideo && sid != kPrivate1) continue;  // system header, map, padding, other streams

        std::vector<uint8_t> body(plen);
        if (plen > 0 && !fetch(body_pos, plen, body.data(), err)) {
            at_end_ = true;
            return false;
        }
        if (body.size() < 3) continue;
        const size_t hdr_len = body[2];
        if (3 + hdr_len > body.size()) continue;
        std::vector<uint8_t> payload(body.begin() + static_cast<std::ptrdiff_t>(3 + hdr_len), body.end());

        if (sid == kVideo) {
            video_.push_back(std::move(payload));
        } else {
            if (payload.size() >= 4 && payload[0] == 0xFF) payload.erase(payload.begin(), payload.begin() + 4);
            audio_.push_back(std::move(payload));
        }
        return true;
    }
}

bool PssDemuxer::next_video(std::vector<uint8_t>& out, std::string& err) {
    while (video_.empty()) {
        if (!pump(err)) {
            if (!err.empty()) return false;
            if (video_.empty()) return false;
        }
    }
    out = std::move(video_.front());
    video_.pop_front();
    return true;
}

bool PssDemuxer::next_audio(std::vector<uint8_t>& out, std::string& err) {
    while (audio_.empty()) {
        if (!pump(err)) {
            if (!err.empty()) return false;
            if (audio_.empty()) return false;
        }
    }
    out = std::move(audio_.front());
    audio_.pop_front();
    return true;
}
