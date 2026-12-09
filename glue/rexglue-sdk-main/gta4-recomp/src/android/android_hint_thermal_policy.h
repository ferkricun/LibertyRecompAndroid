#pragma once
#include <cmath>
#include <cstdint>

namespace gta4::android_power {
// Android status: NONE=0, LIGHT=1, MODERATE=2, SEVERE=3.
// A missing sensor is not evidence of cooling. Resume only after three
// consecutive cool observations at the ten-second sampling interval.
class ThermalHintGate {
 public:
  bool Update(bool enabled, int status, float headroom) {
    if (!enabled) { paused_ = false; cool_samples_ = 0; return false; }
    const bool valid_status = status >= 0 && status <= 6;
    const bool valid_headroom = std::isfinite(headroom) && headroom >= 0.0f;
    const bool hot = (valid_status && status >= 2) ||
                     (valid_headroom && headroom >= 0.90f);
    const bool cool = (valid_status || valid_headroom) &&
                      (!valid_status || status <= 1) &&
                      (!valid_headroom || headroom <= 0.75f);
    if (hot) { paused_ = true; cool_samples_ = 0; }
    else if (paused_) {
      if (!cool) cool_samples_ = 0;
      else if (++cool_samples_ >= 3) { paused_ = false; cool_samples_ = 0; }
    }
    return paused_;
  }
  bool paused() const { return paused_; }
 private:
  bool paused_ = false;
  uint32_t cool_samples_ = 0;
};
}  // namespace gta4::android_power
