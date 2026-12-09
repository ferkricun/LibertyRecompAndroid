#include "native_working_set.h"

#include <cassert>
#include <cstdio>
#include <random>

using namespace rex::graphics::gta4_native;

template <size_t Stages>
void Check(unsigned seed) {
  NativeDescriptorWorkingSet<Stages, false> reference;
  NativeDescriptorWorkingSet<Stages, true> candidate;
  std::mt19937_64 rng(seed);
  unsigned successful = 0, failed = 0, low_diversity = 0, high_diversity = 0;
  for (uint64_t frame = 1; frame <= 1000; ++frame) {
    const uint32_t image_capacity = frame % 5 ? 128 : 2 + rng() % 32;
    const uint32_t sampler_capacity = frame % 3 ? 128 : 2 + rng() % 32;
    const uint32_t pages = frame % 7 ? 8 : 1;
    assert(reference.Begin(image_capacity, sampler_capacity, pages, frame - 1));
    assert(candidate.Begin(image_capacity, sampler_capacity, pages, frame - 1));
    for (unsigned draw = 0; draw < 200; ++draw) {
      std::array<uint64_t, Stages> images{}, samplers{};
      for (size_t stage = 0; stage < Stages; ++stage) {
        if (rng() % 4 == 0) continue;
        images[stage] = 1 + rng() % (frame % 2 ? 16 : 512);
        if (rng() % 5 != 0) samplers[stage] = frame % 3 ? 1 + rng() % 100 : 1 + stage % 4;
      }
      const auto a = reference.Assign(images, samplers);
      const auto b = candidate.Assign(images, samplers);
      assert(bool(a) == bool(b));
      assert(reference.page_count() == candidate.page_count());
      if (a) {
        ++successful;
        assert(a->page == b->page && a->images == b->images && a->samplers == b->samplers);
        const auto& p = candidate.page(b->page);
        if (p.sampler_lookup.size() <= 64) ++low_diversity; else ++high_diversity;
        for (size_t i = 0; i < Stages; ++i) {
          assert(p.images.at(b->images[i]) == images[i]);
          assert(p.samplers.at(b->samplers[i]) == samplers[i]);
        }
      } else {
        ++failed;
      }
      for (size_t page = 0; page < reference.page_count(); ++page) {
        const auto& p = reference.page(page);
        const auto& q = candidate.page(page);
        assert(p.images == q.images && p.samplers == q.samplers);
        assert(p.image_free_cursor == q.image_free_cursor && p.sampler_free_cursor == q.sampler_free_cursor);
        assert(p.image_lookup.size() == q.image_lookup.size());
        assert(p.sampler_lookup.size() == q.sampler_lookup.size());
      }
    }
    assert(reference.MarkSubmitted(frame) && candidate.MarkSubmitted(frame));
    assert(!reference.Begin(128, 128, 8, frame - 1));
    assert(!candidate.Begin(128, 128, 8, frame - 1));
  }
  assert(successful && failed && low_diversity && high_diversity);
  std::printf("%zu stages: %u successful, %u rejected, %u low-diversity, %u high-diversity\n",
              Stages, successful, failed, low_diversity, high_diversity);
}

int main() {
  Check<1>(123);
  Check<16>(456);
  Check<32>(789);
}
