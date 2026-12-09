#pragma once
#include "native_capture_payload_pool.h"

namespace rex::graphics::gta4_native {
// Separate from vertex/index buffers: texture streaming must not evict their
// cached storage. This pool is process-lived; only empty allocations are kept.
inline NativeCapturePayloadPool& TextureCapturePayloadPool() {
  static auto* const pool = new NativeCapturePayloadPool;
  return *pool;
}

// Scratch buffers are returned on all exits, including rejected or duplicate
// captures. A published resource takes the vector allocation and returns it
// only after its last owner dies. The vectors must outlive this scope.
class ScopedTextureCapturePayloads {
 public:
  using Buffer = NativeCapturePayloadPool::Buffer;
  ScopedTextureCapturePayloads(NativeCapturePayloadPool* pool, Buffer& converted, Buffer& raw)
      : pool_(pool), converted_(converted), raw_(raw) {}
  ~ScopedTextureCapturePayloads() {
    if (!pool_) return;
    pool_->Return(converted_);
    pool_->Return(raw_);
  }
  ScopedTextureCapturePayloads(const ScopedTextureCapturePayloads&) = delete;
  ScopedTextureCapturePayloads& operator=(const ScopedTextureCapturePayloads&) = delete;
  void TakeInitial(Buffer& buffer, size_t size) {
    if (pool_ && buffer.capacity() == 0) buffer = pool_->Take(size);
  }
  NativeCapturePayloadPool* pool() const { return pool_; }
 private:
  NativeCapturePayloadPool* pool_;
  Buffer& converted_;
  Buffer& raw_;
};
}  // namespace rex::graphics::gta4_native
