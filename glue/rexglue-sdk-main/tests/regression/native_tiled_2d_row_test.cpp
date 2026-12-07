#include "native_tiled_2d_row.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>

using rex::graphics::gta4_native::NativeTiled2DRow;

// Exact arithmetic of GetTiledOffset2D for the nonnegative, bounded inputs
// accepted by the fast path. Keep it out of line like the production call.
[[gnu::noinline]] static int32_t Original(int32_t x, int32_t y, uint32_t pitch, uint32_t log2) {
  pitch = (pitch + 31) & ~31u;
  int32_t macro = ((x >> 5) + (y >> 5) * int32_t(pitch >> 5)) << (log2 + 7);
  int32_t micro = ((x & 7) + ((y & 0xE) << 2)) << log2;
  int32_t offset = macro + ((micro & ~0xF) << 1) + (micro & 0xF) + ((y & 1) << 4);
  return ((offset & ~0x1FF) << 3) + ((y & 16) << 7) + ((offset & 0x1C0) << 2) +
         (((((y & 8) >> 2) + (x >> 3)) & 3) << 6) + (offset & 0x3F);
}

int main(int argc, char**) {
  std::mt19937 rng(19374);
  uint64_t count = 0;
  for (uint32_t log2 = 2; log2 <= 4; ++log2) {
    for (uint32_t y = 0; y < 128; ++y) {
      NativeTiled2DRow row(0, 256, y, 257, log2);
      assert(row.valid());
      for (uint32_t x = 0; x < 256; ++x) {
        assert(row.Offset(x) == Original(x, y, 257, log2)); ++count;
      }
    }
  }
  for (uint32_t trial = 0; trial < 100000; ++trial) {
    const uint32_t log2 = 2 + rng() % 3, pitch = 1 + rng() % 4096;
    const uint32_t y = rng() % 8192, first = rng() % 8192, width = 1 + rng() % 128;
    NativeTiled2DRow row(first, width, y, pitch, log2);
    if (!row.valid()) continue;
    for (uint32_t x = first; x < first + width; ++x) {
      assert(row.Offset(x) == Original(x, y, pitch, log2)); ++count;
    }
  }
  assert(!NativeTiled2DRow(0, 1, 0, 32, 0).valid());
  assert(!NativeTiled2DRow(0, 1, 0, 32, 1).valid());
  assert(!NativeTiled2DRow(0, 0, 0, 32, 2).valid());
  assert(!NativeTiled2DRow(UINT32_MAX, 1, 0, 32, 4).valid());
  assert(!NativeTiled2DRow(0, 1, INT32_MAX, 4096, 4).valid());
  assert(!NativeTiled2DRow(0, 1, 0, UINT32_MAX, 4).valid());
  std::printf("%llu exact tiled offsets\n", static_cast<unsigned long long>(count));
  if (argc < 2) return 0;
  for (int trial = 0; trial < 5; ++trial) {
    for (int pass = 0; pass < 2; ++pass) {
      const bool fast = (trial + pass) % 2;
      uint64_t sum = 0;
      auto start = std::chrono::steady_clock::now();
      for (uint32_t n = 0; n < 100; ++n) {
        for (uint32_t y = 0; y < 512; ++y) {
          NativeTiled2DRow row(0, 512, y, 512, 3);
          if (fast) {
            for (uint32_t x = 0; x < 512; ++x) sum += row.Offset(x);
          } else {
            for (uint32_t x = 0; x < 512; ++x) sum += Original(x, y, 512, 3);
          }
        }
      }
      auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
      std::printf("%s %.3f ms checksum %llu\n", fast ? "fast" : "old", ms, static_cast<unsigned long long>(sum));
    }
  }
}
