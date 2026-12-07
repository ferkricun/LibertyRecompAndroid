#include "native_frame_command_view.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <memory>
#include <random>
#include <string_view>
#include <vector>

using rex::graphics::gta4_native::NativeFrameCommandView;
struct Command {
  uint64_t id = 0;
  std::unique_ptr<Command> temporal_prefilter;
};
struct Deleter {
  void* context = nullptr;
  void operator()(Command* p) const { delete p; }
};
struct Frame {
  std::vector<std::unique_ptr<Command, Deleter>> values;
  struct Iterator {
    decltype(values)::iterator it;
    Command& operator*() const { return **it; }
    Iterator& operator++() { ++it; return *this; }
    bool operator==(const Iterator&) const = default;
  };
  size_t size() const { return values.size(); }
  Command& operator[](size_t i) { return *values[i]; }
  Iterator begin() { return {values.begin()}; }
  Iterator end() { return {values.end()}; }
};
using View = NativeFrameCommandView<Frame, Command>;
static std::vector<Command*> Previous(Frame& frame, bool assembled) {
  std::vector<Command*> commands;
  commands.reserve(frame.size());
  for (auto& command : frame) {
    commands.push_back(&command);
    if (!assembled && command.temporal_prefilter)
      commands.push_back(command.temporal_prefilter.get());
  }
  return commands;
}
static Frame MakeFrame(size_t count, std::mt19937_64& rng) {
  Frame frame;
  for (size_t i = 0; i < count; ++i) {
    auto c = std::unique_ptr<Command, Deleter>(new Command{rng(), {}}, Deleter{});
    if ((rng() & 7) == 0) c->temporal_prefilter = std::make_unique<Command>(Command{rng(), {}});
    frame.values.push_back(std::move(c));
  }
  return frame;
}
template <typename Commands>
static uint64_t Scan(const Commands& commands) {
  uint64_t sum = 0;
  for (size_t i = 0; i < commands.size(); ++i) {
    sum += commands[i]->id;
    if (i + 4 < commands.size()) sum ^= commands[i + 4]->id;
  }
  return sum;
}
int main(int argc, char** argv) {
  std::mt19937_64 rng(0x72796f);
  size_t comparisons = 0;
  for (size_t trial = 0; trial < 12000; ++trial) {
    auto frame = MakeFrame(trial % 257, rng);
    for (bool assembled : {false, true}) {
      const auto previous = Previous(frame, assembled);
      const View view(frame, assembled);
      assert(previous.size() == view.size());
      for (size_t i = 0; i < previous.size(); ++i) {
        assert(previous[i] == view[i]);
        assert(previous[i]->id == view[i]->id);
        ++comparisons;
      }
      assert(Scan(previous) == Scan(view));
      // A nested fallback view cannot modify the enclosing direct or expanded view.
      const View nested(frame, !assembled);
      assert(Scan(previous) == Scan(view));
      assert(Scan(Previous(frame, !assembled)) == Scan(nested));
    }
  }
  std::cout << comparisons << " pointer comparisons passed\n";
  if (argc < 2 || std::string_view(argv[1]) != "bench") return 0;
  for (size_t count : {512u, 2048u, 8192u}) {
    auto frame = MakeFrame(count, rng);
    std::vector<double> before, after;
    uint64_t expected = 0;
    for (int trial = 0; trial < 7; ++trial) {
      for (int j = 0; j < 2; ++j) {
        const bool optimized = (trial + j) % 2 != 0;
        const auto start = std::chrono::steady_clock::now();
        uint64_t checksum = 0;
        for (int repeat = 0; repeat < 4096; ++repeat) {
          if (optimized) { const View view(frame, true); checksum += Scan(view); }
          else { const auto list = Previous(frame, true); checksum += Scan(list); }
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        if (trial == 0 && j == 0) expected = checksum;
        assert(checksum == expected);
        (optimized ? after : before).push_back(ms);
      }
    }
    std::sort(before.begin(), before.end()); std::sort(after.begin(), after.end());
    std::cout << count << " commands: " << before[3] << " -> " << after[3] << " ms\n";
  }
}
