#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <memory>
#include <new>
#include <utility>

namespace rex::graphics::gta4_native {

// A saturated lifetime disables memoization permanently. Reusing an epoch after
// destroying pipelines could otherwise resurrect an old Vulkan handle.
class NativePipelineLookupLifetime {
 public:
  explicit NativePipelineLookupLifetime(uint64_t epoch = 1) : epoch_(epoch) {}
  uint64_t epoch() const { return epoch_; }
  void Invalidate() {
    epoch_ = epoch_ && epoch_ != std::numeric_limits<uint64_t>::max() ? epoch_ + 1 : 0;
  }

 private:
  uint64_t epoch_;
};

template <size_t ColorTargetCount>
struct NativePipelineLookupContext {
  uint64_t lifetime = 0;
  uint64_t pipeline_layout = 0;
  std::array<uint32_t, ColorTargetCount> color_formats{};
  uint32_t depth_format = 0;
  uint32_t color_attachment_mask = 0;
  uint32_t color_write_mask = 0;
  uint32_t samples = 0;
  uint32_t guest_samples = 0;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t primitive_type = 0;
  uint32_t user_pointer_stride = 0;
  uint32_t descriptor_backend = 0;
  uint32_t shader_override_mode = 0;
  uint32_t modern_shader_settings = 0;
  bool depth_stencil_attachment_active = false;
  bool uses_presenter = false;
  bool primitive_restart_enable = false;
  bool host_fog = false;
  bool early_fragment_tests = false;
  bool colorless_fragment = false;
  bool empty_fragment = false;

  bool operator==(const NativePipelineLookupContext&) const = default;
};

// Lives inline in an immutable pipeline-state snapshot. Successful validation
// can be reused by its later draw without rebuilding or hashing a pipeline key.
// The owner pointer rejects a memo copied into another snapshot. The context
// covers renderer/target inputs; fixed state is compared memberwise, not hashed
// or compared through padding bytes. Null results are never cached, preserving
// asynchronous compilation and every failure/retry path.
template <typename FixedState, size_t ColorTargetCount, typename Pipeline>
class NativePipelineLookupMemo {
 public:
  using Context = NativePipelineLookupContext<ColorTargetCount>;

  // Keep the usual one-entry case inside the snapshot. Only a second distinct
  // key allocates the remaining three entries. Preserve slot order and the
  // four-entry round-robin policy, including signed lookup precedence.
  NativePipelineLookupMemo() {}
  NativePipelineLookupMemo(const NativePipelineLookupMemo& other)
      : first_(other.first_),
        overflow_(other.overflow_ ? std::make_unique<Overflow>(*other.overflow_) : nullptr),
        next_(other.next_) {}
  NativePipelineLookupMemo& operator=(const NativePipelineLookupMemo& other) {
    if (this != &other) {
      auto copy = NativePipelineLookupMemo(other);
      *this = std::move(copy);
    }
    return *this;
  }
  NativePipelineLookupMemo(NativePipelineLookupMemo&&) = default;
  NativePipelineLookupMemo& operator=(NativePipelineLookupMemo&&) = default;

  Pipeline Find(const void* owner, const FixedState& fixed, const Context& context) const {
    if (!owner || !context.lifetime) return Pipeline{};
    const auto matches = [&](const auto& entry) {
      return entry && entry->pipeline && owner == entry->owner && context == entry->context &&
             fixed == entry->fixed;
    };
    if (matches(first_)) return first_->pipeline;
    if (overflow_) {
      for (const auto& entry : *overflow_)
        if (matches(entry)) return entry->pipeline;
    }
    return Pipeline{};
  }

  // signature: a 64-bit hash of the memo fixed state taken where the state
  // was captured (0 = none). Equal signatures stand for equal fixed states.
  Pipeline FindSigned(const void* owner, uint64_t signature, const Context& context) const {
    if (!owner || !context.lifetime || !signature) return Pipeline{};
    const auto matches = [&](const auto& entry) {
      return entry && entry->pipeline && entry->signature == signature && owner == entry->owner &&
             context == entry->context;
    };
    if (matches(first_)) return first_->pipeline;
    if (overflow_) {
      for (const auto& entry : *overflow_)
        if (matches(entry)) return entry->pipeline;
    }
    return Pipeline{};
  }

  void Store(const void* owner, const FixedState& fixed, const Context& context, Pipeline pipeline,
             uint64_t signature = 0) {
    if (!owner || !context.lifetime || !pipeline) return;
    const auto update = [&](auto& entry) {
      if (!entry || entry->owner != owner || entry->context != context || !(entry->fixed == fixed))
        return false;
      entry->pipeline = pipeline;
      if (signature) entry->signature = signature;
      return true;
    };
    if (update(first_)) return;
    if (overflow_) {
      for (auto& entry : *overflow_)
        if (update(entry)) return;
    }
    if (next_ == 0) {
      first_.emplace(Entry{owner, fixed, context, pipeline, signature});
    } else {
      if (!overflow_) {
        // Memoization is optional. A failed overflow allocation must not
        // turn an otherwise valid pipeline into a rendering failure.
        try {
          overflow_ = std::make_unique<Overflow>();
        } catch (const std::bad_alloc&) {
          return;
        }
      }
      (*overflow_)[next_ - 1].emplace(Entry{owner, fixed, context, pipeline, signature});
    }
    next_ = (next_ + 1) % 4;
  }

 private:
  struct Entry {
    const void* owner = nullptr;
    FixedState fixed{};
    Context context{};
    Pipeline pipeline{};
    uint64_t signature = 0;
  };
  using Overflow = std::array<std::optional<Entry>, 3>;
  std::optional<Entry> first_;
  std::unique_ptr<Overflow> overflow_;
  size_t next_ = 0;
};

}  // namespace rex::graphics::gta4_native
