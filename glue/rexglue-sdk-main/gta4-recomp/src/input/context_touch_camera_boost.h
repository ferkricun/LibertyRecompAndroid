#pragma once

#include <algorithm>
#include <cmath>

namespace gta4::input {

// Touch look has a bounded stick compatibility path. Preserve that path,
// then expose only the displacement beyond its saturation point to reviewed
// native camera hooks. No time-integrated backlog or post-release motion.
inline constexpr double kGameplayTouchLookGain = 648.0;

inline double TouchCameraOverflow(double delta, double sensitivity, double gain,
                                  double seconds, double reference_seconds,
                                  int axis) noexcept {
  if (!std::isfinite(delta) || !std::isfinite(sensitivity) || sensitivity <= 0 ||
      !std::isfinite(gain) || gain <= 0 || !std::isfinite(seconds) || seconds <= 0 ||
      !std::isfinite(reference_seconds) || reference_seconds <= 0 ||
      (axis != 255 && axis != -255) || (delta > 0) != (axis > 0)) return 0;
  const double weighted = std::abs(delta) * sensitivity;
  const double threshold = 255.0 * seconds / (gain * reference_seconds);
  if (!std::isfinite(weighted) || !std::isfinite(threshold)) return 0;
  // Bound an exceptional event without wrapping a giant flick repeatedly.
  return std::copysign(std::clamp(weighted - threshold, 0.0, 180.0), delta);
}

}  // namespace gta4::input
