#include "native_texture_payload_plan.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <limits>
#include <random>
#include <vector>

using rex::graphics::gta4_native::TryAccumulateTexturePayload;
using Bytes = std::vector<uint8_t>;
int main(int argc, char**) {
  std::mt19937 rng(7791);
  unsigned accepted = 0, rejected = 0;
  for (unsigned t = 0; t < 200000; ++t) {
    const size_t limit = rng() % 100000, align = size_t(1) << (rng() % 7);
    const size_t initial = rng() % 120000, bytes = rng() % 8192, layers = rng() % 32;
    size_t planned = initial;
    size_t reference = initial;
    bool ok = bytes && layers && initial <= limit;
    if (ok) for (size_t i = 0; i < layers; ++i) {
      reference = ((reference + align - 1) / align) * align + bytes;
      if (reference > limit) { ok = false; break; }
    }
    assert(TryAccumulateTexturePayload(planned, bytes, layers, align, limit) == ok);
    assert(planned == (ok ? reference : initial));
    if (ok) ++accepted; else ++rejected;
  }
  const size_t max = std::numeric_limits<size_t>::max();
  size_t total = 0;
  assert(TryAccumulateTexturePayload(total, max, 1, 16, max) && total == max);
  assert(!TryAccumulateTexturePayload(total, 1, 1, 16, max) && total == max);
  total = 0;
  assert(!TryAccumulateTexturePayload(total, max, 2, 16, max) && total == 0);
  assert(!TryAccumulateTexturePayload(total, 1, max, 16, max) && total == 0);
  assert(!TryAccumulateTexturePayload(total, 1, 1, 3, max) && total == 0);
  std::printf("200000 layouts: accepted=%u rejected=%u\n", accepted, rejected);
  if (argc < 2) return 0;
  for (size_t layers : {size_t(1), size_t(6)}) {
    for (size_t extent : {size_t(256), size_t(1024)}) {
      Bytes source(extent * extent * 4);
      for (auto& b : source) b = uint8_t(rng());
      std::vector<size_t> sizes;
      size_t plan = 0;
      for (size_t w = extent; w; w /= 2) {
        size_t n = w * w * 4;
        assert(TryAccumulateTexturePayload(plan, n, layers, 4, max));
        for (size_t l = 0; l < layers; ++l) sizes.push_back(n);
      }
      auto build = [&](bool reserve) {
        Bytes b;
        if (reserve) b.reserve(plan);
        for (size_t n : sizes) {
          size_t offset = b.size();
          b.resize(offset + n);
          std::memcpy(b.data() + offset, source.data(), n);
        }
        return b;
      };
      const auto a = build(false), b = build(true);
      assert(a == b && b.size() == plan);
      double times[2][5]{};
      const size_t repeats = std::max(size_t(8), size_t(100000000) / plan);
      for (unsigned t = 0; t < 5; ++t) {
        uint64_t checksum[2]{};
        for (unsigned j = 0; j < 2; ++j) {
          const unsigned mode = (j + t) % 2;
          auto start = std::chrono::steady_clock::now();
          for (size_t i = 0; i < repeats; ++i) {
            auto out = build(mode);
            checksum[mode] += out[i % out.size()] + out.back();
          }
          times[mode][t] = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        }
        assert(checksum[0] == checksum[1]);
      }
      for (auto& t : times) std::sort(t, t + 5);
      std::printf("extent=%zu layers=%zu bytes=%zu capacity=%zu/%zu ms=%.3f/%.3f\n",
                  extent, layers, plan, a.capacity(), b.capacity(), times[0][2], times[1][2]);
    }
  }
}
