#pragma once

#include <cstdint>
#include "gta4_frontend_menu_policy.h"
#include "gta4_touch_policy.h"

namespace gta4::touch {

// Guest-thread-only transaction scope. Native menu actions must not survive
// a screen change, a loading transition or the closing of a pause menu.
struct FrontendInputScope {
  uint64_t epoch = 0;
  uint64_t presentation_revision = 0;
  uint32_t screen = 0;
  bool pause_menu = false;

  [[nodiscard]] constexpr bool Matches(
      uint64_t current_epoch, uint64_t current_revision,
      uint32_t current_screen, bool pause_menu_active) const noexcept {
    return epoch == current_epoch && presentation_revision == current_revision &&
           screen == current_screen && (!pause_menu || pause_menu_active);
  }
};

// Keep UI navigation and map gestures in one deterministic batch. Resume
// wins over tab switching; a single tab request wins over map/row actions.
// Opposite tab requests cancel one another.
// Shared output-space geometry for the only visible pause navigation strip.
// Seven tabs stay fixed; PIN is map-only and RESUME uses the last slot(s).
// Retail TOP_position_of_top_line defaults to 0.192; cover the old title
// glyphs and the divider, not just the upper 13% of the image.
inline constexpr float kPauseHeaderHeight = 0.20f;
inline constexpr float kMapCanvasBottom = 0.81f;
inline constexpr float kPauseHeaderSlots = 9.0f;
inline constexpr std::array<const char*, 7> kPauseTabLabels{
    "MAP", "BRIEF", "STATS", "CONTROLS", "AUDIO", "DISPLAY", "GAME"};

inline Rect PauseTabBounds(uint32_t screen) noexcept {
  const auto& screens = frontend_menu::policy::kPauseTabScreens;
  for (size_t i = 0; i < screens.size(); ++i) {
    if (screens[i] != screen) continue;
    constexpr float gap = 0.001f;
    return {float(i) / kPauseHeaderSlots + gap, 0.0f,
            float(i + 1) / kPauseHeaderSlots - gap, kPauseHeaderHeight};
  }
  return {};
}

inline uint32_t HitPauseTab(Point point) noexcept {
  for (uint32_t screen : frontend_menu::policy::kPauseTabScreens) {
    if (PauseTabBounds(screen).contains(point)) return screen;
  }
  return 0;
}

inline Rect PauseHeaderActionBounds(FrontendNavigation action,
                                   uint32_t pause_screen) noexcept {
  const bool map = pause_screen == frontend_menu::policy::kPauseTabScreens.front();
  if (action == FrontendNavigation::kMarker && map)
    return {7.0f / kPauseHeaderSlots, 0.0f, 8.0f / kPauseHeaderSlots, kPauseHeaderHeight};
  if (action == FrontendNavigation::kResume) {
    const float left = pause_screen ? (map ? 8.0f : 7.0f) / kPauseHeaderSlots : 0.82f;
    return {left, 0.0f, 1.0f, kPauseHeaderHeight};
  }
  return {};
}

inline bool PauseHeaderContains(Point point) noexcept {
  return Rect{0.0f, 0.0f, 1.0f, kPauseHeaderHeight}.contains(point);
}

struct FrontendActions {
  int32_t map_x = 0;
  int32_t map_y = 0;
  int32_t zoom_steps = 0;
  bool accept = false;
  bool pause = false;
  bool previous = false;
  bool next = false;
  uint32_t tab_target = 0;
  bool conflicting_tabs = false;

  constexpr void RequestTab(uint32_t target) noexcept {
    if (!frontend_menu::policy::IsPauseTabScreen(target)) return;
    if (tab_target && tab_target != target) conflicting_tabs = true;
    if (!conflicting_tabs) tab_target = target;
  }

  [[nodiscard]] constexpr bool FinalizeNavigation() noexcept {
    if (pause || conflicting_tabs) tab_target = 0;
    if (pause || tab_target || conflicting_tabs || previous == next) previous = next = false;
    if (!pause && !previous && !next && !tab_target) return false;
    map_x = map_y = zoom_steps = 0;
    accept = false;
    return true;
  }

  [[nodiscard]] constexpr int TakeTabDirection() noexcept {
    const int result = int(next) - int(previous);
    previous = next = false;
    return result;
  }

  [[nodiscard]] constexpr uint32_t TakeTabTarget(uint32_t current) noexcept {
    const uint32_t direct = tab_target;
    tab_target = 0;
    const int direction = TakeTabDirection();
    if (pause || conflicting_tabs || !frontend_menu::policy::IsPauseTabScreen(current)) return 0;
    if (direct) return direct != current && frontend_menu::policy::IsPauseTabScreen(direct) ? direct : 0;
    if (!direction) return 0;
    uint32_t target = 0;
    const auto relative = direction < 0 ? frontend_menu::policy::PauseTabDirection::kPrevious
                                        : frontend_menu::policy::PauseTabDirection::kNext;
    return frontend_menu::policy::ResolvePauseTab(current, relative, target) ? target : 0;
  }

  // Activation is not Accept: only deliberate map movement/zoom requests
  // may take focus. Never interfere with a marker, resume or tab transaction.
  [[nodiscard]] constexpr bool WantsMapInteraction() const noexcept {
    return (map_x || map_y || zoom_steps) && !accept && !pause &&
           !previous && !next && !tab_target && !conflicting_tabs;
  }

  constexpr void CancelMap() noexcept {
    map_x = map_y = zoom_steps = 0;
  }
};

// Retail owns exactly three widget slots. A stale/absent allocation must
// never be passed to sub_8229C478, which dereferences the widget table.
inline constexpr uint32_t kRetailFrontendWidgetCount = 3;
[[nodiscard]] constexpr bool ValidMapWidgetSlot(uint32_t slot) noexcept {
  return slot < kRetailFrontendWidgetCount;
}
[[nodiscard]] constexpr bool ShouldActivateMapWidget(
    bool map_admitted, bool scope_current, const FrontendActions& actions,
    uint32_t slot, bool allocated, uint32_t object, bool active) noexcept {
  return map_admitted && scope_current && actions.WantsMapInteraction() &&
         ValidMapWidgetSlot(slot) && allocated && object != 0 &&
         object <= UINT32_MAX - 3109u && !active;
}

}  // namespace gta4::touch
