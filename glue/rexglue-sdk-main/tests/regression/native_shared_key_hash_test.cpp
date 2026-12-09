#include "native_immutable_bindings.h"
#include <cassert>
#include <cstdio>
#include <random>
#include <unordered_map>

using namespace rex::graphics::gta4_native;

template <size_t Stages>
void Test() {
  using Key = SharedConstantSemanticKey<Stages>;
  constexpr size_t bytes = NativeSharedKeyContiguousBytes<Stages>();
  const auto old_hash = [](const Key& key) {
    const auto words = NativeSharedKeyWords(key);
    return XXH3_64bits(words.data(), sizeof(words));
  };
  const Key original{};
  if constexpr (bytes != 0) {
    // Verify that every bit of the contiguous span belongs to a semantic
    // field. The actual key uses only unsigned integral members and arrays.
    assert(HashNativeSharedKey(original) == XXH3_64bits(&original, bytes));
    const auto original_words = NativeSharedKeyWords(original);
    for (size_t bit = 0; bit < bytes * 8; ++bit) {
      Key changed = original;
      auto* raw = reinterpret_cast<unsigned char*>(&changed);
      raw[bit / 8] ^= static_cast<unsigned char>(1u << (bit % 8));
      assert(!(changed == original));
      assert(NativeSharedKeyWords(changed) != original_words);
    }
  }
  struct Hash {
    size_t operator()(const Key& key) const { return size_t(HashNativeSharedKey(key)); }
  };
  std::unordered_map<Key, unsigned, Hash> map;
  std::mt19937_64 rng(99 + Stages);
  for (unsigned i = 0; i < 100000; ++i) {
    Key a{};
    a.texture_descriptor_indices[rng() % Stages] = uint32_t(rng());
    a.sampler_descriptor_indices[rng() % Stages] = uint32_t(rng());
    a.sampler_lod_bias_bits[rng() % Stages] = uint32_t(rng());
    a.boolean_version = {rng(), rng()};
    a.environmental_sequence = rng();
    a.environmental_data_hash = rng();
    a.image_descriptor_epoch = rng();
    a.width = uint32_t(rng());
    a.height = uint32_t(rng());
    a.alpha_reference_bits = uint32_t(rng());
    a.descriptor_backend = uint8_t(rng());
    a.split_postfx_applied = uint8_t(rng());
    a.clip_plane_bits[rng() % 4] = uint32_t(rng());
    Key b = a;
    if constexpr (bytes != 0) {
      auto* raw = reinterpret_cast<unsigned char*>(&b);
      for (size_t j = bytes; j < sizeof(Key); ++j) raw[j] = uint8_t(rng());
      assert(HashNativeSharedKey(a) == XXH3_64bits(&a, bytes));
    } else {
      assert(HashNativeSharedKey(a) == old_hash(a));
    }
    assert(a == b);
    assert(HashNativeSharedKey(a) == HashNativeSharedKey(b));
    map.insert_or_assign(a, i);
    assert(map.at(b) == i);
    b.descriptor_page ^= 1;
    assert(!(a == b));
    if ((i & 1023) == 1023) map.clear();
  }
  std::printf("%zu stages: %zu contiguous bytes, 100000 key checks\n", Stages, bytes);
}

int main() {
  Test<1>();
  Test<15>();
  Test<16>();
  Test<32>();
}
