#include <cassert>
#include <cstdint>
#include "android_adaptive_quality.h"
#include "frame_constant_arena.h"
using namespace rex::graphics::gta4_native;
int main() {
  constexpr AndroidPassIntervals full{1,1,1};
  static_assert(AndroidAdaptiveIntervals(0,full).shadows == 1);
  static_assert(AndroidAdaptiveIntervals(1,full).environment == 2);
  static_assert(AndroidAdaptiveIntervals(2,full).water == 2);
  static_assert(AndroidAdaptiveIntervals(3,full).shadows == 2);
  static_assert(AndroidAdaptiveIntervals(4,full).shadows == 0);
  static_assert(AndroidAdaptiveIntervals(2,{0,4,0}).water == 0);
  static_assert(AndroidAdaptiveIntervals(2,{0,4,0}).environment == 4);
  static_assert(AndroidAdaptiveIntervals(2,{0,4,0}).shadows == 0);
  static_assert(AndroidNextQualityLevel(0,4,40,2,0,5) == 0);
  static_assert(AndroidNextQualityLevel(0,4,40,3,0,5) == 1);
  static_assert(AndroidNextQualityLevel(0,4,34.7,3,0,5) == 0);
  static_assert(AndroidNextQualityLevel(0,4,35.0,3,0,5) == 1);
  static_assert(AndroidNextQualityLevel(2,4,34.2,0,45,50) == 2);
  static_assert(AndroidNextQualityLevel(2,4,33.7,0,45,50) == 1);
  static_assert(AndroidNextQualityLevel(3,4,40,10,0,5) == 3);
  static_assert(AndroidNextQualityLevel(3,4,46,3,0,5) == 4);
  static_assert(AndroidNextQualityLevel(4,4,33,0,44,50) == 4);
  static_assert(AndroidNextQualityLevel(4,4,33,0,45,50) == 3);
  static_assert(AndroidNextQualityLevel(4,0,50,3,0,0) == 0);
  struct CollisionHash { size_t operator()(uint64_t) const { return 0; } };
  FrameGenerationMap<uint64_t,uint64_t,CollisionHash> collisions;
  for (uint64_t n=0;n<256;++n) {
    const auto result=collisions.Insert(n,n+7);
    assert(result.inserted && *result.value==n+7);
  }
  for (uint64_t n=0;n<256;++n) {
    const auto result=collisions.Insert(n,0);
    assert(!result.inserted && *result.value==n+7);
  }
  assert(collisions.size()==256 && collisions.ResetGeneration());
  for (uint64_t n=0;n<256;++n) assert(!collisions.Find(n));
  FrameGenerationMap<uint64_t,uint64_t> map;
  for (uint64_t generation=1;generation<32;++generation) {
    assert(map.ResetGeneration());
    for (uint64_t i=0;i<2048;++i) {
      const uint64_t key=(i<<32)|generation;
      assert(map.Insert(key,i+1).inserted);
      assert(!map.Insert(key,0).inserted);
      assert(*map.Find(key)==i+1);
    }
    assert(map.size()==2048);
  }
}
