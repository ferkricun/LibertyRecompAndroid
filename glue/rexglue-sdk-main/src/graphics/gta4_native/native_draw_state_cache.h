#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace rex::graphics::gta4_native {

// Tracks commands actually emitted into one command buffer. This owns no GPU
// resources. Reset at recording boundaries and after any external draw path.
// Floating-point state is passed as bits, preserving signed zero and NaN values.
template <size_t DescriptorSetCount>
class NativeDrawStateCache {
 public:
  // Values are read only when their validity bit is set. Reset does not need
  // to rewrite the cached payloads (especially the 32 vertex bindings).
  void Reset() { valid_ = 0; }

  bool UpdatePipeline(uint64_t pipeline) {
    if (!Update(kPipeline, pipeline_, pipeline)) return false;
    // A different pipeline can contain static state that invalidates dynamic
    // values. Conservatively re-emit them even for compatible native pipelines.
    valid_ &= ~kPipelineDependent;
    return true;
  }

  bool UpdateDescriptors(uint64_t layout,
                         const std::array<uint64_t, DescriptorSetCount>& sets) {
    return Update(kDescriptors, descriptors_, {layout, sets});
  }
  bool UpdateViewport(const std::array<uint32_t, 6>& bits) {
    return Update(kViewport, viewport_, bits);
  }
  bool UpdateScissor(const std::array<int64_t, 4>& rectangle) {
    return Update(kScissor, scissor_, rectangle);
  }
  bool UpdateDepthBias(const std::array<uint32_t, 3>& bits) {
    return Update(kDepthBias, depth_bias_, bits);
  }
  bool UpdateStencil(const std::array<uint32_t, 6>& faces) {
    return Update(kStencil, stencil_, faces);
  }
  bool UpdateBlendConstants(const std::array<uint32_t, 4>& bits) {
    return Update(kBlendConstants, blend_constants_, bits);
  }
  bool UpdatePushConstants(uint64_t layout, const std::array<uint64_t, 3>& addresses) {
    return Update(kPushConstants, push_constants_, {layout, addresses});
  }
  // Vertex buffer bindings are command-buffer state that survives pipeline
  // and render-pass changes; the command buffer is part of the value.
  bool UpdateVertexBuffer(uint64_t command_buffer, uint32_t binding, uint64_t buffer,
                          uint64_t offset) {
    if (binding >= vertex_buffers_.size()) return true;
    return Update(uint64_t{1} << (kVertexBase + binding), vertex_buffers_[binding],
                  {command_buffer, buffer, offset});
  }

  // Index binding is independent of the graphics pipeline. Include the
  // command buffer, byte offset and VkIndexType; Reset clears its validity.
  bool UpdateIndexBuffer(uint64_t command_buffer, uint64_t buffer,
                         uint64_t offset, uint32_t index_type) {
    return Update(kIndexBuffer, index_buffer_, {command_buffer, buffer, offset, index_type});
  }

 private:
  static constexpr uint64_t kPipeline = uint64_t{1} << 0;
  static constexpr uint64_t kDescriptors = uint64_t{1} << 1;
  static constexpr uint64_t kViewport = uint64_t{1} << 2;
  static constexpr uint64_t kScissor = uint64_t{1} << 3;
  static constexpr uint64_t kDepthBias = uint64_t{1} << 4;
  static constexpr uint64_t kStencil = uint64_t{1} << 5;
  static constexpr uint64_t kBlendConstants = uint64_t{1} << 6;
  static constexpr uint64_t kPushConstants = uint64_t{1} << 7;
  static constexpr uint64_t kIndexBuffer = uint64_t{1} << 8;
  static constexpr uint32_t kVertexBase = 9;
  static constexpr uint32_t kVertexCount = 32;
  static_assert(kVertexBase + kVertexCount <= 64);
  static constexpr uint64_t kPipelineDependent =
      kViewport | kScissor | kDepthBias | kStencil | kBlendConstants | kPushConstants;

  template <typename Value>
  bool Update(uint64_t bit, Value& last, const Value& value) {
    if ((valid_ & bit) && last == value) return false;
    last = value;
    valid_ |= bit;
    return true;
  }
  template <size_t Count>
  struct LayoutValues {
    uint64_t layout;
    std::array<uint64_t, Count> values;
    bool operator==(const LayoutValues&) const = default;
  };

  uint64_t valid_ = 0;
  uint64_t pipeline_ = 0;
  LayoutValues<DescriptorSetCount> descriptors_{};
  std::array<uint32_t, 6> viewport_{};
  std::array<int64_t, 4> scissor_{};
  std::array<uint32_t, 3> depth_bias_{};
  std::array<uint32_t, 6> stencil_{};
  std::array<uint32_t, 4> blend_constants_{};
  LayoutValues<3> push_constants_{};
  std::array<std::array<uint64_t, 3>, kVertexCount> vertex_buffers_{};
  std::array<uint64_t, 4> index_buffer_{};
};

}  // namespace rex::graphics::gta4_native
