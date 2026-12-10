#include "native_vertex_word_upload.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>

using namespace rex::graphics::gta4_native;
struct Element { uint32_t stream, offset, type; };
int main() {
  std::mt19937 rng(8176);
  constexpr std::array<uint32_t, 12> types = {0x2C83A4, 0x2C23A5, 0x2A23B9,
      0x1A23A6, 0x2C2359, 0x1A235A, 0x1A2187, 0x182886, 0x2C235F,
      0x1A2360, 0, 0xFFFFFFFF};
  unsigned accepted = 0;
  for (unsigned trial = 0; trial < 100000; ++trial) {
    std::vector<Element> elements;
    const uint32_t stream = rng() % 4, stride = rng() % 65;
    bool expected = stride != 0;
    for (unsigned i = rng() % 16; i; --i) {
      const uint32_t s = rng() % 4, offset = rng() % 80, t = rng() % types.size();
      elements.push_back({s, offset, types[t]});
      if (s == stream && offset < stride && t >= 4) expected = false;
    }
    const bool ok = NativeVertexStreamWordCopyOnly(elements, stream, stride);
    assert(ok == expected);
    accepted += ok;
    const size_t bytes = rng() % 2049, so = rng() % 16, dst = rng() % 16;
    std::vector<uint8_t> src(so + bytes + 16), out(dst + bytes + 16, 0xAB);
    for (auto& v : src) v = uint8_t(rng());
    auto reference = out;
    for (size_t i = 0; i < bytes; ++i) {
      const size_t word = i & ~size_t(3);
      reference[dst + i] = src[so + (word + 4 <= bytes ? (i ^ 3) : i)];
    }
    CopyNativeGuestWordsToHost(out.data() + dst, src.data() + so, bytes);
    assert(out == reference);
  }
  std::printf("100000 exact byte comparisons; gate accepted=%u rejected=%u\n",
              accepted, 100000 - accepted);
}
