#include "formats/mpeg2_decoder.h"

#include <cstring>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <libavutil/frame.h>
#include <libavutil/imgutils.h>
#include <libavutil/pixfmt.h>
}

Mpeg2Decoder::~Mpeg2Decoder() { close(); }

bool Mpeg2Decoder::open(std::string& err) {
    const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_MPEG2VIDEO);
    if (!codec) {
        err = "FFmpeg has no mpeg2video decoder (is the LGPL build in build\\tools\\ffmpeg?)";
        return false;
    }
    parser_ = av_parser_init(AV_CODEC_ID_MPEG2VIDEO);
    ctx_ = avcodec_alloc_context3(codec);
    frame_ = av_frame_alloc();
    pkt_ = av_packet_alloc();
    if (!parser_ || !ctx_ || !frame_ || !pkt_) {
        err = "FFmpeg: out of memory";
        close();
        return false;
    }
    if (avcodec_open2(ctx_, codec, nullptr) < 0) {
        err = "FFmpeg: avcodec_open2 failed";
        close();
        return false;
    }
    return true;
}

void Mpeg2Decoder::close() {
    if (sws_) sws_freeContext(sws_);
    sws_ = nullptr;
    if (pkt_) av_packet_free(&pkt_);
    if (frame_) av_frame_free(&frame_);
    if (ctx_) avcodec_free_context(&ctx_);
    if (parser_) av_parser_close(parser_);
    parser_ = nullptr;
    pictures_.clear();
}

bool Mpeg2Decoder::feed(const uint8_t* data, size_t size, std::string& err) {
    while (size > 0) {
        uint8_t* out = nullptr;
        int out_size = 0;
        const int used = av_parser_parse2(parser_, ctx_, &out, &out_size, data, static_cast<int>(size),
                                          AV_NOPTS_VALUE, AV_NOPTS_VALUE, 0);
        if (used < 0) {
            err = "FFmpeg: parser error";
            return false;
        }
        data += used;
        size -= static_cast<size_t>(used);
        if (out_size > 0) {
            // The parser returns a complete picture (up to the next picture start code).
            if (av_new_packet(pkt_, out_size) < 0) {
                err = "FFmpeg: out of memory";
                return false;
            }
            std::memcpy(pkt_->data, out, static_cast<size_t>(out_size));
            if (!send(pkt_, err)) return false;
            av_packet_unref(pkt_);
        }
    }
    return true;
}

bool Mpeg2Decoder::finish(std::string& err) {
    // Flush the parser: its last picture has no following start code.
    uint8_t* out = nullptr;
    int out_size = 0;
    av_parser_parse2(parser_, ctx_, &out, &out_size, nullptr, 0, AV_NOPTS_VALUE, AV_NOPTS_VALUE, 0);
    if (out_size > 0) {
        if (av_new_packet(pkt_, out_size) < 0) {
            err = "FFmpeg: out of memory";
            return false;
        }
        std::memcpy(pkt_->data, out, static_cast<size_t>(out_size));
        if (!send(pkt_, err)) return false;
        av_packet_unref(pkt_);
    }
    // Flush the decoder (NULL packet), then take what remains.
    if (avcodec_send_packet(ctx_, nullptr) < 0) {
        err = "FFmpeg: flush failed";
        return false;
    }
    return drain(err);
}

bool Mpeg2Decoder::send(AVPacket* pkt, std::string& err) {
    const int r = avcodec_send_packet(ctx_, pkt);
    if (r < 0 && r != AVERROR(EAGAIN)) {
        err = "FFmpeg: avcodec_send_packet failed";
        return false;
    }
    return drain(err);
}

bool Mpeg2Decoder::drain(std::string& err) {
    for (;;) {
        const int r = avcodec_receive_frame(ctx_, frame_);
        if (r == AVERROR(EAGAIN) || r == AVERROR_EOF) return true;
        if (r < 0) {
            err = "FFmpeg: avcodec_receive_frame failed";
            return false;
        }
        const bool ok = convert(frame_, err);
        av_frame_unref(frame_);
        if (!ok) return false;
    }
}

bool Mpeg2Decoder::convert(AVFrame* frame, std::string& err) {
    if (frame->format != AV_PIX_FMT_YUV420P) {
        err = "FFmpeg: unexpected pixel format (expected yuv420p)";
        return false;
    }
    const int w = frame->width, h = frame->height;
    if (!sws_ || w != width_ || h != height_) {
        if (sws_) sws_freeContext(sws_);
        // Same-size conversion with the default flags of the FFmpeg command line (bicubic) and the default
        // colour details (BT.601, limited range for YUV input): the path of the rgb24 reference.
        sws_ = sws_getContext(w, h, AV_PIX_FMT_YUV420P, w, h, AV_PIX_FMT_RGBA, SWS_BICUBIC, nullptr, nullptr,
                              nullptr);
        if (!sws_) {
            err = "FFmpeg: sws_getContext failed";
            return false;
        }
        width_ = w;
        height_ = h;
    }
    std::vector<uint8_t> rgba(static_cast<size_t>(w) * h * 4);
    uint8_t* dst[4] = {rgba.data(), nullptr, nullptr, nullptr};
    const int stride[4] = {w * 4, 0, 0, 0};
    if (sws_scale(sws_, frame->data, frame->linesize, 0, h, dst, stride) != h) {
        err = "FFmpeg: sws_scale failed";
        return false;
    }
    pictures_.push_back(std::move(rgba));
    return true;
}

bool Mpeg2Decoder::pop(std::vector<uint8_t>& rgba) {
    if (pictures_.empty()) return false;
    rgba = std::move(pictures_.front());
    pictures_.pop_front();
    return true;
}
