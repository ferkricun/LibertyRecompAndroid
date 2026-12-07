#include "native_tiled_3d_row.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>
using namespace rex::graphics::gta4_native;

// Original texture_util::GetTiledOffset3D, with the alignment helper inlined.
[[gnu::noinline]] static int32_t Original(int32_t x, int32_t y, int32_t z, uint32_t pitch,
                                          uint32_t height, uint32_t bytes_per_block_log2) {
  pitch = (pitch + 31) & ~31u;
  height = (height + 31) & ~31u;
  int32_t macro_outer = ((y >> 4) + (z >> 2) * int32_t(height >> 4)) * int32_t(pitch >> 5);
  int32_t macro = ((((x >> 5) + macro_outer) << (bytes_per_block_log2 + 6)) & 0xFFFFFFF) << 1;
  int32_t micro = (((x & 7) + ((y & 6) << 2)) << (bytes_per_block_log2 + 6)) >> 6;
  int32_t offset_outer = ((y >> 3) + (z >> 2)) & 1;
  int32_t offset1 = offset_outer + ((((x >> 3) + (offset_outer << 1)) & 3) << 1);
  int32_t offset2 = ((macro + (micro & ~15)) << 1) + (micro & 15) +
                    ((z & 3) << (bytes_per_block_log2 + 6)) + ((y & 1) << 4);
  int32_t address = (offset1 & 1) << 3;
  address += (offset2 >> 6) & 7;
  address <<= 3;
  address += offset1 & ~1;
  address <<= 2;
  address += offset2 & ~511;
  address <<= 3;
  address += offset2 & 63;
  return address;
}

static void Check() {
  uint64_t checked = 0;
  for (uint32_t log2 = 1; log2 <= 4; ++log2)
    for (uint32_t pitch : {31u, 32u, 33u, 64u, 129u})
      for (uint32_t height : {31u, 32u, 33u, 64u, 129u})
        for (uint32_t z = 0; z < 12; ++z)
          for (uint32_t y = 0; y < 64; ++y) {
            NativeTiled3DRow row(0, 96, y, z, pitch, height, log2);
            assert(row.valid());
            for (uint32_t x = 0; x < 96; ++x) {
              assert(row.Offset(x) == Original(x, y, z, pitch, height, log2));
              ++checked;
            }
          }
  std::mt19937 rng(0x3d);
  for (unsigned i = 0; i < 200000; ++i) {
    const uint32_t log2 = 1 + rng() % 4, pitch = 1 + rng() % 2048, height = 1 + rng() % 2048;
    const uint32_t y = rng() % 4096, z = rng() % 512, x = rng() % 4096, width = 1 + rng() % 96;
    NativeTiled3DRow row(x, width, y, z, pitch, height, log2);
    if (!row.valid()) continue;
    for (uint32_t j = x; j < x + width; ++j) {
      assert(row.Offset(j) == Original(j, y, z, pitch, height, log2));
      ++checked;
    }
  }
  for (uint32_t log2 = 1; log2 <= 4; ++log2) {
    const uint32_t last_x = ((uint32_t(INT32_MAX) + 1) >> (log2 + 11)) * 32 - 1;
    NativeTiled3DRow row(last_x - 31, 32, 7, 3, 32, 32, log2);
    assert(row.valid());
    for (uint32_t x = last_x - 31; x <= last_x; ++x) {
      assert(row.Offset(x) == Original(x, 7, 3, 32, 32, log2));
      ++checked;
    }
    assert(!NativeTiled3DRow(last_x, 2, 7, 3, 32, 32, log2).valid());
  }
  assert(!NativeTiled3DRow(0, 1, 0, 0, 32, 32, 0).valid());
  assert(!NativeTiled3DRow(0, 1, 0, 0, 32, 32, 5).valid());
  assert(!NativeTiled3DRow(0, 0, 0, 0, 32, 32, 1).valid());
  assert(!NativeTiled3DRow(0, 1, 0, 0, 0, 32, 1).valid());
  assert(!NativeTiled3DRow(0, 1, INT32_MAX, INT32_MAX, UINT32_MAX - 31, UINT32_MAX - 31, 4).valid());
  assert(!NativeTiled3DRow(UINT32_MAX, 2, 0, 0, 32, 32, 4).valid());
  printf("PASS %llu exact offsets\n", static_cast<unsigned long long>(checked));
}

static double Bench(bool fast, uint64_t& sum) {
  const auto start = std::chrono::steady_clock::now();
  sum = 0;
  for (unsigned repeat = 0; repeat < 8; ++repeat)
    for (uint32_t log2 = 1; log2 <= 4; ++log2)
      for (uint32_t z = 0; z < 32; ++z)
        for (uint32_t y = 0; y < 64; ++y) {
          if (fast) {
            NativeTiled3DRow row(3, 128, y, z, 160, 64, log2);
            assert(row.valid());
            for (uint32_t x = 3; x < 131; ++x) sum += row.Offset(x);
          } else {
            for (uint32_t x = 3; x < 131; ++x) sum += Original(x, y, z, 160, 64, log2);
          }
        }
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

int main(int argc, char**) {
  Check();
  if (argc == 1) return 0;
  double t[2][7];
  uint64_t sums[2];
  for (unsigned r = 0; r < 7; ++r) {
    for (unsigned k = 0; k < 2; ++k) {
      const unsigned mode = (r + k) & 1;
      t[mode][r] = Bench(mode, sums[mode]);
    }
    assert(sums[0] == sums[1]);
  }
  for (auto& a : t) std::sort(a, a + 7);
  printf("original %.3f ms, row %.3f ms, reduction %.1f%%, checksum %llu\n",
         t[0][3], t[1][3], 100 * (1 - t[1][3] / t[0][3]),
         static_cast<unsigned long long>(sums[0]));
}
