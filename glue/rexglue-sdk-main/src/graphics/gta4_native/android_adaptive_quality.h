#pragma once
#include <algorithm>
#include <cstdint>

namespace rex::graphics::gta4_native {

// Performance fallback, independent of the user's persisted graphics settings.
// 0 means manually disabled, 1 means every frame for pass intervals.
struct AndroidPassIntervals {
  uint32_t water;
  uint32_t environment;
  uint32_t shadows;
};

constexpr uint32_t kAndroidMaxQualityReduction = 4;
constexpr double kAndroidQualityRecoveryMs = 33.8;
constexpr double AndroidQualitySlowThreshold(uint32_t level) {
  return level == 3 ? 45.0 : 34.8;
}

constexpr AndroidPassIntervals AndroidAdaptiveIntervals(
    uint32_t level, AndroidPassIntervals requested) {
  constexpr AndroidPassIntervals minimum[] = {
      {1, 1, 1}, {1, 2, 1}, {2, 3, 1}, {2, 3, 2}, {3, 4, 0},
  };
  const auto step = minimum[std::min(level, kAndroidMaxQualityReduction)];
  const auto merge = [](uint32_t user, uint32_t limit) {
    return user == 0 || limit == 0 ? 0u : std::max(user, limit);
  };
  return {merge(requested.water, step.water),
          merge(requested.environment, step.environment),
          merge(requested.shadows, step.shadows)};
}

// Escalation is faster than recovery, and shadows are removed only as a last
// resort when even the previous step sustains >45ms/frame (below ~22 FPS).
constexpr uint32_t AndroidNextQualityLevel(uint32_t level, uint32_t maximum,
    double interval_ms, double slow_seconds, double fast_seconds,
    double since_change_seconds) {
  maximum = std::min(maximum, kAndroidMaxQualityReduction);
  level = std::min(level, maximum);
  if (!maximum || since_change_seconds < 5.0) return level;
  if (level < maximum && slow_seconds >= 3.0 &&
      interval_ms > AndroidQualitySlowThreshold(level)) return level + 1;
  if (level > 0 && fast_seconds >= 45.0 && interval_ms <= kAndroidQualityRecoveryMs) return level - 1;
  return level;
}

}  // namespace rex::graphics::gta4_native
