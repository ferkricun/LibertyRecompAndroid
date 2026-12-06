#include <cassert>
#include <cmath>
#include <limits>
#include "gta4_population_policy.h"
#include "gta4_streaming_policy.h"
using namespace gta4;
int main() {
  auto near = [](double a, double b) { return std::abs(a-b) < 1e-6; };
  assert(near(population::AndroidAmbientScale(.4,1.,true),.4));
  assert(near(population::AndroidAmbientScale(.4,.95,true),.4));
  assert(near(population::AndroidAmbientScale(.4,.875,true),.34));
  assert(near(population::AndroidAmbientScale(.4,.8,true),.28));
  assert(near(population::AndroidAmbientScale(.4,.1,true),.28));
  assert(near(population::AndroidAmbientScale(.4,.8,false),.4));
  assert(near(population::AndroidAmbientScale(.4,NAN,true),.4));
  assert(population::ScaleMultiplier(0.f,.28)==0.f);
  assert(population::ScaleMultiplier(-1.f,.28)==-1.f);
  assert(population::ScaleMultiplier(1.f,.28)>0.f);
  using streaming::CongestionLimitedMargin;
  assert(near(CongestionLimitedMargin(50,200,0,256),200));
  assert(near(CongestionLimitedMargin(50,200,128,256),200));
  assert(near(CongestionLimitedMargin(50,200,192,256),125));
  assert(near(CongestionLimitedMargin(50,200,256,256),50));
  assert(near(CongestionLimitedMargin(50,200,300,256),50));
  assert(near(CongestionLimitedMargin(50,200,0,0),50));
  assert(near(CongestionLimitedMargin(50,30,1,256),50));
  assert(near(CongestionLimitedMargin(50,NAN,1,256),50));
}
