#include "stateful_constant_state.h"
#include <cassert>
#include <random>
#include <vector>
using namespace rex::graphics::gta4_native;
int main() {
  constexpr size_t size = 256;
  auto hash = [](std::span<const uint8_t> bytes) {
    uint64_t h = 14695981039346656037ull;
    for (auto byte : bytes) h = (h ^ byte) * 1099511628211ull;
    return h;
  };
  std::mt19937 rng(241);
  for (bool consume : {false, true}) {
    AuthoritativeConstantState owning(size), status(size);
    for (unsigned trial = 0; trial < 50000; ++trial) {
      ConstantPayloadDelta delta;
      if (trial % 101 == 1) {
        std::vector<uint8_t> bytes(size);
        for (auto& v : bytes) v = uint8_t(rng());
        assert(CaptureCompleteConstantSnapshot(bytes, delta));
      } else if (trial % 5 != 0) {
        uint32_t offset = rng() % size;
        uint32_t count = 1 + rng() % (size - offset);
        delta.ranges.push_back({offset, 0, count});
        delta.payload.resize(count);
        for (size_t i = 0; i < count; ++i)
          delta.payload[i] = trial % 3 == 0 ? owning.canonical()[offset+i] : uint8_t(rng());
        if (trial % 17 == 0) delta.ranges[0].byte_count = size + 1;
      }
      auto a = owning.Apply(delta, hash, consume);
      const auto b = ValidateConstantPayloadDelta(delta, size)
          ? status.ApplyPrevalidated(delta, hash, consume)
          : status.ApplyStatusOnly(delta, hash, consume);
      assert(a.status == b.status && a.changed == b.changed);
      assert(owning.canonical() == status.canonical());
      assert(owning.initialized() == status.initialized());
      assert(a.version == owning.current_version());
      if (a.version) {
        assert(status.current_version());
        assert(a.version->token == status.current_version()->token);
        assert(a.version->content_hash == status.current_version()->content_hash);
        assert(a.version->deferred_ancestor_count == status.current_version()->deferred_ancestor_count);
        assert(a.version.use_count() == status.current_version().use_count() + 1);
      }
    }
    AuthoritativeConstantState exhausted(size, {UINT64_MAX, UINT64_MAX});
    ConstantPayloadDelta complete;
    assert(CaptureCompleteConstantSnapshot(std::vector<uint8_t>(size, 1), complete));
    auto before = exhausted.canonical();
    auto outcome = exhausted.ApplyPrevalidated(complete, hash, consume);
    assert(outcome.status == ConstantApplyStatus::kVersionSpaceExhausted);
    assert(!exhausted.initialized() && exhausted.canonical() == before);
  }
}
