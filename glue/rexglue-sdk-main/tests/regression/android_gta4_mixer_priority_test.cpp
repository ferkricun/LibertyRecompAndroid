#include "android_gta4_mixer_priority.h"
#include <cassert>
#include <cstdio>
using namespace rex::system;
int main() {
  assert(IsAndroidGta4Mixer(0x545407F2u, 0x821909D0u, true));
  assert(!IsAndroidGta4Mixer(0x545407F2u, 0x821909D0u, false));
  assert(!IsAndroidGta4Mixer(0x545407F3u, 0x821909D0u, true));
  assert(!IsAndroidGta4Mixer(0, 0x821909D0u, true));
  assert(!IsAndroidGta4Mixer(0x545407F2u, 0x821909D4u, true));
  assert(!IsAndroidGta4Mixer(0x545407F2u, 0x82A21600u, true));
  for (int nice = -20; nice <= 19; ++nice) {
    assert(AndroidGta4MixerNice(nice, false) == nice);
    assert(AndroidGta4MixerNice(nice, true) == (nice > -10 ? -10 : nice));
  }
  puts("Exact title/entry routing and all 40 Linux nice values passed");
}
