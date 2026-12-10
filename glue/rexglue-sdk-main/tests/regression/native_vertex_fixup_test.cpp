#include "native_vertex_fixup.h"
#include <array>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>
using rex::graphics::gta4_native::ApplyNativeVertexFixup;
using Bytes = std::vector<uint8_t>;
struct Element { size_t first; uint32_t stride, components, type; bool color; };
static uint64_t Old(uint8_t* dst, const uint8_t* src, size_t size, Element e) {
  const size_t width = e.components ? size_t(e.components) * 2 : 4;
  uint64_t count = 0;
  for (size_t offset = e.first; offset <= size - std::min(size, width); offset += e.stride) {
    if (width > size - offset) break;
    if (e.components) {
      for (uint32_t c = 0; c < e.components; ++c) {
        uint16_t value;
        const size_t pos = offset + size_t(c) * 2;
        std::memcpy(&value, src + pos, sizeof(value));
        value = __builtin_bswap16(value);
        std::memcpy(dst + pos, &value, sizeof(value));
      }
      ++count;
    } else if (e.type == 0x1A2187) {
      uint32_t value;
      std::memcpy(&value, dst + offset, sizeof(value));
      value = (value & 0x3FFFFFFF) | 0x40000000;
      std::memcpy(dst + offset, &value, sizeof(value));
      ++count;
    } else if (e.type == 0x182886) {
      if (!e.color) continue;
      std::swap(dst[offset], dst[offset + 2]);
      ++count;
    }
  }
  return count;
}
static uint64_t New(uint8_t* dst, const uint8_t* src, size_t size, Element e) {
  return ApplyNativeVertexFixup(dst, src, size, e.first, e.stride, e.components, e.type, e.color);
}
int main(int argc, char**) {
  std::mt19937 rng(2759);
  constexpr std::array<uint32_t, 6> types{0x1A2187, 0x182886, 0x2C2359, 0x1A235A, 0x2C83A4, 0xffffffff};
  uint64_t checked = 0;
  for (unsigned t = 0; t < 100000; ++t) {
    size_t size = rng() % 512, so = rng() % 16, d = rng() % 16;
    Bytes src(size + so + 16), a(size + d + 16), b;
    for (auto& x : src) x = uint8_t(rng());
    for (auto& x : a) x = uint8_t(rng());
    b = a;
    for (unsigned n = 1 + rng() % 8; n; --n) {
      const uint32_t type = types[rng() % types.size()];
      Element e{rng() % (size + 20), 1 + uint32_t(rng() % 48),
                type == 0x2C2359 ? 2u : type == 0x1A235A ? 4u : 0u, type, bool(rng() & 1)};
      assert(Old(a.data()+d, src.data()+so, size, e) == New(b.data()+d, src.data()+so, size, e));
      assert(a == b);
      ++checked;
    }
  }
  assert(New(nullptr, nullptr, 0, {0, 0, 0, 0x1A2187, false}) == 0);
  std::printf("100000 payloads, %llu element comparisons passed\n", (unsigned long long)checked);
  if (argc < 2) return 0;
  constexpr size_t size = 1024 * 1024;
  Bytes src(size), a(size);
  for (auto& x : src) x = uint8_t(rng());
  for (int mode = 0; mode < 4; ++mode) {
    std::vector<Element> elems;
    if (mode == 0) elems = {{0,32,0,0x2C83A4,false},{4,32,0,0x2C83A4,false},{8,32,0,0x182886,false}};
    if (mode == 1) elems = {{0,32,2,0x2C2359,false},{4,32,4,0x1A235A,false}};
    if (mode == 2) elems = {{0,32,0,0x1A2187,false},{4,32,0,0x182886,true}};
    if (mode == 3) elems = {{0,32,0,0x2C83A4,false},{4,32,2,0x2C2359,false},{8,32,0,0x1A2187,false},{12,32,0,0x182886,true}};
    double times[2][7]{};
    for(int t=0;t<7;++t){ uint64_t checksum[2]{}; for(int j=0;j<2;++j){int k=(t+j)%2; auto start=std::chrono::steady_clock::now(); for(int i=0;i<256;++i){std::memcpy(a.data(),src.data(),size);for(auto e:elems)checksum[k]+=(k?New:Old)(a.data(),src.data(),size,e);checksum[k]+=a[(i*7919)%size];}times[k][t]=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();}assert(checksum[0]==checksum[1]); }
    for(auto& t:times) std::sort(t,t+7);
    std::printf("mode %d %.3f / %.3f ms\n",mode,times[0][3],times[1][3]);
  }
}
