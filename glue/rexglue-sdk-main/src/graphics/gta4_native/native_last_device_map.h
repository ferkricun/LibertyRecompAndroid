#pragma once

#include <cstdint>
#include <memory>
#include <unordered_map>
#include <utility>

namespace rex::graphics::gta4_native {

// Worker-owned map. References to unordered_map elements survive rehashes;
// erase/clear go through this wrapper so the hot pointer cannot dangle.
template <typename Value>
class NativeLastDeviceMap {
 public:
  NativeLastDeviceMap() = default;
  NativeLastDeviceMap(const NativeLastDeviceMap&) = delete;
  NativeLastDeviceMap& operator=(const NativeLastDeviceMap&) = delete;

  template <typename... Args>
  Value& GetOrCreate(uint32_t key, Args&&... args) {
    if (last_ && last_key_ == key) return *last_;
    auto entry = entries_.try_emplace(key, std::forward<Args>(args)...).first;
    last_key_ = key;
    last_ = std::addressof(entry->second);
    return *last_;
  }

  void erase(uint32_t key) {
    if (last_ && last_key_ == key) last_ = nullptr;
    entries_.erase(key);
  }
  void clear() {
    last_ = nullptr;
    entries_.clear();
  }

  auto begin() const { return entries_.begin(); }
  auto end() const { return entries_.end(); }

 private:
  std::unordered_map<uint32_t, Value> entries_;
  uint32_t last_key_ = 0;
  Value* last_ = nullptr;
};

}  // namespace rex::graphics::gta4_native
