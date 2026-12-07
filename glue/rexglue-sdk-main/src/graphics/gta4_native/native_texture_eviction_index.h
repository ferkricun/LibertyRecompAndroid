#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <unordered_map>

namespace rex::graphics::gta4_native {

// Round-robin cache scan containing only live, reproducible image generations.
// The render worker owns this index. Map element pointers survive rehash;
// unlink a node before erasing it. The circular order needs no second allocation.
class NativeTextureEvictionIndex {
 public:
  NativeTextureEvictionIndex() = default;
  NativeTextureEvictionIndex(const NativeTextureEvictionIndex&) = delete;
  NativeTextureEvictionIndex& operator=(const NativeTextureEvictionIndex&) = delete;
  bool Insert(uint64_t generation) {
    if (!generation) return false;
    auto [found, inserted] = positions_.try_emplace(generation, generation);
    if (!inserted) return false;
    Node* node = &found->second;
    if (!head_) {
      node->prev = node->next = node;
      head_ = node;
    } else {
      Node* tail = head_->prev;
      node->prev = tail;
      node->next = head_;
      tail->next = node;
      head_->prev = node;
    }
    return true;
  }
  bool Erase(uint64_t generation) {
    auto found = positions_.find(generation);
    if (found == positions_.end()) return false;
    Node* node = &found->second;
    if (node->next == node) {
      head_ = nullptr;
    } else {
      node->prev->next = node->next;
      node->next->prev = node->prev;
      if (head_ == node) head_ = node->next;
    }
    positions_.erase(found);
    return true;
  }
  std::optional<uint64_t> Next() {
    if (!head_) return std::nullopt;
    const uint64_t value = head_->generation;
    head_ = head_->next;
    return value;
  }
  size_t size() const { return positions_.size(); }
  bool empty() const { return positions_.empty(); }
  void clear() { head_ = nullptr; positions_.clear(); }
 private:
  struct Node {
    explicit Node(uint64_t value) : generation(value) {}
    uint64_t generation;
    Node* prev = nullptr;
    Node* next = nullptr;
  };
  std::unordered_map<uint64_t, Node> positions_;
  Node* head_ = nullptr;
};
}  // namespace rex::graphics::gta4_native
