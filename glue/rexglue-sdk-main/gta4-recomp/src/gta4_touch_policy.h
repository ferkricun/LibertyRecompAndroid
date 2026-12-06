#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>

namespace gta4::touch {

struct Point {
  float x = 0.0f;
  float y = 0.0f;
};

struct Rect {
  float left = 0.0f;
  float top = 0.0f;
  float right = 0.0f;
  float bottom = 0.0f;

  [[nodiscard]] bool valid() const noexcept {
    return std::isfinite(left) && std::isfinite(top) && std::isfinite(right) &&
           std::isfinite(bottom) && right > left && bottom > top;
  }

  [[nodiscard]] bool contains(Point point) const noexcept {
    return valid() && std::isfinite(point.x) && std::isfinite(point.y) &&
           point.x >= left && point.x <= right && point.y >= top && point.y <= bottom;
  }
};

struct FrontendRow {
  Rect bounds{};
  uint32_t channel = 0;
  uint32_t row = 0;
  bool selectable = false;
};

[[nodiscard]] inline std::optional<FrontendRow> HitTestFrontendRow(
    std::span<const FrontendRow> rows, Point point) noexcept {
  for (const FrontendRow& row : rows) {
    if (row.selectable && row.bounds.contains(point)) {
      return row;
    }
  }
  return std::nullopt;
}

[[nodiscard]] inline bool NearlyEqual(float left, float right,
                                      float epsilon = 0x1.0p-8f) noexcept {
  return std::isfinite(left) && std::isfinite(right) &&
         std::abs(left - right) <= epsilon;
}

[[nodiscard]] inline bool SameFrontendRows(std::span<const FrontendRow> left,
                                           std::span<const FrontendRow> right) noexcept {
  if (left.size() != right.size()) {
    return false;
  }
  for (size_t index = 0; index < left.size(); ++index) {
    const FrontendRow& a = left[index];
    const FrontendRow& b = right[index];
    if (a.channel != b.channel || a.row != b.row || a.selectable != b.selectable ||
        !NearlyEqual(a.bounds.left, b.bounds.left) ||
        !NearlyEqual(a.bounds.top, b.bounds.top) ||
        !NearlyEqual(a.bounds.right, b.bounds.right) ||
        !NearlyEqual(a.bounds.bottom, b.bounds.bottom)) {
      return false;
    }
  }
  return true;
}

// Normalized native-menu navigation geometry. Keep this independent of
// gameplay layouts so pointer routing and rendering can share the same bounds.
enum class FrontendNavigation : uint8_t { kPrevious, kNext, kResume, kMarker };

inline Rect FrontendNavigationBounds(FrontendNavigation action, float aspect) noexcept {
  if (!std::isfinite(aspect) || aspect <= 0.0f) return {};
  const float half_width = std::min(0.065f, 0.055f / aspect);
  constexpr float half_height = 0.055f;
  if (action == FrontendNavigation::kMarker)
    return {0.83f - half_width, 0.78f - half_height,
            0.83f + half_width, 0.78f + half_height};
  const float center_x = action == FrontendNavigation::kPrevious ? 0.5f - 3.0f * half_width :
                         action == FrontendNavigation::kNext ? 0.5f + 3.0f * half_width :
                         1.0f - 1.5f * half_width;
  return {center_x - half_width, 0.92f - half_height,
          center_x + half_width, 0.92f + half_height};
}

class FrontendTransaction {
 public:
  struct MoveResult {
    bool consumed = false;
    bool selection_changed = false;
    uint32_t channel = 0;
    uint32_t row = 0;
  };

  [[nodiscard]] bool active() const noexcept { return active_; }
  [[nodiscard]] uint64_t pointer_id() const noexcept { return pointer_id_; }

  bool Begin(uint64_t pointer_id, uint64_t pointer_generation, uint64_t layout_generation,
             const FrontendRow& row) noexcept {
    if (active_ || !row.selectable || !row.bounds.valid()) {
      return false;
    }
    active_ = true;
    armed_ = true;
    pointer_id_ = pointer_id;
    pointer_generation_ = pointer_generation;
    layout_generation_ = layout_generation;
    channel_ = row.channel;
    row_ = row.row;
    return true;
  }

  MoveResult Move(uint64_t pointer_id, uint64_t pointer_generation,
                  uint64_t layout_generation,
                  const std::optional<FrontendRow>& hit) noexcept {
    if (!Matches(pointer_id, pointer_generation, layout_generation)) {
      if (active_ && pointer_id == pointer_id_) {
        Reset();
      }
      return {};
    }
    MoveResult result{.consumed = true};
    if (!hit || !hit->selectable) {
      armed_ = false;
      return result;
    }
    armed_ = true;
    if (hit->channel != channel_ || hit->row != row_) {
      channel_ = hit->channel;
      row_ = hit->row;
      result.selection_changed = true;
      result.channel = channel_;
      result.row = row_;
    }
    return result;
  }

  bool End(uint64_t pointer_id, uint64_t pointer_generation, uint64_t layout_generation,
           const std::optional<FrontendRow>& hit) noexcept {
    if (!Matches(pointer_id, pointer_generation, layout_generation)) {
      if (active_ && pointer_id == pointer_id_) {
        Reset();
      }
      return false;
    }
    const bool activate = armed_ && hit && hit->selectable && hit->channel == channel_ &&
                          hit->row == row_;
    Reset();
    return activate;
  }

  bool Cancel(uint64_t pointer_id, uint64_t pointer_generation) noexcept {
    if (!active_ || pointer_id != pointer_id_) {
      return false;
    }
    const bool matched = pointer_generation == pointer_generation_;
    Reset();
    return matched;
  }

  void Reset() noexcept {
    active_ = false;
    armed_ = false;
    pointer_id_ = 0;
    pointer_generation_ = 0;
    layout_generation_ = 0;
    channel_ = 0;
    row_ = 0;
  }

 private:
  [[nodiscard]] bool Matches(uint64_t pointer_id, uint64_t pointer_generation,
                             uint64_t layout_generation) const noexcept {
    return active_ && pointer_id == pointer_id_ && pointer_generation == pointer_generation_ &&
           layout_generation == layout_generation_;
  }

  uint64_t pointer_id_ = 0;
  uint64_t pointer_generation_ = 0;
  uint64_t layout_generation_ = 0;
  uint32_t channel_ = 0;
  uint32_t row_ = 0;
  bool active_ = false;
  bool armed_ = false;
};

class TapTransaction {
 public:
  bool Begin(uint64_t pointer_id, uint64_t pointer_generation, uint64_t geometry_generation,
             Point point, float output_width, float output_height, Rect bounds) noexcept {
    if (active_ || !ValidOutput(output_width, output_height) || !bounds.contains(point)) {
      return false;
    }
    active_ = true;
    armed_ = true;
    pointer_id_ = pointer_id;
    pointer_generation_ = pointer_generation;
    geometry_generation_ = geometry_generation;
    start_ = point;
    bounds_ = bounds;
    slop_ = std::min(output_width, output_height) * 0x1.47ae14p-6f;
    return true;
  }

  [[nodiscard]] bool active() const noexcept { return active_; }
  [[nodiscard]] uint64_t pointer_id() const noexcept { return pointer_id_; }

  bool Move(uint64_t pointer_id, uint64_t pointer_generation, uint64_t geometry_generation,
            Point point) noexcept {
    if (!Matches(pointer_id, pointer_generation, geometry_generation)) {
      if (active_ && pointer_id == pointer_id_) {
        Reset();
      }
      return false;
    }
    const float delta_x = point.x - start_.x;
    const float delta_y = point.y - start_.y;
    if (!bounds_.contains(point) || delta_x * delta_x + delta_y * delta_y > slop_ * slop_) {
      armed_ = false;
    }
    return true;
  }

  bool End(uint64_t pointer_id, uint64_t pointer_generation, uint64_t geometry_generation,
           Point point) noexcept {
    // Hosts may coalesce movement into the release event. Apply the same
    // travel limit here before deciding whether this gesture was a tap.
    if (!Move(pointer_id, pointer_generation, geometry_generation, point)) {
      return false;
    }
    const bool tapped = armed_ && bounds_.contains(point);
    Reset();
    return tapped;
  }

  void Reset() noexcept {
    active_ = false;
    armed_ = false;
    pointer_id_ = 0;
    pointer_generation_ = 0;
    geometry_generation_ = 0;
    start_ = {};
    bounds_ = {};
    slop_ = 0.0f;
  }

 private:
  static bool ValidOutput(float width, float height) noexcept {
    return std::isfinite(width) && std::isfinite(height) && width > 0.0f && height > 0.0f;
  }

  [[nodiscard]] bool Matches(uint64_t pointer_id, uint64_t pointer_generation,
                             uint64_t geometry_generation) const noexcept {
    return active_ && pointer_id == pointer_id_ && pointer_generation == pointer_generation_ &&
           geometry_generation == geometry_generation_;
  }

  Point start_{};
  Rect bounds_{};
  float slop_ = 0.0f;
  uint64_t pointer_id_ = 0;
  uint64_t pointer_generation_ = 0;
  uint64_t geometry_generation_ = 0;
  bool active_ = false;
  bool armed_ = false;
};

struct MapGestureOutput {
  float pan_x = 0.0f;
  float pan_y = 0.0f;
  int32_t zoom_steps = 0;
  bool waypoint = false;
  bool clear_waypoint = false;
  bool pinch = false;
  bool consumed = false;
  bool cancelled = false;
};

class MapGesture {
 public:
  MapGestureOutput Down(uint64_t pointer_id, uint64_t generation, Point point,
                        float output_width, float output_height,
                        uint64_t timestamp_ns = 0) noexcept {
    MapGestureOutput output;
    if (!ValidPoint(point) || !ValidOutput(output_width, output_height)) {
      return output;
    }
    if (contact_count_ && generation != generation_) {
      Reset();
      output.cancelled = true;
    }
    if (!contact_count_) {
      generation_ = generation;
      tap_slop_ = std::min(output_width, output_height) * 0x1.47ae14p-6f;
      // A retail notch is a large zoom change, not a continuous scale.
      pinch_step_ = std::min(output_width, output_height) * 0.12f;
      pinch_max_span_ = std::hypot(output_width, output_height);
    }
    if (Find(pointer_id) || contact_count_ == contacts_.size()) {
      return output;
    }
    Contact* contact = FirstFree();
    if (!contact) {
      return output;
    }
    *contact = {.point = point, .start = point, .pointer_id = pointer_id,
                .down_ns = timestamp_ns, .active = true};
    ++contact_count_;
    output.consumed = true;
    if (contact_count_ == contacts_.size()) {
      ever_pinched_ = true;
      suppress_single_contact_ = true;
      pinch_reference_ = ContactDistance();
      pinch_net_steps_ = 0;
      pinch_has_zoomed_ = false;
      pinch_last_zoom_ns_ = 0;
      output.pinch = true;
    }
    return output;
  }

  MapGestureOutput Move(uint64_t pointer_id, uint64_t generation, Point point,
                        uint64_t timestamp_ns = 0, bool allow_pinch_zoom = true) noexcept {
    MapGestureOutput output;
    Contact* contact = Find(pointer_id);
    if (!contact) {
      return output;
    }
    if (generation != generation_ || !ValidPoint(point)) {
      Reset();
      output.cancelled = true;
      return output;
    }
    const Point previous = contact->point;
    contact->point = point;
    output.consumed = true;
    const bool was_moved = contact->moved;
    UpdateTravel(*contact);
    output.pinch = ever_pinched_;
    if (contact_count_ == contacts_.size()) {
      if (allow_pinch_zoom) {
        const float distance = ContactDistance();
        if (std::isfinite(distance) && distance <= pinch_max_span_ && pinch_step_ > 0.0f) {
          const float delta = distance - pinch_reference_;
          // Require meaningful travel and a relative change in finger span.
          // After the first notch, demand more movement to avoid cascading.
          const float threshold = std::max(pinch_step_ * (pinch_has_zoomed_ ? 1.5f : 1.0f),
                                           pinch_reference_ * 0.25f);
          if (std::abs(delta) >= threshold) {
            const int32_t step = delta > 0.0f ? 1 : -1;
            const bool ready = !pinch_last_zoom_ns_ || !timestamp_ns ||
                (timestamp_ns >= pinch_last_zoom_ns_ &&
                 timestamp_ns - pinch_last_zoom_ns_ >= 180000000ull);
            // Consume crossings even when suppressed: never bank movement
            // and emit a late notch after the fingers have stopped.
            pinch_reference_ = distance;
            if (ready && std::abs(pinch_net_steps_ + step) <= 2) {
              output.zoom_steps = step;
              pinch_net_steps_ += step;
              pinch_has_zoomed_ = true;
              pinch_last_zoom_ns_ = timestamp_ns;
            }
          }
        }
      }
      return output;
    }
    if (!suppress_single_contact_ && contact->moved) {
      // Ignore tap jitter; preserve initial displacement on threshold crossing.
      const Point origin = was_moved ? previous : contact->start;
      output.pan_x = point.x - origin.x;
      output.pan_y = point.y - origin.y;
    }
    return output;
  }

  MapGestureOutput Up(uint64_t pointer_id, uint64_t generation, Point point,
                      uint64_t timestamp_ns = 0) noexcept {
    MapGestureOutput output;
    Contact* contact = Find(pointer_id);
    if (!contact) {
      return output;
    }
    if (generation != generation_ || !ValidPoint(point)) {
      Reset();
      output.cancelled = true;
      return output;
    }
    // Preserve a coalesced final single-finger drag, but never trigger a
    // new discrete zoom notch on lift-off (release coordinates can jump).
    output = Move(pointer_id, generation, point, timestamp_ns, false);
    const bool tap = contact_count_ == 1 && !ever_pinched_ && !contact->moved;
    const bool held = tap && contact->down_ns && timestamp_ns >= contact->down_ns &&
                      timestamp_ns - contact->down_ns >= 650000000ull;
    contact->active = false;
    --contact_count_;
    output.waypoint = tap && !held;
    output.clear_waypoint = held;
    if (!contact_count_) {
      Reset();
    } else {
      suppress_single_contact_ = true;
    }
    return output;
  }

  MapGestureOutput Cancel(uint64_t pointer_id, uint64_t generation) noexcept {
    MapGestureOutput output;
    Contact* contact = Find(pointer_id);
    if (!contact) {
      return output;
    }
    output.consumed = true;
    output.cancelled = true;
    if (generation != generation_) {
      Reset();
      return output;
    }
    contact->active = false;
    --contact_count_;
    suppress_single_contact_ = true;
    if (!contact_count_) {
      Reset();
    }
    return output;
  }

  [[nodiscard]] bool active() const noexcept { return contact_count_ != 0; }

  void Reset() noexcept {
    contacts_ = {};
    contact_count_ = 0;
    generation_ = 0;
    tap_slop_ = 0.0f;
    pinch_step_ = 0.0f;
    pinch_reference_ = 0.0f;
    pinch_max_span_ = 0.0f;
    pinch_net_steps_ = 0;
    pinch_last_zoom_ns_ = 0;
    pinch_has_zoomed_ = false;
    ever_pinched_ = false;
    suppress_single_contact_ = false;
  }

 private:
  struct Contact {
    Point point{};
    Point start{};
    uint64_t pointer_id = 0;
    uint64_t down_ns = 0;
    bool active = false;
    bool moved = false;
  };

  static bool ValidPoint(Point point) noexcept {
    return std::isfinite(point.x) && std::isfinite(point.y);
  }

  static bool ValidOutput(float width, float height) noexcept {
    return std::isfinite(width) && std::isfinite(height) && width > 0.0f && height > 0.0f;
  }

  Contact* Find(uint64_t pointer_id) noexcept {
    for (Contact& contact : contacts_) {
      if (contact.active && contact.pointer_id == pointer_id) {
        return &contact;
      }
    }
    return nullptr;
  }

  Contact* FirstFree() noexcept {
    for (Contact& contact : contacts_) {
      if (!contact.active) {
        return &contact;
      }
    }
    return nullptr;
  }

  void UpdateTravel(Contact& contact) noexcept {
    const float delta_x = contact.point.x - contact.start.x;
    const float delta_y = contact.point.y - contact.start.y;
    if (delta_x * delta_x + delta_y * delta_y > tap_slop_ * tap_slop_) {
      contact.moved = true;
    }
  }

  [[nodiscard]] float ContactDistance() const noexcept {
    const float delta_x = contacts_[0].point.x - contacts_[1].point.x;
    const float delta_y = contacts_[0].point.y - contacts_[1].point.y;
    return std::sqrt(delta_x * delta_x + delta_y * delta_y);
  }

  std::array<Contact, 2> contacts_{};
  size_t contact_count_ = 0;
  uint64_t generation_ = 0;
  float tap_slop_ = 0.0f;
  float pinch_step_ = 0.0f;
  float pinch_reference_ = 0.0f;
  float pinch_max_span_ = 0.0f;
  int32_t pinch_net_steps_ = 0;
  uint64_t pinch_last_zoom_ns_ = 0;
  bool pinch_has_zoomed_ = false;
  bool ever_pinched_ = false;
  bool suppress_single_contact_ = false;
};

// Retain sub-unit motion across polls without creating motion on idle polls.
// Saturation discards excess rather than accumulating a post-release backlog.
class MapPanAccumulator {
 public:
  void Add(float dx, float dy, float width, float height) noexcept {
    x_ = AddAxis(x_, dx, width);
    y_ = AddAxis(y_, dy, height);
  }

  [[nodiscard]] std::array<int32_t, 2> Take(bool gesture_active) noexcept {
    const auto x = static_cast<int32_t>(x_);
    const auto y = static_cast<int32_t>(y_);
    if (gesture_active) {
      x_ -= float(x);
      y_ -= float(y);
    } else {
      Reset();
    }
    return {x, y};
  }

  void Reset() noexcept { x_ = y_ = 0.0f; }

 private:
  static float AddAxis(float total, float delta, float extent) noexcept {
    if (!std::isfinite(delta) || !std::isfinite(extent) || extent <= 0.0f) return total;
    const double scaled = double(delta) * 1020.0 / double(extent);
    return static_cast<float>(std::clamp(double(total) + scaled, -255.0, 255.0));
  }
  float x_ = 0.0f;
  float y_ = 0.0f;
};

[[nodiscard]] inline int32_t ScaleMapPan(float delta, float output_extent) noexcept {
  if (!std::isfinite(delta) || !std::isfinite(output_extent) || output_extent <= 0.0f) {
    return 0;
  }
  const float scaled = std::round(delta * 1020.0f / output_extent);
  if (!std::isfinite(scaled)) {
    return 0;
  }
  const float bounded = std::clamp(scaled, -255.0f, 255.0f);
  return static_cast<int32_t>(bounded);
}

}  // namespace gta4::touch
