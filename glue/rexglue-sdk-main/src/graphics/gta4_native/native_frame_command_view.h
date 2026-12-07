#pragma once
#include <cstddef>
#include <vector>

namespace rex::graphics::gta4_native {
// A synchronous recorder view. The owner array and temporal links must stay
// stable for its lifetime. Assembled frames already exclude temporal draws:
// index the existing owners instead of allocating and filling a pointer array.
// The fallback preserves the original parent/prefilter interleaving exactly.
template <typename Frame, typename Command>
class NativeFrameCommandView {
 public:
  NativeFrameCommandView(Frame& frame, bool use_assembled_counts)
      : frame_(frame), direct_(use_assembled_counts) {
    if (direct_) return;
    expanded_.reserve(frame.size());
    for (auto& command : frame) {
      expanded_.push_back(&command);
      if (command.temporal_prefilter) expanded_.push_back(command.temporal_prefilter.get());
    }
  }

  size_t size() const { return direct_ ? frame_.size() : expanded_.size(); }
  Command* operator[](size_t index) const {
    return direct_ ? &frame_[index] : expanded_[index];
  }

 private:
  Frame& frame_;
  bool direct_;
  std::vector<Command*> expanded_;
};
}  // namespace rex::graphics::gta4_native
