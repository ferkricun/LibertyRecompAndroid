#include "native_linear_texture_rows.h"

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>

using rex::graphics::gta4_native::TryCopyLinearTextureRows;

static void Swap(uint8_t* dst, const uint8_t* src, size_t count, unsigned mode) {
  const unsigned unit = mode == 0 ? 1 : mode == 1 ? 2 : 4;
  for (size_t i = 0; i + unit <= count; i += unit)
    for (unsigned j = 0; j < unit; ++j)
      dst[i + j] = src[i + (mode == 3 ? (j ^ 2) : unit - 1 - j)];
}

int main() {
  std::mt19937 rng(19173);
  uint64_t blocks = 0, rows = 0;
  for (unsigned trial = 0; trial < 20000; ++trial) {
    const uint32_t w = 1 + rng() % 32, h = 1 + rng() % 16, d = 1 + rng() % 4;
    const uint32_t x = rng() % 5, y = rng() % 5;
    const uint32_t sp = x + w + rng() % 5, sh = y + h + rng() % 5;
    const uint32_t dp = w + rng() % 5, dh = h + rng() % 5;
    const uint32_t mode = rng() % 4, unit = mode == 0 ? 1 : mode == 1 ? 2 : 4;
    const uint32_t bytes = unit << (rng() % (unit == 4 ? 3 : unit == 2 ? 4 : 5));
    std::vector<uint8_t> src(size_t(sp) * sh * d * bytes);
    for (auto& b : src) b = uint8_t(rng());
    std::vector<uint8_t> expected(size_t(dp) * dh * d * bytes, 0xA5), actual = expected;
    for (uint32_t z = 0; z < d; ++z)
      for (uint32_t r = 0; r < h; ++r)
        for (uint32_t c = 0; c < w; ++c) {
          Swap(expected.data() + ((z * dh + r) * dp + c) * bytes,
               src.data() + ((z * sh + y + r) * sp + x + c) * bytes, bytes, mode);
          ++blocks;
        }
    assert(TryCopyLinearTextureRows(actual.data(), actual.size(), src.data(), w, h, d,
        x, y, sp, sh, dp, dh, bytes, unit, [&](auto* dst, auto* s, size_t n) {
          Swap(dst, s, n, mode); ++rows;
        }));
    assert(actual == expected);
  }
  auto reject = [](uint8_t*, const uint8_t*, size_t) { assert(false); };
  assert(!TryCopyLinearTextureRows(nullptr, 16, nullptr, 1, 1, 1, 0, 0, 1, 1, 1, 1, 1, 2, reject));
  assert(!TryCopyLinearTextureRows(nullptr, 15, nullptr, 4, 1, 1, 0, 0, 4, 1, 4, 1, 4, 4, reject));
  assert(!TryCopyLinearTextureRows(nullptr, SIZE_MAX, nullptr, 1, 1, 65536, 0, 0, 65536, 65536, 1, 1, 16, 4, reject));
  assert(!TryCopyLinearTextureRows(nullptr, 16, nullptr, 2, 1, 1, 1, 0, 2, 1, 2, 1, 4, 4, reject));
  std::printf("20000 layouts: %llu block calls vs %llu row calls; exact bytes and padding\n",
              static_cast<unsigned long long>(blocks), static_cast<unsigned long long>(rows));
}
