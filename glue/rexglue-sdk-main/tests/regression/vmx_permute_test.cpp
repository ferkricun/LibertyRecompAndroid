#include <rex/ppc/intrinsics.h>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <random>

int main() {
  std::mt19937 rng(5183);
  alignas(16) uint8_t a[16], b[16], c[16], actual[16];
  for (unsigned trial=0; trial<16384; ++trial) {
    for (unsigned i=0;i<16;++i) {
      a[i]=uint8_t(rng()); b[i]=uint8_t(rng()); c[i]=uint8_t(trial+i);
    }
    const auto x=simde_mm_load_si128(reinterpret_cast<const simde__m128i*>(a));
    const auto y=simde_mm_load_si128(reinterpret_cast<const simde__m128i*>(b));
    const auto z=simde_mm_load_si128(reinterpret_cast<const simde__m128i*>(c));
    const auto actual_v=rex::ppc::simde_mm_perm_epi8_(x,y,z);
    simde_mm_store_si128(reinterpret_cast<simde__m128i*>(actual),actual_v);
    for (unsigned i=0;i<16;++i) {
      const unsigned lane=15-(c[i]&15);
      assert(actual[i]==((c[i]&16)?b[lane]:a[lane]));
    }
  }
}
