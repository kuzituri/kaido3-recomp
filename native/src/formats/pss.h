#pragma once
// MPEG-2 program stream (PSS) demuxer for the opening movie (native/docs/FORMATS.md section 8.2).
// Reads the file through IFileSource in windows (the 100+ MB PSS is never loaded whole). Video PES
// (stream id 0xE0) payloads and private stream 1 (0xBD) payloads are queued separately, in file order.
// Audio payloads lose their 4-byte sub-header (FF A0 00 00), as native/tools/compose_movie.py does.
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "vfs/file_source.h"

class PssDemuxer {
public:
    // Opens `path` inside `src` (the source must outlive the demuxer).
    bool open(const IFileSource& src, const std::string& path, std::string& err);

    // Next video elementary-stream chunk (a PES payload). Returns false at the end of the stream.
    bool next_video(std::vector<uint8_t>& out, std::string& err);
    // Next audio payload (private stream 1 after the 4-byte sub-header). Returns false at the end.
    bool next_audio(std::vector<uint8_t>& out, std::string& err);

    bool at_end() const { return at_end_ && video_.empty() && audio_.empty(); }
    uint64_t bytes_read() const { return file_pos_; }

private:
    // Reads the next PES / pack from the file into the queues. Returns false at the end of the program.
    bool pump(std::string& err);
    // Copies n bytes at pos into dst from the read window (refilled as needed). False past the end.
    bool fetch(uint64_t pos, size_t n, uint8_t* dst, std::string& err);

    const IFileSource* src_ = nullptr;
    std::string path_;
    uint64_t size_ = 0;
    uint64_t pos_ = 0;       // next byte to parse
    uint64_t file_pos_ = 0;  // bytes consumed (for stats)
    bool at_end_ = false;
    std::vector<uint8_t> window_;
    uint64_t window_start_ = 0;
    std::deque<std::vector<uint8_t>> video_;
    std::deque<std::vector<uint8_t>> audio_;
};
