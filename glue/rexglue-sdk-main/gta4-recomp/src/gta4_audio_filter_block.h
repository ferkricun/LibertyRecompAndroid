#pragma once

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>

namespace gta4::audio {

// Private guest stack words at offsets 96..128 and 144..176, plus all
// volatile FP registers touched by sub_829321A0. Preserve their bit patterns.
struct FilterBlockState {
  std::array<double, 14> f{};
  std::array<uint32_t, 21> stack{};
};

// Guest memory operations for the private stack become native local accesses.
// The eight-sample schedule, double FMA followed by single rounding, and the
// order of sample loads/stores are retained. No fast-math or implicit FMA.
template <bool A, bool B, typename Read, typename Write>
void RunFilterBlock(FilterBlockState& state, Read read, Write write) {
#if defined(__clang__)
#pragma clang fp contract(off)
#pragma clang fp reassociate(off)
#endif
  auto f = state.f;
  auto stack = state.stack;
  const auto load = [&](unsigned offset) {
    return double(std::bit_cast<float>(stack[(offset - 96) / 4]));
  };
  const auto store = [&](unsigned offset, double value) {
    stack[(offset - 96) / 4] = std::bit_cast<uint32_t>(float(value));
  };
  // First sample uses the exact original scratch-register schedule. Stage B
  // coefficients were loaded by the prologue or the preceding group reload.
  const auto first_a = [&] {
    f[12] = load(144);
    f[13] = load(164);
    f[13] = double(float(std::fma(f[0], f[12], f[13])));
    f[5] = load(156);
    f[3] = load(172);
    f[6] = load(160);
    f[1] = load(168);
    f[4] = double(float(f[13] * f[5]));
    f[12] = double(float(std::fma(f[13], f[12], f[3])));
    f[3] = load(148);
    f[2] = double(float(f[13] * f[6]));
    f[4] = double(float(std::fma(f[0], f[3], -f[4])));
    f[5] = double(float(f[12] * f[5]));
    f[6] = double(float(f[12] * f[6]));
    f[4] = double(float(f[4] + f[1]));
    store(164, f[4]);
    f[4] = load(152);
    f[0] = double(float(std::fma(f[0], f[4], -f[2])));
    store(168, f[0]);
    f[0] = f[12];
    f[12] = double(float(std::fma(f[13], f[3], -f[5])));
    f[5] = load(176);
    f[13] = double(float(std::fma(f[13], f[4], -f[6])));
    store(176, f[13]);
    f[12] = double(float(f[12] + f[5]));
    store(172, f[12]);
  };
  const auto first_b = [&] {
    f[13] = load(116);
    f[13] = double(float(std::fma(f[0], f[7], f[13])));
    f[12] = load(124);
    f[12] = double(float(std::fma(f[13], f[7], f[12])));
    f[6] = double(float(f[13] * f[10]));
    f[5] = double(float(f[13] * f[11]));
    f[10] = double(float(f[12] * f[10]));
    f[7] = double(float(std::fma(f[0], f[8], -f[6])));
    f[6] = load(120);
    f[0] = double(float(std::fma(f[0], f[9], -f[5])));
    store(120, f[0]);
    f[11] = double(float(f[12] * f[11]));
    f[0] = f[12];
    f[12] = double(float(std::fma(f[13], f[8], -f[10])));
    f[10] = load(128);
    f[7] = double(float(f[7] + f[6]));
    store(116, f[7]);
    f[13] = double(float(std::fma(f[13], f[9], -f[11])));
    store(128, f[13]);
    f[12] = double(float(f[12] + f[10]));
    store(124, f[12]);
  };
  // The next seven samples use an identical instruction sequence for both
  // stages, with the coefficient/state slots displaced by 48 bytes.
  const auto rest = [&]<unsigned C>() {
    f[12] = load(C);
    f[13] = load(C + 20);
    f[13] = double(float(std::fma(f[0], f[12], f[13])));
    f[5] = load(C + 28);
    f[9] = load(C + 12);
    f[8] = load(C + 16);
    f[11] = load(C + 4);
    f[10] = load(C + 8);
    f[12] = double(float(std::fma(f[13], f[12], f[5])));
    f[5] = load(C + 24);
    f[7] = double(float(f[13] * f[9]));
    f[6] = double(float(f[13] * f[8]));
    f[9] = double(float(f[12] * f[9]));
    f[7] = double(float(std::fma(f[0], f[11], -f[7])));
    f[0] = double(float(std::fma(f[0], f[10], -f[6])));
    store(C + 24, f[0]);
    f[8] = double(float(f[12] * f[8]));
    f[0] = f[12];
    f[12] = double(float(std::fma(f[13], f[11], -f[9])));
    f[11] = load(C + 32);
    f[7] = double(float(f[7] + f[5]));
    store(C + 20, f[7]);
    f[13] = double(float(std::fma(f[13], f[10], -f[8])));
    store(C + 32, f[13]);
    f[12] = double(float(f[12] + f[11]));
    store(C + 28, f[12]);
  };
  for (unsigned group = 0; group < 32; ++group) {
    if (group != 0) {
      f[11] = load(112);
      f[10] = load(108);
      f[9] = load(104);
      f[8] = load(100);
      f[7] = load(96);
    }
    const unsigned start = group * 8;
    f[0] = double(std::bit_cast<float>(read(start)));
    if constexpr (A) first_a();
    if constexpr (B) first_b();
    for (unsigned sample = start + 1; sample < start + 8; ++sample) {
      f[13] = f[0];
      f[0] = double(std::bit_cast<float>(read(sample)));
      write(sample - 1, std::bit_cast<uint32_t>(float(f[13])));
      if constexpr (A) rest.template operator()<144>();
      if constexpr (B) rest.template operator()<96>();
    }
    write(start + 7, std::bit_cast<uint32_t>(float(f[0])));
  }
  state.f = f;
  state.stack = stack;
}

// The stack must live in virtual RAM, never a physical alias. Audio samples
// can be in virtual RAM or a single physical alias window. Reject wraparound,
// MMIO, XEX ranges and overlap with the entire guest stack frame.
inline bool FilterBlockAddressDomain(uint32_t sp, uint64_t r11, uint64_t r10) {
  if (r10 != 32 || r11 < 8 || r11 > 0x100000000ull) return false;
  const uint64_t start = r11 - 8;
  const uint64_t end = start + 1024;
  const uint64_t stack_end = uint64_t(sp) + 240;
  if (sp < 0x10000 || stack_end > 0x7F000000ull || (sp & 3) || (start & 3)) return false;
  const bool virtual_ram = start >= 0x10000 && end <= 0x7F000000ull;
  const bool physical_ram = (start >= 0xA0000000ull && end <= 0xC0000000ull) ||
                            (start >= 0xC0000000ull && end <= 0xE0000000ull) ||
                            (start >= 0xE0000000ull && end <= 0xFFD00000ull);
  return (virtual_ram || physical_ram) && (end <= sp || start >= stack_end);
}

}  // namespace gta4::audio
