#include "native_vertex_conversion_retention.h"
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

using rex::graphics::gta4_native::FinishNativeVertexUpload;
struct Conversion { unsigned key; std::vector<uint8_t> payload; };
struct Allocation { uint64_t buffer, offset; uint8_t* mapping; const uint8_t* host_data; };
int main() {
  std::mt19937 rng(24697);
  unsigned dropped = 0, retained = 0;
  for (unsigned trial = 0; trial < 100000; ++trial) {
    std::vector<Conversion> entries;
    const unsigned count = 1 + rng() % 8, selected = rng() % count;
    for (unsigned i = 0; i < count; ++i)
      entries.push_back({i, std::vector<uint8_t>(1 + rng() % 512, uint8_t(i + trial))});
    std::vector<Conversion> before = entries;
    std::vector<uint8_t> staging = entries[selected].payload;
    Allocation a{17, 256, staging.data(), entries[selected].payload.data()};
    const bool persistent = (rng() & 1) != 0;
    unsigned calls = 0;
    FinishNativeVertexUpload(entries, &entries[selected], a, persistent,
        [&](const Conversion& e) { ++calls; assert(e.key == selected); assert(e.payload == staging); });
    assert(!a.host_data && a.buffer == 17 && a.offset == 256 && a.mapping == staging.data());
    assert(staging == before[selected].payload);
    assert(calls == unsigned(persistent));
    if (persistent) { before.erase(before.begin() + selected); ++dropped; }
    else ++retained;
    assert(entries.size() == before.size());
    for (size_t i = 0; i < entries.size(); ++i) {
      assert(entries[i].key == before[i].key);
      assert(entries[i].payload == before[i].payload);
    }
  }
  std::vector<Conversion> empty;
  Allocation a{1, 0, nullptr, nullptr};
  FinishNativeVertexUpload(empty, static_cast<const Conversion*>(nullptr), a, true,
                           [](const Conversion&) { assert(false); });
  std::printf("dropped=%u retained=%u\n", dropped, retained);
}
