#include "native_vertex_cache.h"
#include <cassert>
#include <cstdio>
#include <random>

namespace original {
using rex::graphics::gta4_native::NativeVertexCacheScratch;
namespace vertex_cache_detail {
constexpr int kCacheSize = 32;
constexpr int kMaxValence = 64;

inline const std::array<float, kCacheSize>& CacheScores() {
  static const std::array<float, kCacheSize> scores = [] {
    std::array<float, kCacheSize> s{};
    for (int i = 0; i < kCacheSize; ++i) {
      // The three most recent vertices belong to the last triangle: a fixed
      // score so the next triangle does not simply reuse all three.
      s[i] = i < 3 ? 0.75f
                   : std::pow(1.0f - float(i - 3) / float(kCacheSize - 3), 1.5f);
    }
    return s;
  }();
  return scores;
}

inline const std::array<float, kMaxValence + 1>& ValenceScores() {
  static const std::array<float, kMaxValence + 1> scores = [] {
    std::array<float, kMaxValence + 1> s{};
    for (int i = 1; i <= kMaxValence; ++i) s[i] = 2.0f * std::pow(float(i), -0.5f);
    return s;
  }();
  return scores;
}

inline float VertexScore(int cache_position, uint32_t remaining) {
  if (!remaining) return -1.0f;
  float score = cache_position >= 0 ? CacheScores()[cache_position] : 0.0f;
  score += ValenceScores()[std::min<uint32_t>(remaining, kMaxValence)];
  return score;
}
}  // namespace vertex_cache_detail

// Reorders `triangle_count` triangles of `indices` into `out` (may not alias).
// Returns false (out untouched) when the range is too sparse to index densely.
template <typename Index>
bool OptimizeTriangleListForVertexCache(const Index* indices, uint32_t triangle_count,
                                        Index* out, NativeVertexCacheScratch& scratch) {
  using namespace vertex_cache_detail;
  if (!triangle_count || triangle_count > UINT32_MAX / 3) return false;
  const uint32_t index_count = triangle_count * 3;
  Index minimum = indices[0], maximum = indices[0];
  for (uint32_t i = 1; i < index_count; ++i) {
    minimum = std::min(minimum, indices[i]);
    maximum = std::max(maximum, indices[i]);
  }
  const uint64_t vertex_count_wide = uint64_t(maximum) - uint64_t(minimum) + 1;
  if (vertex_count_wide >= UINT32_MAX ||
      vertex_count_wide > uint64_t(index_count) * 4 + 1024) return false;
  const uint32_t vertex_count = uint32_t(vertex_count_wide);

  // Reuse private scratch across jobs. Every live element is reset or
  // overwritten, and the CSR fill cursor can share the remaining-count array.
  auto& triangle_offsets = scratch.triangle_offsets;
  triangle_offsets.assign(vertex_count + 1, 0);
  for (uint32_t i = 0; i < index_count; ++i) ++triangle_offsets[indices[i] - minimum + 1];
  for (uint32_t v = 0; v < vertex_count; ++v) triangle_offsets[v + 1] += triangle_offsets[v];
  auto& adjacency = scratch.adjacency;
  adjacency.resize(index_count);
  auto& remaining = scratch.remaining;
  remaining.resize(vertex_count);
  std::copy_n(triangle_offsets.begin(), vertex_count, remaining.begin());
  for (uint32_t i = 0; i < index_count; ++i)
    adjacency[remaining[indices[i] - minimum]++] = i / 3;
  for (uint32_t v = 0; v < vertex_count; ++v)
    remaining[v] = triangle_offsets[v + 1] - triangle_offsets[v];
  auto& cache_position = scratch.cache_position;
  cache_position.assign(vertex_count, -1);
  auto& vertex_score = scratch.vertex_score;
  vertex_score.resize(vertex_count);
  for (uint32_t v = 0; v < vertex_count; ++v) vertex_score[v] = VertexScore(-1, remaining[v]);
  auto& triangle_score = scratch.triangle_score;
  triangle_score.resize(triangle_count);
  auto& emitted = scratch.emitted;
  emitted.assign(triangle_count, 0);
  for (uint32_t t = 0; t < triangle_count; ++t) {
    triangle_score[t] = vertex_score[indices[t * 3] - minimum] +
                        vertex_score[indices[t * 3 + 1] - minimum] +
                        vertex_score[indices[t * 3 + 2] - minimum];
  }

  std::array<uint32_t, kCacheSize + 3> cache{};
  uint32_t cache_count = 0;
  uint32_t scan = 0;  // First possibly unemitted triangle for the fallback search.
  uint32_t best = 0;
  float best_score = -1e30f;
  for (uint32_t t = 0; t < triangle_count; ++t) {
    if (triangle_score[t] > best_score) best_score = triangle_score[t], best = t;
  }
  for (uint32_t written = 0; written < triangle_count; ++written) {
    const uint32_t t = best;
    emitted[t] = 1;
    std::array<uint32_t, 3> tri;
    for (int k = 0; k < 3; ++k) {
      out[written * 3 + k] = indices[t * 3 + k];
      tri[k] = indices[t * 3 + k] - minimum;
    }
    // Remove the triangle from its vertices' live lists.
    for (uint32_t v : tri) {
      uint32_t* begin = adjacency.data() + triangle_offsets[v];
      uint32_t* end = begin + remaining[v];
      uint32_t* found = std::find(begin, end, t);
      if (found != end) {
        *found = *(end - 1);
        --remaining[v];
      }
    }
    // Move its vertices to the front of the LRU cache.
    std::array<uint32_t, kCacheSize + 3> next{};
    uint32_t next_count = 0;
    for (uint32_t v : tri) {
      bool present = false;
      for (uint32_t i = 0; i < next_count; ++i) present |= next[i] == v;
      if (!present) next[next_count++] = v;
    }
    for (uint32_t i = 0; i < cache_count; ++i) {
      const uint32_t v = cache[i];
      if (v != tri[0] && v != tri[1] && v != tri[2]) next[next_count++] = v;
    }
    for (uint32_t i = 0; i < next_count; ++i) {
      cache_position[next[i]] = i < uint32_t(kCacheSize) ? int8_t(i) : int8_t(-1);
    }
    cache_count = std::min<uint32_t>(next_count, kCacheSize);
    std::copy(next.begin(), next.begin() + cache_count, cache.begin());
    // Rescore cached vertices (and the evicted tail) and their triangles,
    // choosing the next triangle among them.
    best_score = -1e30f;
    bool found_best = false;
    for (uint32_t i = 0; i < next_count; ++i) {
      const uint32_t v = next[i];
      const float updated = VertexScore(cache_position[v], remaining[v]);
      const float delta = updated - vertex_score[v];
      vertex_score[v] = updated;
      const uint32_t* list = adjacency.data() + triangle_offsets[v];
      for (uint32_t j = 0; j < remaining[v]; ++j) {
        const uint32_t adjacent = list[j];
        triangle_score[adjacent] += delta;
        if (triangle_score[adjacent] > best_score) {
          best_score = triangle_score[adjacent];
          best = adjacent;
          found_best = true;
        }
      }
    }
    if (!found_best && written + 1 < triangle_count) {
      // No triangle touches the cache: take the best remaining one in order.
      while (scan < triangle_count && emitted[scan]) ++scan;
      best = scan;
      best_score = triangle_score[scan];
      for (uint32_t u = scan + 1; u < triangle_count && u < scan + 256; ++u) {
        if (!emitted[u] && triangle_score[u] > best_score) best_score = triangle_score[u], best = u;
      }
    }
  }
  return true;
}

}
using rex::graphics::gta4_native::NativeVertexCacheScratch;
template<typename I> void run(){
 std::mt19937 rng(888);
 NativeVertexCacheScratch a,b;
 for(unsigned t=0;t<2500;++t){
  unsigned n=1+rng()%400, span=1+rng()%900;
  std::vector<I> in(n*3), out(n*3, 9), fast(n*3,9);
  for(auto& x:in)x=I(17+rng()%span);
  if(t%5==0)for(unsigned i=0;i<n;++i) in[3*i]=17;
  if(t%7==0)for(unsigned i=0;i<n;++i) in[3*i+1]=in[3*i];
  if(t%11==0)for(unsigned i=0;i<n;++i)for(unsigned j=0;j<3;++j)in[3*i+j]=I(17+(i+j)%span);
  assert(original::OptimizeTriangleListForVertexCache(in.data(),n,out.data(),a)==rex::graphics::gta4_native::OptimizeTriangleListForVertexCache(in.data(),n,fast.data(),b));
  assert(out==fast);
  if(t%19==0){a.TrimIfOversized(0); b.TrimIfOversized(0);}
 }
 I in[]={0, I(-1), 1}, out[]={9,9,9}, fast[]={9,9,9};
 assert(original::OptimizeTriangleListForVertexCache(in,1,out,a)==rex::graphics::gta4_native::OptimizeTriangleListForVertexCache(in,1,fast,b));
 assert(std::equal(out,out+3,fast));
}
int main(){run<uint16_t>();run<uint32_t>();puts("5000 exact reorder comparisons passed");}
