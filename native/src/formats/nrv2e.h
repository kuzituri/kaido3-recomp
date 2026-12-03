#pragma once
// NRV2E (UCL family) decoder, little-endian 32-bit MSB-first bit buffer.
// Port of nrv2e_decode() in native/tools/kaido_extract.py (matches routine 0x1447D0 of SLPM_660.22).
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Decodes src[0..src_len) until at least out_len bytes are produced (the last copy may overshoot,
// as in the reference). Output is written to `out`. Returns false and sets err on malformed input.
bool nrv2e_decode(const uint8_t* src, size_t src_len, size_t out_len, std::vector<uint8_t>& out, std::string& err);
