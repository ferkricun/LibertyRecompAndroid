#include "bc_direct_decode.h"
#include "bc_neon_decode.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>
using namespace rex::graphics::texture_conversion::detail;
using Decoder = void (*)(const uint8_t*, uint8_t*, size_t);

// Original scalar algorithms, including the original two-pass writes.
static void OriginalAlpha(const uint8_t* block, uint8_t* output, size_t pitch,
                          size_t component, size_t stride) {
  uint8_t palette[8] = {block[0], block[1]};
  if (block[0] > block[1]) {
    for (uint32_t i = 2; i < 8; ++i)
      palette[i] = uint8_t(((8 - i) * uint32_t(block[0]) + (i - 1) * uint32_t(block[1])) / 7);
  } else {
    for (uint32_t i = 2; i < 6; ++i)
      palette[i] = uint8_t(((6 - i) * uint32_t(block[0]) + (i - 1) * uint32_t(block[1])) / 5);
    palette[6] = 0; palette[7] = UINT8_MAX;
  }
  uint64_t selectors = 0;
  for (uint32_t byte = 0; byte < 6; ++byte)
    selectors |= uint64_t(block[byte + 2]) << (byte * 8);
  for (uint32_t pixel = 0; pixel < 16; ++pixel)
    output[(pixel >> 2) * pitch + (pixel & 3) * stride + component] =
        palette[(selectors >> (pixel * 3)) & 7];
}
static void OriginalColor(const uint8_t* block, uint8_t* output, size_t pitch) {
  uint8_t palette[4][4];
  for (unsigned i = 0; i < 2; ++i) {
    const uint32_t c = uint32_t(block[i * 2]) | (uint32_t(block[i * 2 + 1]) << 8);
    const uint32_t r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
    palette[i][0] = uint8_t((r << 3) | (r >> 2));
    palette[i][1] = uint8_t((g << 2) | (g >> 4));
    palette[i][2] = uint8_t((b << 3) | (b >> 2));
    palette[i][3] = 255;
  }
  for (unsigned i = 0; i < 3; ++i) {
    palette[2][i] = uint8_t((2 * uint32_t(palette[0][i]) + palette[1][i] + 1) / 3);
    palette[3][i] = uint8_t((uint32_t(palette[0][i]) + 2 * palette[1][i] + 1) / 3);
  }
  palette[2][3] = palette[3][3] = 255;
  const uint32_t s = uint32_t(block[4]) | (uint32_t(block[5]) << 8) |
                     (uint32_t(block[6]) << 16) | (uint32_t(block[7]) << 24);
  for (unsigned i = 0; i < 16; ++i)
    std::memcpy(output + (i >> 2) * pitch + (i & 3) * 4, palette[(s >> (i * 2)) & 3], 4);
}
static void Old4(const uint8_t* b, uint8_t* o, size_t p) { OriginalAlpha(b, o, p, 0, 1); }
static void Old5(const uint8_t* b, uint8_t* o, size_t p) {
  OriginalAlpha(b, o, p, 0, 2); OriginalAlpha(b + 8, o, p, 1, 2);
}
static void Old2(const uint8_t* b, uint8_t* o, size_t p) {
  OriginalColor(b + 8, o, p);
  for (unsigned i = 0; i < 16; ++i)
    o[(i >> 2) * p + (i & 3) * 4 + 3] = uint8_t(((b[i >> 1] >> ((i & 1) * 4)) & 15) * 17);
}
static void Old3(const uint8_t* b, uint8_t* o, size_t p) {
  OriginalColor(b + 8, o, p); OriginalAlpha(b, o, p, 3, 4);
}
static void New2(const uint8_t* b, uint8_t* o, size_t p) {
  const auto colors = MakeBCColors(b + 8, false);
  static_assert(sizeof(colors) == 16);
  DecodeBC2Neon(b, reinterpret_cast<const uint8_t*>(&colors), o, p);
}
static void New3(const uint8_t* b, uint8_t* o, size_t p) {
  const auto colors = MakeBCColors(b + 8, false);
  static_assert(sizeof(colors) == 16);
  DecodeBC3Neon(b, reinterpret_cast<const uint8_t*>(&colors), o, p);
}
struct Case { const char* name; Decoder old, next; size_t row; };
static const Case cases[] = {{"BC2", Old2, New2, 16}, {"BC3", Old3, New3, 16},
                             {"BC4", Old4, DecodeBC4Neon, 4}, {"BC5", Old5, DecodeBC5Neon, 8}};
int main(int argc, char**) {
  std::mt19937 rng(0xBA5E);
  if (argc == 1) {
    for (unsigned i = 0; i < 1000000; ++i) {
      std::array<uint8_t, 17> b;
      for (auto& v : b) v = uint8_t(rng());
      auto* block = b.data() + (i & 1);
      if (i % 7 == 0) block[1] = block[0];
      if (i % 11 == 0) block[9] = block[8];
      if (i % 13 == 0) std::memset(block + 2, 0xff, 6);
      if (i % 17 == 0) std::memset(block + 2, 0, 6);
      for (const auto& c : cases) {
        std::array<uint8_t, 256> a, z;
        a.fill(0xa5); z = a;
        const size_t pitch = c.row + (i % 3 == 0 ? 0 : rng() % 32), offset = rng() % 16;
        c.old(block, a.data() + offset, pitch);
        c.next(block, z.data() + offset, pitch);
        assert(a == z);
      }
    }
    std::puts("PASS 4 x 1,000,000 blocks");
    return 0;
  }
  constexpr size_t n = 1u << 20;
  std::vector<uint8_t> input(n * 16), output(n * 64);
  for (auto& v : input) v = uint8_t(rng());
  for (const auto& c : cases) {
    double times[2][7]; uint64_t sums[2]{};
    for (unsigned trial = 0; trial < 7; ++trial) {
      for (unsigned k = 0; k < 2; ++k) {
        const unsigned mode = (trial + k) & 1;
        const auto fn = mode ? c.next : c.old;
        const auto start = std::chrono::steady_clock::now();
        for (size_t i = 0; i < n; ++i) fn(input.data() + i * 16, output.data() + i * c.row * 4, c.row);
        const auto end = std::chrono::steady_clock::now();
        times[mode][trial] = std::chrono::duration<double, std::milli>(end - start).count();
        uint64_t sum = 0;
        for (size_t i = 0; i < n * c.row * 4; ++i) sum += output[i];
        sums[mode] = sum;
      }
      assert(sums[0] == sums[1]);
    }
    for (auto& t : times) std::sort(t, t + 7);
    std::printf("%s: %.3f -> %.3f ms (%+.1f%%), checksum %llu\n", c.name, times[0][3], times[1][3],
                (times[1][3] / times[0][3] - 1) * 100, (unsigned long long)sums[0]);
  }
}
