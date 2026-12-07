#include "native_texture_input_scan.h"
#include <array>
#include <cassert>
#include <random>
#include <unordered_map>
using namespace rex::graphics::gta4_native;
struct Resource {
  uint64_t generation = 0;
  mutable uint64_t recorder_input_scan_epoch = 0;
  const Resource* packed = nullptr;
};
int main() {
  std::array<Resource, 256> resources{};
  for (unsigned i = 0; i < resources.size(); ++i) {
    resources[i].generation = i / 2;  // Multiple objects may share a key.
    if (i && i % 3 == 0) resources[i].packed = &resources[i - 1];
    if (i > 3 && i % 7 == 0) resources[i].packed = &resources[i - 3];
  }
  NativeTextureInputScanEpoch epochs;
  std::unordered_map<uint64_t, uint32_t> reference, actual;
  std::mt19937 rng(9182);
  for (uint32_t scan = 1; scan <= 1000; ++scan) {
    uint32_t frame = scan / 2;  // Repeated frame numbers are legal.
    uint64_t epoch = epochs.Begin();
    assert(epoch == scan);
    size_t writes = 0;
    auto mark = [&](uint64_t generation) { actual[generation] = frame; ++writes; };
    for (unsigned i = 0; i < 4000; ++i) {
      const Resource* r = (rng() % 5) ? &resources[rng() % resources.size()] : nullptr;
      if (r) {
        reference[r->generation] = frame;
        if (r->packed) reference[r->packed->generation] = frame;
      }
      MarkNativeTextureInput(r, epoch, mark);
      if (r) MarkNativeTextureInput(r->packed, epoch, mark);
    }
    assert(reference == actual && writes <= resources.size());
    if (scan % 11 == 0) { reference.clear(); actual.clear(); }
    if (scan % 17 == 0) { // Fresh resource at reused address, new generation.
      resources[0] = Resource{uint64_t(10000 + scan), 0, nullptr};
    }
  }
  // Epoch zero always executes the original update, even with a stale stamp.
  size_t writes = 0;
  for (int i = 0; i < 100; ++i)
    MarkNativeTextureInput(&resources[1], 0, [&](uint64_t) { ++writes; });
  assert(writes == 100);
}
