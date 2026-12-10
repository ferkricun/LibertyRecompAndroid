#include "native_descriptor_image_runs.h"
#include <cassert>
#include <cstdio>
#include <random>
#include <tuple>
#include <vector>

using namespace rex::graphics::gta4_native;
struct Image { uint64_t generation; std::array<uint64_t, 4> views; };
struct Sampler { uint64_t generation, sampler; };
using Run = std::tuple<uint32_t, uint32_t, uint32_t>;

// Exact old transition order, including the final flush in binding order.
template <typename Emit>
void OriginalImages(const Image* current, const Image* published,
                    size_t published_size, uint32_t count, Emit&& emit) {
  std::array<uint32_t, 4> first{};
  uint32_t open = 0;
  for (uint32_t i = 0; i < count; ++i) {
    uint32_t changed = 15;
    if (i < published_size && current[i].generation == published[i].generation) {
      changed = uint32_t(current[i].views[0] != published[i].views[0]) |
                (uint32_t(current[i].views[1] != published[i].views[1]) << 1) |
                (uint32_t(current[i].views[2] != published[i].views[2]) << 2) |
                (uint32_t(current[i].views[3] != published[i].views[3]) << 3);
    }
    for (uint32_t transitions = open ^ changed; transitions; transitions &= transitions - 1) {
      const uint32_t d = std::countr_zero(transitions);
      if (open & (uint32_t{1} << d)) emit(d, first[d], i);
      else first[d] = i;
    }
    open = changed;
  }
  for (; open; open &= open - 1) {
    const uint32_t d = std::countr_zero(open);
    emit(d, first[d], count);
  }
}

template <typename Emit>
void OriginalSamplers(const Sampler* current, const Sampler* published,
                      size_t published_size, uint32_t count, Emit&& emit) {
  const auto changed = [&](uint32_t i) {
    return i >= published_size || published[i].generation != current[i].generation ||
           published[i].sampler != current[i].sampler;
  };
  for (uint32_t i = 0; i < count;) {
    if (!changed(i)) { ++i; continue; }
    const uint32_t first = i;
    do { ++i; } while (i < count && changed(i));
    emit(4, first, i);
  }
}

int main() {
  std::mt19937_64 rng(87014);
  std::vector<Run> a, b;
  for (unsigned trial = 0; trial < 100000; ++trial) {
    const uint32_t count = rng() % 257;
    const size_t published_count = rng() % 300;
    std::vector<Image> current(count), published(published_count);
    std::vector<Sampler> sc(count), sp(published_count);
    for (auto& p : published) p = {rng(), {rng(), rng(), rng(), rng()}};
    for (auto& p : sp) p = {rng(), rng()};
    for (uint32_t i = 0; i < count; ++i) {
      if (i < published_count) {
        current[i] = published[i]; sc[i] = sp[i];
      }
      if (rng() % 8 == 0) current[i].generation ^= 1;
      if (rng() % 8 == 0) sc[i].generation ^= 1;
      if (rng() % 8 == 0) sc[i].sampler ^= 1;
      for (auto& view : current[i].views) if (rng() % 8 == 0) view ^= 1;
    }
    if (trial % 5 == 0) {
      // Make an already-changed suffix cross into the unpublished tail.
      for (uint32_t i = count / 2; i < count; ++i) {
        current[i].generation ^= 1; sc[i].generation ^= 1;
      }
    }
    a.clear(); b.clear();
    auto old_emit = [&](uint32_t d, uint32_t first, uint32_t end) { a.emplace_back(d, first, end); };
    auto new_emit = [&](uint32_t d, uint32_t first, uint32_t end) { b.emplace_back(d, first, end); };
    OriginalImages(current.data(), published.data(), published_count, count, old_emit);
    NativeDescriptorImageChangedRuns(current.data(), published.data(), published_count, count, new_emit);
    assert(a == b);
    a.clear(); b.clear();
    OriginalSamplers(sc.data(), sp.data(), published_count, count, old_emit);
    NativeDescriptorSamplerChangedRuns(sc.data(), sp.data(), published_count, count, new_emit);
    assert(a == b);
  }
  // Unpublished inputs are not read by either scanner, even at uint32_t max.
  const auto count = UINT32_MAX;
  a.clear();
  NativeDescriptorImageChangedRuns<Image>(nullptr, nullptr, 0, count,
      [&](uint32_t d, uint32_t first, uint32_t end) { a.emplace_back(d, first, end); });
  assert(a.size() == 4);
  for (uint32_t d = 0; d < 4; ++d) assert(a[d] == Run(d, 0, count));
  a.clear();
  NativeDescriptorSamplerChangedRuns<Sampler>(nullptr, nullptr, 0, count,
      [&](uint32_t d, uint32_t first, uint32_t end) { a.emplace_back(d, first, end); });
  assert(a.size() == 1 && a[0] == Run(4, 0, count));
  std::puts("100000 exact image and sampler run comparisons passed");
}
