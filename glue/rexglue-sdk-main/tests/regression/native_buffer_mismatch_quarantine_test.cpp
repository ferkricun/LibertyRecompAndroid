#include "native_buffer_mismatch_quarantine.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <random>
using rex::graphics::gta4_native::NativeBufferMismatchQuarantine;
int main() {
  NativeBufferMismatchQuarantine q;
  assert(!q.RequiresFullValidation(1, 100, 10));
  assert(!q.TryIsolate(0, 100, 10));
  assert(!q.TryIsolate(1, 100, 0));
  assert(!q.TryIsolate(1, UINT32_MAX, 2));
  assert(q.TryIsolate(1, 100, 10));
  assert(q.RequiresFullValidation(1, 200, 1));
  assert(q.RequiresFullValidation(2, 99, 2));
  assert(q.RequiresFullValidation(2, 109, 1));
  assert(!q.RequiresFullValidation(2, 110, 1));
  assert(!q.RequiresFullValidation(2, 90, 10));
  assert(!q.TryIsolate(2, 200, 10));
  assert(q.RequiresFullValidation(1, 100, 10));
  assert(!q.RequiresFullValidation(2, 200, 10));
  NativeBufferMismatchQuarantine edge;
  assert(edge.TryIsolate(3, UINT32_MAX, 1));
  assert(edge.RequiresFullValidation(4, UINT32_MAX, 1));
  assert(!edge.RequiresFullValidation(4, UINT32_MAX-1, 1));
  std::mt19937 rng(1729);
  for (unsigned i=0; i<1000000; ++i) {
    const uint32_t begin = rng(), len = 1 + rng()%65536;
    if (uint64_t(begin)+len > (uint64_t{1}<<32)) continue;
    const uint32_t address = i%2 ? uint32_t(begin + rng()%len) : rng();
    const uint32_t size = rng()%65536;
    const uint32_t handle = 1+rng()%4;
    NativeBufferMismatchQuarantine item;
    assert(item.TryIsolate(1, begin, len));
    bool expected = handle==1;
    if (size) {
      const uint64_t lo = address > begin ? address : begin;
      const uint64_t hi = uint64_t(address)+size < uint64_t(begin)+len ?
          uint64_t(address)+size : uint64_t(begin)+len;
      expected |= lo<hi;
    }
    assert(item.RequiresFullValidation(handle,address,size)==expected);
    assert(!item.TryIsolate(2,address,size));
  }
  std::puts("quarantine boundary and randomized interval checks passed");
}
