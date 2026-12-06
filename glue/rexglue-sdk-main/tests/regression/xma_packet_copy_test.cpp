#include "xma_packet_copy.h"

#include <array>
#include <cassert>
#include <random>

using rex::audio::CopyResidentXmaFrame;

int main() {
  std::mt19937 random(1234);
  std::array<uint8_t, 2048> packet{};
  std::array<uint8_t, 4097 + 64> output{}, expected{};
  for (auto& value : packet) value = uint8_t(random());
  // Exercise every bit alignment, single-byte frames, full packet tails,
  // repeated reuse of dirty storage, and the FFmpeg padding guarantee.
  for (size_t offset = 0; offset < packet.size() * 8; offset += 7) {
    const size_t remaining = packet.size() * 8 - offset;
    for (size_t bits : {size_t(1), size_t(7), size_t(15), size_t(16),
                        size_t(127), remaining}) {
      if (bits > remaining) continue;
      output.fill(0xa5);
      expected.fill(0);
      const size_t prefix = offset & 7;
      const size_t bytes = (prefix + bits + 7) / 8;
      for (size_t i = 0; i < bits; ++i) {
        const uint8_t bit = (packet[(offset+i)/8] >> (7-(offset+i)%8)) & 1;
        expected[1+(prefix+i)/8] |= uint8_t(bit << (7-(prefix+i)%8));
      }
      assert(CopyResidentXmaFrame(packet, offset, bits, output, 64));
      for (size_t i = 0; i < 1 + bytes + 64; ++i) assert(output[i] == expected[i]);
      if (1 + bytes + 64 < output.size()) assert(output[1+bytes+64] == 0xa5);
    }
  }
  assert(!CopyResidentXmaFrame(packet, 0, 0, output, 64));
  assert(!CopyResidentXmaFrame(packet, packet.size()*8, 1, output, 64));
  assert(!CopyResidentXmaFrame(packet, SIZE_MAX, 1, output, 64));
  assert(!CopyResidentXmaFrame(packet, 0, 16, std::span(output).first(66), 64));
}
