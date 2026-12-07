#include "native_dirty_bit_runs.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <random>
#include <utility>
#include <vector>

using namespace rex::graphics::gta4_native::dirty_state_delta_internal;
using Range = std::pair<uint32_t, uint32_t>;
struct Span { unsigned word, first, count, element; bool reverse; };

int main() {
  std::mt19937_64 rng(0xf92a);
  std::vector<uint32_t> elements;
  std::vector<Range> reference, actual;
  for (unsigned trial = 0; trial < 250000; ++trial) {
    const unsigned size = 1 + rng() % 64;
    std::array<uint64_t, 5> words{};
    for (auto& word : words) {
      switch (trial % 5) {
        case 0: word = 0; break;
        case 1: word = ~uint64_t{0}; break;
        case 2: word = uint64_t{1} << (rng() % 64); break;
        case 3: word = rng() & rng() & rng(); break;
        default: word = rng(); break;
      }
    }
    elements.clear(); reference.clear(); actual.clear();
    uint64_t compact = 0;
    for (unsigned i = 0, n = rng() % 12; i < n; ++i) {
      const unsigned count = 1 + rng() % size;
      const Span span{unsigned(rng() % words.size()), unsigned(rng() % (65 - count)),
                      count, unsigned(rng() % (size - count + 1)), bool(rng() % 2)};
      compact |= CompactDirtySpan(words[span.word], span.first, span.count, span.element,
                                  span.reverse);
      for (unsigned b = 0; b < span.count; ++b)
        if ((words[span.word] >> (span.first + b)) & 1)
          elements.push_back(span.element + (span.reverse ? span.count - 1 - b : b));
    }
    std::sort(elements.begin(), elements.end());
    elements.erase(std::unique(elements.begin(), elements.end()), elements.end());
    for (auto element : elements) {
      if (!reference.empty() && element == reference.back().first + reference.back().second)
        ++reference.back().second;
      else reference.emplace_back(element, 1);
    }
    ForEachCompactDirtyRun(compact, [&](uint32_t first, uint32_t count) {
      actual.emplace_back(first, count);
    });
    assert(actual == reference);
  }
  assert(CompactDirtySpan(~uint64_t{0}, 0, 64, 0, true) == ~uint64_t{0});
  assert(CompactDirtySpan(uint64_t{1} << 63, 8, 56, 0, true) == 1);
  assert(CompactDirtySpan(uint64_t{1} << 8, 8, 56, 0, true) == (uint64_t{1} << 55));
  assert(CompactDirtySpan(1, 0, 64, 0, true) == (uint64_t{1} << 63));
  actual.clear();
  ForEachCompactDirtyRun(~uint64_t{0}, [&](uint32_t first, uint32_t count) {
    actual.emplace_back(first, count);
  });
  assert((actual == std::vector<Range>{{0, 64}}));
}
