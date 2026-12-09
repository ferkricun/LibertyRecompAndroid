#include "context_touch_camera_boost.h"
#include <cassert>
#include <cmath>
#include <limits>
#include <random>
#include <cstdio>
using namespace gta4::input;
int main() {
  constexpr double ref=1.0/60.0;
  constexpr double gain=kGameplayTouchLookGain;
  assert(gain==648.0);
  assert(TouchCameraOverflow(100,1,gain,ref,ref,254)==0);
  assert(TouchCameraOverflow(-100,1,gain,ref,ref,255)==0);
  assert(TouchCameraOverflow(0,1,gain,ref,ref,255)==0);
  assert(TouchCameraOverflow(1,1,gain,ref,ref,255)>0);
  assert(TouchCameraOverflow(100,1,gain,ref,ref,255)>99);
  assert(TouchCameraOverflow(100000,1,gain,ref,ref,255)==180);
  assert(TouchCameraOverflow(-100000,1,gain,ref,ref,-255)==-180);
  assert(TouchCameraOverflow(std::numeric_limits<double>::infinity(),1,gain,ref,ref,255)==0);
  assert(TouchCameraOverflow(10,1,gain,0,ref,255)==0);
  std::mt19937 rng(376);
  for(int i=0;i<200000;++i){
    double delta=double(rng()%100000)/100.0;
    double sensitivity=0.05+double(rng()%3000)/1000.0;
    double seconds=1.0/double(15+rng()%106);
    double threshold=255.0*seconds/(gain*ref);
    double expected=std::clamp(delta*sensitivity-threshold,0.0,180.0);
    double pos=TouchCameraOverflow(delta,sensitivity,gain,seconds,ref,255);
    double neg=TouchCameraOverflow(-delta,sensitivity,gain,seconds,ref,-255);
    assert(pos==expected && neg==-expected);
    assert(TouchCameraOverflow(delta,sensitivity,gain,seconds,ref,0)==0);
  }
  std::puts("200000 signed overflow checks and saturation/cancel gates passed");
}
