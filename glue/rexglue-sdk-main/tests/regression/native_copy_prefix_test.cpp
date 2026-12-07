#include "gta4_native_copy_prefix.h"
#include <algorithm>
#include <cassert>
#include <cstring>
#include <random>
#include <vector>
using namespace gta4::memory;

// Reference models the aligned generated loop's destination zeroing,
// vector copies, unsigned count and scratch register assignment.
static void Original(std::vector<uint8_t>& mem, uint64_t& dst, uint64_t& src,
                     uint64_t& size, uint64_t& r4) {
  while (uint32_t(size) >= 128) {
    if (uint32_t(size) > 1024) r4 = 1024;
    if (uint32_t(size) > 256) {
      r4 = 128;
      std::memset(mem.data() + (uint32_t(dst + 128) & ~127u), 0, 128);
    }
    size -= 128;
    for (unsigned i = 0; i < 128; i += 16)
      std::memcpy(mem.data() + uint32_t(dst) + i, mem.data() + uint32_t(src) + i, 16);
    dst += 128; src += 128;
  }
}
int main() {
  std::mt19937 rng(0x82A11940u);
  std::vector<uint8_t> initial(0x24000), reference, fast;
  for (auto& b : initial) b = uint8_t(rng());
  for (unsigned trial = 0; trial < 5000; ++trial) {
    uint64_t dst = 0x10000 + (rng() % 16) * 128;
    uint64_t src = 0x20000 + (rng() % 16) * 16;
    uint64_t size = 128 + rng() % 4096;
    if (trial < 7) size = 254 + trial;
    if (trial & 1) std::swap(dst, src), dst &= ~127ull, src &= ~15ull;
    uint64_t r4 = rng();
    if (trial % 5 == 0) { dst |= 0x123400000000ull; src |= 0x234500000000ull; size |= 0x345600000000ull; }
    auto rd = dst, rs = src, rn = size, rr4 = r4;
    reference = initial; fast = initial;
    Original(reference, rd, rs, rn, rr4);
    unsigned calls = 0;
    TryNativeCopyPrefix(dst, src, size, r4, [&](uint32_t d, uint32_t s, uint32_t n) {
      ++calls; std::memcpy(fast.data() + d, fast.data() + s, n);
    });
    assert(calls <= 1);
    if (calls) assert(uint32_t(size) >= 128 && uint32_t(size) < 256);
    Original(fast, dst, src, size, r4);
    assert(fast == reference && dst == rd && src == rs && size == rn && r4 == rr4);
  }
  assert(NativeCopyPrefixBytes(0x10000, 0x20000, 1024) == 896);
  assert(!NativeCopyPrefixBytes(0x10000, 0x10080, 1024));
  assert(!NativeCopyPrefixBytes(0x10004, 0x20000, 1024));
  assert(!NativeCopyPrefixBytes(0x10000, 0x20001, 1024));
  assert(!NativeCopyPrefixBytes(0x10000, 0xA0000000, 1024));
  assert(!NativeCopyPrefixBytes(0x10000, 0x7EFFFF80, 1024));
  assert(!NativeCopyPrefixBytes(0x10000, 0x20000, 255));
}
