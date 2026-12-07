#pragma once
#include <cstdint>
#include <unordered_map>

namespace rex::graphics::gta4_native {
// Owned exclusively by the command capture transaction. Do not expose map
// mutation: cached masks must never survive a relevant state change.
template <typename Stage, Stage Pixel, Stage Vertex>
class NativeProducerShaderMasks {
 public:
  struct Metadata {
    Stage stage = Pixel;
    uint64_t hash = 0;
    uint32_t used_texture_mask = 0;
  };
  struct Masks { uint32_t used = 0, vertex = 0; };
  NativeProducerShaderMasks() = default;
  NativeProducerShaderMasks(const NativeProducerShaderMasks&) = delete;
  NativeProducerShaderMasks& operator=(const NativeProducerShaderMasks&) = delete;

  void Register(uint32_t shader, Metadata metadata) {
    InvalidateShader(shader);
    metadata_[shader] = metadata;
  }
  void EraseShader(uint32_t shader) {
    InvalidateShader(shader);
    metadata_.erase(shader);
  }
  void SetShader(uint32_t device, Stage stage, uint32_t shader) {
    auto& state = GetOrCreateDevice(device);
    (stage == Pixel ? state.pixel : state.vertex) = shader;
  }
  void EraseDevice(uint32_t device) {
    if (device_ == device) device_state_ = nullptr;
    devices_.erase(device);
  }
  void Clear() {
    device_state_ = nullptr;
    pixel_.valid = vertex_.valid = false;
    devices_.clear();
    metadata_.clear();
  }
  // Cold diagnostic path: preserve the former direct map lookup semantics,
  // including handle zero and metadata whose stage does not match the slot.
  // Do not mutate the active-device or texture-mask memos.
  struct Hashes { uint64_t vertex = 0, pixel = 0; };
  Hashes DiagnosticHashes(uint32_t device) const {
    const auto state = devices_.find(device);
    if (state == devices_.end()) return {};
    const auto hash = [&](uint32_t handle) {
      const auto entry = metadata_.find(handle);
      return entry == metadata_.end() ? uint64_t{} : entry->second.hash;
    };
    return {hash(state->second.vertex), hash(state->second.pixel)};
  }

  bool Resolve(uint32_t device, Masks& out) {
    const State* state = device_state_;
    if (!state || device_ != device) {
      auto it = devices_.find(device);
      if (it == devices_.end()) { out = {}; return true; }
      state = &it->second;
      // Avoid thrashing the hot-device memo for draws from other devices.
      // SetShader selects a new active device; a cold resolve initializes it.
      if (device_state_) return ResolveUncached(*state, out);
      device_ = device;
      device_state_ = &it->second;
    }
    Masks resolved{};
    if (!Lookup(state->pixel, Pixel, pixel_, resolved.used) ||
        !Lookup(state->vertex, Vertex, vertex_, resolved.vertex)) return false;
    resolved.used |= resolved.vertex;
    out = resolved;
    return true;
  }

 private:
  struct State { uint32_t pixel = 0, vertex = 0; };
  struct Slot { uint32_t handle = 0, mask = 0; bool valid = false; };
  State& GetOrCreateDevice(uint32_t device) {
    if (device_state_ && device_ == device) return *device_state_;
    auto* state = &devices_[device];
    device_ = device;
    device_state_ = state;
    return *device_state_;
  }
  bool ResolveUncached(const State& state, Masks& out) const {
    Masks resolved{};
    const auto lookup = [&](uint32_t handle, Stage stage, uint32_t& mask) {
      if (!handle) return true;
      auto it = metadata_.find(handle);
      if (it == metadata_.end() || it->second.stage != stage) return false;
      mask = it->second.used_texture_mask;
      return true;
    };
    if (!lookup(state.pixel, Pixel, resolved.used) ||
        !lookup(state.vertex, Vertex, resolved.vertex)) return false;
    resolved.used |= resolved.vertex;
    out = resolved;
    return true;
  }
  bool Lookup(uint32_t handle, Stage stage, Slot& slot, uint32_t& mask) {
    if (!handle) return true;
    if (slot.valid && slot.handle == handle) { mask = slot.mask; return true; }
    auto it = metadata_.find(handle);
    if (it == metadata_.end() || it->second.stage != stage) return false;
    mask = it->second.used_texture_mask;
    slot = {handle, mask, true};
    return true;
  }
  void InvalidateShader(uint32_t shader) {
    if (pixel_.handle == shader) pixel_.valid = false;
    if (vertex_.handle == shader) vertex_.valid = false;
  }
  std::unordered_map<uint32_t, Metadata> metadata_;
  std::unordered_map<uint32_t, State> devices_;
  State* device_state_ = nullptr;
  uint32_t device_ = 0;
  Slot pixel_{}, vertex_{};
};
}  // namespace rex::graphics::gta4_native
