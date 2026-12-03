#include "formats/nrv2e.h"

namespace {

// Reads bits as the reference does: a new 32-bit little-endian word every 32 bits, zero-padded
// past the end of the input. A byte read past the end is an error.
class BitReader {
public:
    BitReader(const uint8_t* src, size_t len) : src_(src), len_(len) {}

    uint32_t bit() {
        if (left_ == 0) {
            word_ = 0;
            for (size_t i = 0; i < 4; ++i) {
                if (ip_ + i < len_) word_ |= static_cast<uint32_t>(src_[ip_ + i]) << (8 * i);
            }
            ip_ += 4;
            left_ = 32;
        }
        --left_;
        return (word_ >> left_) & 1u;
    }

    bool byte(uint8_t& out) {
        if (ip_ >= len_) return false;
        out = src_[ip_++];
        return true;
    }

private:
    const uint8_t* src_;
    size_t len_;
    size_t ip_ = 0;
    uint32_t word_ = 0;
    int left_ = 0;
};

}  // namespace

bool nrv2e_decode(const uint8_t* src, size_t src_len, size_t out_len, std::vector<uint8_t>& out, std::string& err) {
    out.clear();
    BitReader br(src, src_len);
    uint32_t last = 1;
    while (out.size() < out_len) {
        if (br.bit()) {  // literal
            uint8_t b = 0;
            if (!br.byte(b)) {
                err = "NRV2E: literal past the end of the input";
                return false;
            }
            out.push_back(b);
            continue;
        }
        uint32_t m = 1;
        for (;;) {  // gamma-coded prefix
            m = m * 2 + br.bit();
            if (br.bit()) break;
        }
        uint32_t t3;
        if (m == 2) {
            t3 = last;  // repeat last match offset
        } else {
            uint8_t lo = 0;
            if (!br.byte(lo)) {
                err = "NRV2E: offset past the end of the input";
                return false;
            }
            const uint32_t off = ((m - 3) << 8) + lo;
            t3 = off + 1;
            last = t3;
        }
        uint32_t ln = 2 * br.bit();
        ln += br.bit();
        if (ln == 0) {
            ln = 1;
            for (;;) {
                ln = ln * 2 + br.bit();
                if (br.bit()) break;
            }
            ln += 2;
        }
        if (t3 >= 0xD01) ln += 1;
        ln += 1;  // the first byte is copied before the counted loop
        if (t3 > out.size()) {
            err = "NRV2E: back-reference before the start of the output";
            return false;
        }
        size_t src_pos = out.size() - t3;
        for (uint32_t i = 0; i < ln; ++i) {
            out.push_back(out[src_pos++]);
        }
    }
    return true;
}
