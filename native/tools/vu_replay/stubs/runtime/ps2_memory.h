#pragma once
#include <cstdint>
#include <vector>
#include "runtime/gs/ps2_gif_arbiter.h"
class PS2Memory { public:
  uint8_t* vu1code=nullptr; uint64_t gen=1;
  std::vector<std::vector<uint8_t>> packets;
  uint8_t* getVU1Code(){return vu1code;} uint8_t* getVU0Code(){return nullptr;}
  uint64_t getVU1CodeGeneration(){return gen;} uint64_t getVU0CodeGeneration(){return 0;}
  void submitGifPacket(GifPathId, const uint8_t* d, uint32_t n, bool=true, bool=false){ packets.emplace_back(d,d+n); }
};
