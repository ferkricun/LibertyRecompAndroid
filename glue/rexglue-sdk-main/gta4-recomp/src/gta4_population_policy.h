#ifndef GTA4_POPULATION_POLICY_H_
#define GTA4_POPULATION_POLICY_H_

#include <algorithm>
#include <cmath>
#include <limits>

namespace gta4::population {

// The existing smoothed dynamic draw-distance controller is a load signal,
// not a population count. Keep full ambient density until it has already
// reduced distance appreciably. Never increase the configured density.
inline double AndroidAmbientScale(double configured_scale, double distance_factor,
                                  bool enabled) noexcept {
  if (!enabled || !std::isfinite(distance_factor) ||
      !std::isfinite(configured_scale) || configured_scale <= 0.0 ||
      distance_factor >= 0.95) return configured_scale;
  const double pressure = std::clamp((0.95 - distance_factor) / 0.15, 0.0, 1.0);
  return configured_scale * (1.0 - 0.30 * pressure);
}

// Apply a host-configured scale to one of GTA IV's population multipliers.
// Non-positive guest values are preserved because the game uses zero to
// suppress population during missions and transitions, and negative values
// may be sentinels. Invalid host configuration or overflow also falls back to
// the guest's request rather than injecting invalid state into the game.
inline float ScaleMultiplier(float requested, double configured_scale) noexcept {
  if (!std::isfinite(requested) || requested <= 0.0f) {
    return requested;
  }
  if (!std::isfinite(configured_scale) || configured_scale < 0.0) {
    return requested;
  }

  const double scaled = static_cast<double>(requested) * configured_scale;
  if (!std::isfinite(scaled) ||
      scaled > static_cast<double>(std::numeric_limits<float>::max())) {
    return requested;
  }
  return static_cast<float>(scaled);
}

}  // namespace gta4::population

#endif  // GTA4_POPULATION_POLICY_H_
