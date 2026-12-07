#include "bc_direct_decode.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>
using rex::graphics::texture_conversion::detail::DecodeBC1Packed16;

// Original two-stage decoder, including the exact rounding and transparency.
[[gnu::noinline]] static void Original(const uint8_t* block, uint8_t* output, size_t pitch) {
  const uint32_t c0 = uint32_t(block[0]) | (uint32_t(block[1]) << 8);
  const uint32_t c1 = uint32_t(block[2]) | (uint32_t(block[3]) << 8);
  uint8_t palette[4][4];
  auto expand = [](uint32_t color, uint8_t* rgba) {
    const uint32_t r = (color >> 11) & 31, g = (color >> 5) & 63, b = color & 31;
    rgba[0] = uint8_t((r << 3) | (r >> 2));
    rgba[1] = uint8_t((g << 2) | (g >> 4));
    rgba[2] = uint8_t((b << 3) | (b >> 2));
    rgba[3] = UINT8_MAX;
  };
  expand(c0, palette[0]); expand(c1, palette[1]);
  if (c0 > c1) {
    for (uint32_t i = 0; i < 3; ++i) {
      palette[2][i] = uint8_t((2 * uint32_t(palette[0][i]) + palette[1][i] + 1) / 3);
      palette[3][i] = uint8_t((uint32_t(palette[0][i]) + 2 * palette[1][i] + 1) / 3);
    }
    palette[2][3] = palette[3][3] = UINT8_MAX;
  } else {
    for (uint32_t i = 0; i < 3; ++i)
      palette[2][i] = uint8_t((uint32_t(palette[0][i]) + palette[1][i]) / 2);
    palette[2][3] = UINT8_MAX;
    std::memset(palette[3], 0, 4);
  }
  const uint32_t selectors = uint32_t(block[4]) | (uint32_t(block[5]) << 8) |
                             (uint32_t(block[6]) << 16) | (uint32_t(block[7]) << 24);
  uint8_t rgba[64];
  for (uint32_t pixel = 0; pixel < 16; ++pixel)
    std::memcpy(rgba + pixel * 4, palette[(selectors >> (pixel * 2)) & 3], 4);
  for (uint32_t pixel = 0; pixel < 16; ++pixel) {
    const uint8_t* t = rgba + pixel * 4;
    const uint16_t packed = uint16_t((t[3] ? 0x8000u : 0u) | (uint32_t(t[0] >> 3) << 10) |
                                     (uint32_t(t[1] >> 3) << 5) | uint32_t(t[2] >> 3));
    std::memcpy(output + (pixel >> 2) * pitch + (pixel & 3) * 2, &packed, 2);
  }
}
[[gnu::noinline]] static void Fast(const uint8_t* b, uint8_t* out, size_t pitch) {
  DecodeBC1Packed16(b, out, pitch);
}
int main(int argc, char**) {
  std::mt19937 rng(18742);
  for (unsigned n = 0; n < 1000000; ++n) {
    std::array<uint8_t, 8> b;
    for (auto& x : b) x = uint8_t(rng());
    if (n % 4 == 0) { b[2] = b[0]; b[3] = b[1]; }
    if (n % 5 == 0) for (unsigned j = 4; j < 8; ++j) b[j] = uint8_t(0x55 * (n % 4));
    const size_t pitch = 8 + rng() % 64, offset = rng() % 8;
    std::array<uint8_t, 272> a, c;
    a.fill(0xA5); c = a;
    Original(b.data(), a.data() + offset, pitch);
    Fast(b.data(), c.data() + offset, pitch);
    assert(a == c);
  }
  std::puts("1000000 exact BC1 packed16 comparisons, including padding");
  if (argc == 1) return 0;
  constexpr size_t N = 1 << 18;
  std::vector<std::array<uint8_t, 8>> blocks(N);
  for (auto& b : blocks) for (auto& x : b) x = uint8_t(rng());
  std::vector<std::array<uint8_t, 32>> output(N);
  for (int n = 0; n < 7; ++n) for (int pass = 0; pass < 2; ++pass) {
    bool fast = (n + pass) % 2;
    auto fn = fast ? Fast : Original;
    auto start = std::chrono::steady_clock::now();
    for (unsigned rep = 0; rep < 8; ++rep)
      for (size_t i = 0; i < N; ++i) fn(blocks[i].data(), output[i].data(), 8);
    auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now()-start).count();
    uint64_t checksum = 0; for (const auto& b : output) for (auto x : b) checksum += x;
    std::printf("%s %.3f ms checksum %llu\n", fast ? "fast" : "old", ms, (unsigned long long)checksum);
  }
}
