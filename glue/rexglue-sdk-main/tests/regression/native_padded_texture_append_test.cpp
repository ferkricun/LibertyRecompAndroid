#include "native_linear_texture_append.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

using rex::graphics::gta4_native::TryAppendLinearTexture;
using Buffer = std::vector<uint8_t>;
static void Old(Buffer& out, const Buffer& src, size_t w, size_t h, size_t d,
                size_t x, size_t y, size_t pitch, size_t sh, size_t b) {
  const size_t off = out.size();
  out.resize(off + w * h * d * b);
  for (size_t z = 0; z < d; ++z)
    for (size_t i = 0; i < h; ++i)
      std::memcpy(out.data() + off + (z * h + i) * w * b,
                  src.data() + ((z * sh + y + i) * pitch + x) * b, w * b);
}
int main(int argc, char**) {
  std::mt19937 rng(17);
  size_t accepted = 0, rejected = 0;
  for (int t = 0; t < 50000; ++t) {
    const unsigned w = 1 + rng() % 96, h = 1 + rng() % 32, d = 1 + rng() % 4;
    const unsigned b = 1 + rng() % 16, x = t % 3 ? rng() % 8 : 0, y = rng() % 8;
    const unsigned pitch = w + x + (t % 3 ? rng() % 8 : 0), sh = h + y + rng() % 8;
    const size_t bytes = size_t(w) * h * d * b;
    Buffer src(size_t(pitch) * sh * d * b);
    for (auto& v : src) v = uint8_t(rng());
    Buffer a(t % 2 ? 0 : 13, 5), expected = a, before = a;
    if (t % 5) a.reserve(a.size() + bytes);
    const bool contiguous = !x && !y && pitch == w && sh == h;
    const bool should_append = contiguous ||
        (size_t(w) * b * (pitch == w ? h : 1) >= 256 &&
         (a.empty() || a.capacity() >= a.size() + bytes));
    Old(expected, src, w, h, d, x, y, pitch, sh, b);
    const bool ok = TryAppendLinearTexture(a, a.size(), bytes, src.data(), w, h, d,
                                           x, y, pitch, sh, w, h, b);
    assert(ok == should_append);
    assert(a == (ok ? expected : before));
    if (ok) ++accepted; else ++rejected;
    const auto prior = a;
    assert(!TryAppendLinearTexture(a, a.size(), bytes, src.data(), w, h, d,
                                   x, y, pitch, sh, w + 1, h, b));
    assert(!TryAppendLinearTexture(a, a.size(), bytes, src.data(), w, h, d,
                                   pitch, y, pitch, sh, w, h, b));
    assert(!TryAppendLinearTexture(a, a.size(), bytes - 1, src.data(), w, h, d,
                                   x, y, pitch, sh, w, h, b));
    assert(a == prior);
  }
  Buffer empty;
  uint8_t dummy = 0;
  assert(!TryAppendLinearTexture(empty, 0, 256 * 65536ull, &dummy, 256, 1, 65536,
                                 0, 0, 65536, 65536, 256, 1, 1));
  std::printf("accepted=%zu rejected=%zu\n", accepted, rejected);
  if (argc < 2) return 0;
  for (int w : {64, 128, 256, 512, 1024}) {
    const size_t h = w, b = 4, pitch = w + 16, bytes = size_t(w) * h * b;
    Buffer src(pitch * h * b), v;
    for (auto& byte : src) byte = uint8_t(rng());
    v.reserve(bytes);
    const int n = std::max(100, 200000000 / (w * w * 4));
    double times[2][7]{};
    for (int t = 0; t < 7; ++t) {
      uint64_t sums[2]{};
      for (int j = 0; j < 2; ++j) {
        const int mode = (j + t) % 2;
        auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < n; ++i) {
          v.clear();
          if (mode) {
            assert(TryAppendLinearTexture(v, 0, bytes, src.data(), w, h, 1,
                                          0, 0, pitch, h, w, h, b));
          } else Old(v, src, w, h, 1, 0, 0, pitch, h, b);
          sums[mode] += v[i % v.size()] + v.back();
        }
        times[mode][t] = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start).count();
      }
      assert(sums[0] == sums[1]);
    }
    for (auto& t : times) std::sort(t, t + 7);
    std::printf("%d: %.3f / %.3f ms\n", w, times[0][3], times[1][3]);
  }
}
