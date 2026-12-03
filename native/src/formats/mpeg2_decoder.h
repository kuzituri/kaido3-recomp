#pragma once
// MPEG-2 video decoder for the opening movie: pinned LGPL FFmpeg (avcodec + avutil + swscale, shared
// DLLs next to kaido_native.exe). Elementary-stream chunks go through the MPEG-2 parser; each decoded
// picture is converted to RGBA8 with swscale (BT.601 limited range, the FFmpeg default that
// native/tools/compose_movie.py reads with `-pix_fmt rgb24`).
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

struct AVCodecContext;
struct AVCodecParserContext;
struct AVFrame;
struct AVPacket;
struct SwsContext;

class Mpeg2Decoder {
public:
    Mpeg2Decoder() = default;
    ~Mpeg2Decoder();
    Mpeg2Decoder(const Mpeg2Decoder&) = delete;
    Mpeg2Decoder& operator=(const Mpeg2Decoder&) = delete;

    bool open(std::string& err);
    void close();

    // Feeds one elementary-stream chunk. Decoded pictures are queued.
    bool feed(const uint8_t* data, size_t size, std::string& err);
    // End of stream: flushes the parser and the decoder (all remaining pictures are queued).
    bool finish(std::string& err);

    // Pops the oldest decoded picture (RGBA8, width x height, rows top to bottom).
    bool pop(std::vector<uint8_t>& rgba);
    bool has_picture() const { return !pictures_.empty(); }

    int width() const { return width_; }
    int height() const { return height_; }

private:
    bool send(AVPacket* pkt, std::string& err);
    bool drain(std::string& err);
    bool convert(AVFrame* frame, std::string& err);

    AVCodecContext* ctx_ = nullptr;
    AVCodecParserContext* parser_ = nullptr;
    AVFrame* frame_ = nullptr;
    AVPacket* pkt_ = nullptr;
    SwsContext* sws_ = nullptr;
    int width_ = 0;
    int height_ = 0;
    std::deque<std::vector<uint8_t>> pictures_;
};
