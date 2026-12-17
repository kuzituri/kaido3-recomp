#pragma once
#include <cstdint>
#include <vector>
struct GSCmdStub {
  std::vector<std::vector<uint8_t>> *sink = nullptr;
  void submitGifPacket(const uint8_t* d, uint32_t n){ if(sink) sink->emplace_back(d,d+n); }
};
class GS { public: GSCmdStub cmd; GSCmdStub& commands(){return cmd;} };
