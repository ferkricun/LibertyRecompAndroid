#include "android_hint_thermal_policy.h"
#include <cassert>
#include <limits>
#include <cstdio>
using gta4::android_power::ThermalHintGate;
int main() {
  const float nan = std::numeric_limits<float>::quiet_NaN();
  ThermalHintGate g;
  assert(!g.Update(true, -1, nan));
  assert(g.Update(true, 2, nan));
  assert(g.Update(true, -1, nan));
  assert(g.Update(true, 1, .7f));
  assert(g.Update(true, 1, .8f));
  assert(g.Update(true, 0, .7f));
  assert(g.Update(true, 0, .7f));
  assert(!g.Update(true, 0, .7f));
  assert(g.Update(true, 0, .9f));
  assert(g.Update(true, 3, .2f));
  assert(!g.Update(false, 3, 1.f));
  assert(g.Update(true, -1, 1.f));
  assert(g.Update(true, -1, .75f));
  assert(g.Update(true, -1, .75f));
  assert(!g.Update(true, -1, .75f));
  assert(g.Update(true, 2, -.1f));
  assert(g.Update(true, -1, std::numeric_limits<float>::infinity()));
  assert(g.Update(true, 0, nan));
  assert(g.Update(true, 0, nan));
  assert(!g.Update(true, 0, nan));
  std::puts("thermal gate transitions passed");
}
