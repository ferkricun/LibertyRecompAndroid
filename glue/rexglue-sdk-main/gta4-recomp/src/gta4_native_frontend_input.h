#pragma once

#include <cstdint>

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
struct FrontendActions {
  int32_t map_x = 0;
  int32_t map_y = 0;
  int32_t zoom_steps = 0;
  bool accept = false;
  bool pause = false;
  bool previous = false;
  bool next = false;

  [[nodiscard]] constexpr bool FinalizeNavigation() noexcept {
    if (pause || previous == next) previous = next = false;
    if (!pause && !previous && !next) return false;
    map_x = map_y = zoom_steps = 0;
    accept = false;
    return true;
  }

  [[nodiscard]] constexpr int TakeTabDirection() noexcept {
    const int result = int(next) - int(previous);
    previous = next = false;
    return result;
  }

  constexpr void CancelMap() noexcept {
    map_x = map_y = zoom_steps = 0;
  }
};

}  // namespace gta4::touch
