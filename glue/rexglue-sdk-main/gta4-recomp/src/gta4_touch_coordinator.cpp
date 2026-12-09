#if !defined(GTA4_TOUCH_LEGACY_HOST)
#include "gta4_aspect_hooks.h"
#endif
#include "gta4_touch_coordinator.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

#include <rex/cvar.h>
#include <rex/input/absolute_pointer.h>
#include <rex/input/mnk/encoded_action.h>
#include <rex/input/mnk/controller_compatibility.h>
#include <rex/logging.h>

#include "gta4_init.h"
#include "gta4_input_action_routing.h"
#include "gta4_map_pan_policy.h"
#include "gta4_map_projection.h"
#include "gta4_native_frontend_input.h"
#include "gta4_touch_policy.h"
#include "input/gamepad_touch_overlay.h"
#include "input/context_touch_context.h"
#include "input/context_touch_controls.h"
#include "input/context_touch_radar.h"

REXCVAR_DEFINE_BOOL(gta4_touch_trace, false, "GTA IV/Input/Touch",
                    "Trace joined touch pointer, layout, and retail action transactions");
REXCVAR_DEFINE_DOUBLE(gta4_touch_map_pin_offset_x, gta4::touch::kDefaultMapPinOffsetX, "GTA IV/Input/Touch",
                     "Legacy map pin offset (ignored by native point projection)");
REXCVAR_DEFINE_BOOL(gta4_touch_map_pin_snap_icons, true, "GTA IV/Input/Touch",
                    "Snap map taps to the nearest selectable icon within a small touch radius");
REXCVAR_DEFINE_DOUBLE(gta4_touch_map_pin_snap_radius, 0.035, "GTA IV/Input/Touch",
                     "Map icon snap radius as a fraction of the shorter output side (0 disables)");
REXCVAR_DEFINE_BOOL(gta4_touch_map_full_width, true, "GTA IV/Input/Touch",
                    "Use native full-output map geometry for Android pause-map points and gestures");

namespace {

using gta4::touch::FrontendRow;
using gta4::touch::MapGestureOutput;
using gta4::touch::Point;
using gta4::touch::Rect;
using rex::input::AbsolutePointerEvent;
using rex::input::AbsolutePointerPhase;

constexpr uint32_t kMapScreen = 3;
// Retail IS_PAUSE_MENU_ACTIVE, shared with keyboard input routing.
constexpr uint32_t kPauseMenuVisibleAddress = 0x82BFA144;
constexpr uint32_t kPauseMenuTransitionAddress = 0x82BFA13C;
constexpr uint32_t kCurrentScreenAddress = 0x82BFA124;
constexpr uint32_t kMapZoomLevelAddress = 0x82BF9D88;
constexpr uint32_t kMapZoomMinimum = 0;
constexpr uint32_t kMapZoomMaximum = 5;
// Retail map consumer writes center and reference; map camera setup copies
// center/zoom into its render camera. These addresses come from sub_82252488
// and sub_82149390 (not guessed from device coordinates).
constexpr uint32_t kMapCenter = 0x82BFA358;
constexpr uint32_t kMapReference = 0x82BFA360;
constexpr uint32_t kMapStylePointer = 0x82BF9D98;
constexpr uint32_t kMapCamera = 0x82DF1B60;
constexpr uint32_t kMapCameraPosition = 0x82DF1F50;
constexpr uint32_t kMapWaypointHandle = 0x82BF9EFC;
// Original tile and low-detail map vertex projection return addresses.
constexpr uint32_t kMapTileProjectionCaller = 0x8233A9B8;
constexpr uint32_t kMapOverviewProjectionCaller = 0x82254E10;
// Native point-icon world->screen calls, before queue submission.
constexpr uint32_t kMapPointProjectionCaller = 0x821484EC;
constexpr uint32_t kMapAlternatePointProjectionCaller = 0x82148750;
constexpr uint32_t kMapEntityPointProjectionCaller = 0x82149040;
// Exact inputs read by sub_82333CD0 and sub_821478F8.
constexpr uint32_t kMapProjectionMatrix = kMapCamera + 512;
constexpr uint32_t kMapViewportExtent = 0x82DF0198;
constexpr uint32_t kMapViewportParameters = 0x82AA0A80;
constexpr uint32_t kMapPlaneZ = 0x82000A34;
constexpr uint32_t kMapReciprocalNumerator = 0x820BE8E8;
// Native point-icon queue callers, after retail visibility/projection
// filtering. Retail loops through 1500 entries in sub_82149390.
constexpr uint32_t kMapBlipIconCaller = 0x82148614;
constexpr uint32_t kMapBlipAlternateIconCaller = 0x821487DC;
constexpr uint32_t kMapBlipEntityIconCaller = 0x82149128;
constexpr uint32_t kMapBlipTable = 0x82DF01D0;
constexpr uint32_t kMapPlayerBlipHandle = 0x82AA0A70;
constexpr uint32_t kMapBlipCapacity = 1500;

constexpr uint32_t kFrontendChannel = 0;
constexpr uint32_t kFrontendChannelTableAddress = 0x82CC7BD0;
// Retail channel 0 stores a widget slot, not a widget pointer. The map
// consumer resolves this slot through the same table as sub_8229C478.
constexpr uint32_t kPrimaryFrontendWidgetSlotAddress = 0x82BFA10C;
constexpr uint32_t kFrontendWidgetAllocatedTableAddress = 0x82CC7BDC;
constexpr uint32_t kFrontendWidgetActiveOffset = 3109;
constexpr uint32_t kFrontendHudCaller = 0x8229E7C0;
constexpr uint32_t kFrontendRowVisibleOffset = 2944;
constexpr uint32_t kFrontendRowSelectableOffset = 2964;
constexpr uint32_t kFrontendColumnOffsetBase = 3112;
constexpr uint32_t kFrontendHorizontalBaseOffset = 3120;
constexpr uint32_t kFrontendRowHeightOffset = 3168;
constexpr uint32_t kFrontendRowStride = 60;
constexpr uint32_t kFrontendListStride = 1200;
constexpr uint32_t kFrontendPayloadPresentOffset = 4;
constexpr uint32_t kMaximumFrontendRows = 64;
constexpr uint32_t kMaximumFrontendLists = 16;

constexpr uint32_t kRadarQuadCaller = 0x8233AB4C;
constexpr uint32_t kRadarVertexCount = 4;
constexpr uint32_t kRadarVertexStride = 16;
constexpr uint32_t kRadarVertexXOffset = 0;
constexpr uint32_t kRadarVertexYOffset = 4;

constexpr uint32_t kActionArrayOffset = 2328;
constexpr uint32_t kActionStride = 12;
constexpr uint32_t kActionCurrentOffset = 2;
constexpr uint32_t kLastInputTimeOffset = 4200;
constexpr uint32_t kGameInputTimeAddress = 0x82C6C2A4;
constexpr uint8_t kPressed = 255;

enum class Action : uint32_t {
  kFrontendDown = 64,
  kFrontendUp = 65,
  kFrontendLeft = 66,
  kFrontendRight = 67,
  kMapX = 72,
  kMapY = 73,
  kFrontendPause = 76,
  kFrontendAccept = 77,
};

struct FrontendGeometry {
  uint32_t screen = UINT32_MAX;
  std::vector<FrontendRow> rows;
  uint64_t generation = 1;
};

struct RadarGeometry {
  Rect bounds{};
  uint64_t generation = 1;
};

struct ReplaySnapshot {
  uint64_t epoch = 0;
  uint32_t input_user = 0;
  bool input_user_known = false;
  gta4::touch::FrontendInputScope frontend_scope{};
  gta4::touch::FrontendActions actions{};
  gta4::touch::MapCoordinate screen_delta{};
  std::optional<gta4::touch::MapCoordinate> screen_tap;
  double tap_aspect = 0;
  double tap_width = 0, tap_height = 0;
  std::optional<uint32_t> snapped_blip;
  std::optional<gta4::touch::MapCoordinate> direct_delta, direct_waypoint;
  bool direct_applied = false;
  bool clear_waypoint = false;
  bool frontend_active = false;
  bool map_active = false;
  bool context_controls_active = false;
};

struct VirtualKeySnapshot {
  std::array<uint8_t, 256> down{};
  std::array<uint8_t, 256> pressed{};
  uint64_t epoch = 0;
};

struct RowCapture {
  uint32_t screen = UINT32_MAX;
  uint32_t channel_object = 0;
  std::vector<FrontendRow> rows;
  bool active = false;
};

struct RadarCapture {
  Rect bounds{};
  bool active = false;
  bool has_quad = false;
};

std::mutex g_geometry_mutex;
FrontendGeometry g_frontend_geometry;
RadarGeometry g_radar_geometry;
thread_local RowCapture g_row_capture;
thread_local RadarCapture g_radar_capture;

struct MapProjectionSnapshot {
  gta4::touch::MapProjection projection{};
  gta4::touch::MapCoordinate camera{};
  float zoom = 0;
  uint64_t epoch = 0, revision = 0;
  bool valid = false;
};
struct MapProjectionCapture {
  std::array<gta4::touch::MapProjectionSample, 4> points{};
  gta4::touch::MapCoordinate camera{};
  float zoom = 0;
  uint64_t epoch = 0, revision = 0;
  uint32_t caller = 0;
  size_t count = 0;
};
std::mutex g_map_projection_mutex;
MapProjectionSnapshot g_map_projection;
thread_local MapProjectionCapture g_map_projection_capture;

// Pan and point placement are separate transactions, but their displayed
// coordinates must use the same map canvas and horizontal orientation.
struct MapPinViewSnapshot {
  gta4::touch::MapPointProjection projection{};
  gta4::touch::MapCoordinate camera{};
  float zoom=0;
  uint64_t epoch=0, revision=0;
  bool valid=false;
};
MapPinViewSnapshot g_map_native_pin_projection;
MapPinViewSnapshot g_map_tile_pin_projection;
MapPinViewSnapshot g_map_drawn_pin_projection;
struct MapPinDrawTrace {
  MapPinViewSnapshot view{};
  gta4::touch::MapCoordinate touch{};
  double width=0,height=0;
  uint32_t handle=0;
};
MapPinDrawTrace g_map_pin_draw_trace;

struct MapBlipSnapshot {
  gta4::touch::MapCoordinate world{}, camera{}, native_screen{};
  uint64_t epoch=0, revision=0;
  float zoom=0;
  uint32_t object=0, generation=0;
  bool valid=false;
};
// Only populated by the original point-icon queue, not a scan of arbitrary
// allocated markers. Bounded by retail's actual table capacity.
std::array<MapBlipSnapshot,kMapBlipCapacity> g_map_blips{};

std::mutex g_extension_mutex;
GTA4TouchExtension g_extension;
VirtualKeySnapshot g_virtual_keys;

gta4::touch::FrontendTransaction g_frontend_transaction;
gta4::touch::TapTransaction g_minimap_transaction;
gta4::touch::TapTransaction g_navigation_transaction;
uint32_t g_navigation_tab_target = 0;
std::atomic<uint32_t> g_touch_pause_screen{0};
uint64_t g_hud_presentation_revision = 0;
gta4::touch::TapTransaction g_weapon_transaction;
RadarGeometry g_weapon_geometry;
uint64_t g_weapon_context_generation = 0;
gta4::touch::MapGesture g_map_gesture;
gta4::touch::MapPanAccumulator g_map_pan;

void ResetMapPan() { g_map_pan.Reset(); }
ReplaySnapshot g_replay;
void ClearDirectMapRequest() noexcept {
  g_replay.screen_delta = {};
  g_replay.screen_tap.reset();
  g_replay.tap_aspect = 0;
  g_replay.tap_width = g_replay.tap_height = 0;
  g_replay.snapped_blip.reset();
  g_replay.direct_delta.reset();
  g_replay.direct_waypoint.reset();
  g_replay.clear_waypoint = false;
}
bool g_context_controls_were_active = false;
std::atomic<bool> g_title_input_owned{false};
std::atomic<uint64_t> g_poll_epoch{0};

uint8_t LoadU8(uint8_t* base, uint32_t address) noexcept {
  return *reinterpret_cast<volatile uint8_t*>(base + address);
}

uint32_t LoadU32(uint8_t* base, uint32_t address) noexcept {
  return __builtin_bswap32(*reinterpret_cast<volatile uint32_t*>(base + address));
}

float LoadFloat(uint8_t* base, uint32_t address) noexcept {
  return std::bit_cast<float>(LoadU32(base, address));
}

void StoreU8(uint8_t* base, uint32_t address, uint8_t value) noexcept {
  *reinterpret_cast<volatile uint8_t*>(base + address) = value;
}

void StoreU32(uint8_t* base, uint32_t address, uint32_t value) noexcept {
  *reinterpret_cast<volatile uint32_t*>(base + address) = __builtin_bswap32(value);
}

uint32_t ActionAddress(uint32_t control, Action action) noexcept {
  return control + kActionArrayOffset + static_cast<uint32_t>(action) * kActionStride;
}

uint8_t ReadAction(uint8_t* base, uint32_t control, Action action) noexcept {
  const uint32_t address = ActionAddress(control, action);
  return rex::input::mnk::DecodeActionMagnitude(LoadU8(base, address),
                                                LoadU8(base, address + kActionCurrentOffset));
}

bool MergeButton(uint8_t* base, uint32_t control, Action action, uint8_t requested) noexcept {
  if (!control || !requested) {
    return false;
  }
  const uint32_t address = ActionAddress(control, action);
  const uint8_t polarity = LoadU8(base, address);
  const uint8_t current = LoadU8(base, address + kActionCurrentOffset);
  const uint8_t merged =
      rex::input::mnk::MergeActionMagnitude(polarity, current, requested);
  if (merged == current) {
    return false;
  }
  StoreU8(base, address + kActionCurrentOffset, merged);
  return true;
}

bool MergeSignedAction(uint8_t* base, uint32_t control, Action action,
                       int32_t requested) noexcept {
  if (!control || !requested) {
    return false;
  }
  const uint32_t address = ActionAddress(control, action);
  const auto merge = rex::input::mnk::MergeSignedAction(
      LoadU8(base, address), LoadU8(base, address + kActionCurrentOffset), requested);
  if (!merge.changed) {
    return false;
  }
  StoreU8(base, address + kActionCurrentOffset, merge.encoded);
  return true;
}

bool RectNearlyEqual(const Rect& left, const Rect& right) noexcept {
  if (left.valid() != right.valid()) {
    return false;
  }
  if (!left.valid()) {
    return true;
  }
  return gta4::touch::NearlyEqual(left.left, right.left) &&
         gta4::touch::NearlyEqual(left.top, right.top) &&
         gta4::touch::NearlyEqual(left.right, right.right) &&
         gta4::touch::NearlyEqual(left.bottom, right.bottom);
}

void IncludeRect(Rect& bounds, const Rect& addition) noexcept {
  if (!addition.valid()) {
    return;
  }
  if (!bounds.valid()) {
    bounds = addition;
    return;
  }
  bounds.left = std::min(bounds.left, addition.left);
  bounds.top = std::min(bounds.top, addition.top);
  bounds.right = std::max(bounds.right, addition.right);
  bounds.bottom = std::max(bounds.bottom, addition.bottom);
}

GTA4TouchExtension ReadExtension() noexcept {
  std::lock_guard lock(g_extension_mutex);
  return g_extension;
}

FrontendGeometry ReadFrontendGeometry(uint32_t screen) {
  std::lock_guard lock(g_geometry_mutex);
  if (g_frontend_geometry.screen != screen) return {};
  return g_frontend_geometry;
}

RadarGeometry ReadRadarGeometry() noexcept {
  std::lock_guard lock(g_geometry_mutex);
  return g_radar_geometry;
}

void PublishFrontendGeometry(uint32_t screen, std::vector<FrontendRow> rows) {
  std::sort(rows.begin(), rows.end(), [](const FrontendRow& left, const FrontendRow& right) {
    if (left.channel != right.channel) {
      return left.channel < right.channel;
    }
    return left.row < right.row;
  });
  rows.erase(std::remove_if(rows.begin(), rows.end(), [](const FrontendRow& row) {
               return !row.selectable || !row.bounds.valid();
             }),
             rows.end());

  std::lock_guard lock(g_geometry_mutex);
  if (g_frontend_geometry.screen == screen && gta4::touch::SameFrontendRows(g_frontend_geometry.rows, rows)) {
    return;
  }
  g_frontend_geometry.screen = screen;
  g_frontend_geometry.rows = std::move(rows);
  ++g_frontend_geometry.generation;
  if (REXCVAR_GET(gta4_touch_trace)) {
    REXLOG_INFO("gta4-touch: layout kind=frontend generation={} rows={}",
                g_frontend_geometry.generation, g_frontend_geometry.rows.size());
  }
}

void PublishRadarGeometry(Rect bounds) noexcept {
  std::lock_guard lock(g_geometry_mutex);
  if (RectNearlyEqual(g_radar_geometry.bounds, bounds)) {
    return;
  }
  g_radar_geometry.bounds = bounds;
  ++g_radar_geometry.generation;
  if (REXCVAR_GET(gta4_touch_trace)) {
    REXLOG_INFO(
        "gta4-touch: layout kind=radar generation={} valid={} bounds={:.7g},{:.7g},{:.7g},{:.7g}",
        g_radar_geometry.generation, bounds.valid(), bounds.left, bounds.top, bounds.right,
        bounds.bottom);
  }
}

Point NormalizedPoint(const AbsolutePointerEvent& event) noexcept {
  if (!std::isfinite(event.output_width) || !std::isfinite(event.output_height) ||
      event.output_width <= 0.0f || event.output_height <= 0.0f) {
    return {.x = std::numeric_limits<float>::quiet_NaN(),
            .y = std::numeric_limits<float>::quiet_NaN()};
  }
  return {.x = event.x / event.output_width, .y = event.y / event.output_height};
}

bool FrontendActive(PPCContext& context, uint8_t* base) {
  const bool pause_visible = LoadU8(base, kPauseMenuVisibleAddress) != 0;
  if (pause_visible) {
    return gta4::input::RetailPauseMenuActive(
        pause_visible, LoadU32(base, kPauseMenuTransitionAddress));
  }
  // Other frontend widgets retain their original activation check.
  PPCContext nested = context;
  nested.r3.u32 = kFrontendChannel;
  __imp__sub_8224EEF8(nested, base);
  return nested.r3.u8 != 0;
}

void SelectFrontendRow(PPCContext& context, uint8_t* base, uint32_t channel, uint32_t row,
                       uint64_t epoch, const AbsolutePointerEvent& event) {
  PPCContext nested = context;
  nested.r3.u32 = channel;
  nested.r4.u32 = row;
  __imp__sub_8224EE98(nested, base);
  if (REXCVAR_GET(gta4_touch_trace)) {
    REXLOG_INFO(
        "gta4-touch: epoch={} event={} pointer={} generation={} owner=frontend op=select "
        "channel={} row={}",
        epoch, event.sequence, event.pointer_id, event.generation, channel, row);
  }
}

void AccumulateMapOutput(const MapGestureOutput& output,
                         const AbsolutePointerEvent& event) {
  if (output.cancelled) {
    g_replay.actions.CancelMap();
    ResetMapPan();
    ClearDirectMapRequest();
    return;
  }
  if (!output.consumed) return;
  // Two fingers cannot pan, including an earlier drag in this same poll.
  if (output.pinch) {
    ResetMapPan();
    ClearDirectMapRequest();
  } else if (std::isfinite(event.output_width) && std::isfinite(event.output_height) &&
             event.output_width > 0 && event.output_height > 0) {
    g_map_pan.Add(output.pan_x, output.pan_y, event.output_width, event.output_height);
    const double dx = double(output.pan_x) / event.output_width;
    const double dy = double(output.pan_y) / event.output_height;
    if (std::isfinite(dx) && std::isfinite(dy)) {
      g_replay.screen_delta.x = std::clamp(g_replay.screen_delta.x + dx, -1.0, 1.0);
      g_replay.screen_delta.y = std::clamp(g_replay.screen_delta.y + dy, -1.0, 1.0);
    }
    if (output.waypoint || output.clear_waypoint) {
      const auto point = NormalizedPoint(event);
      if (gta4::touch::MapCanvasContains(point)) {
        if (output.clear_waypoint) {
          g_replay.screen_tap.reset();
          g_replay.clear_waypoint = true;
        } else if (!g_replay.clear_waypoint) {
          g_replay.screen_tap = gta4::touch::MapCoordinate{point.x, point.y};
          g_replay.tap_aspect = double(event.output_width)/event.output_height;
          g_replay.tap_width = event.output_width;
          g_replay.tap_height = event.output_height;
        }
      }
    }
  }
  g_replay.actions.zoom_steps = std::clamp(
      g_replay.actions.zoom_steps + output.zoom_steps, -1, 1);
}

// A navigation contact has a single owner and must not fall through to map
// pan, pinch or row selection. The caller enables this only with visible UI.
bool ProcessNavigationEvent(const AbsolutePointerEvent& event, uint32_t screen, bool direct_tabs) {
  using Navigation = gta4::touch::FrontendNavigation;
  const Point point = NormalizedPoint(event);
  if (event.phase == AbsolutePointerPhase::kDown) {
    if (!std::isfinite(event.output_width) || !std::isfinite(event.output_height) ||
        event.output_width <= 0 || event.output_height <= 0) return false;
    if (direct_tabs) {
      const uint32_t target = gta4::touch::HitPauseTab(point);
      if (target) {
        if (g_navigation_transaction.Begin(event.pointer_id, event.generation, screen, point,
                                           1.0f, 1.0f, gta4::touch::PauseTabBounds(target))) {
          g_navigation_tab_target = target;
        }
        return true;
      }
    }
    const auto resume = gta4::touch::PauseHeaderActionBounds(Navigation::kResume,
                                                             direct_tabs ? screen : 0);
    if (resume.contains(point)) {
      if (g_navigation_transaction.Begin(event.pointer_id, event.generation, screen, point,
                                         1.0f, 1.0f, resume)) {
        g_navigation_tab_target = 0;
      }
      return true;
    }
    // Even gaps in the visible header belong to navigation, not the canvas.
    return direct_tabs && gta4::touch::PauseHeaderContains(point);
  }
  if (!g_navigation_transaction.active() ||
      g_navigation_transaction.pointer_id() != event.pointer_id) return false;
  if (event.phase == AbsolutePointerPhase::kMove) {
    g_navigation_transaction.Move(event.pointer_id, event.generation, screen, point);
  } else if (event.phase == AbsolutePointerPhase::kUp) {
    if (g_navigation_transaction.End(event.pointer_id, event.generation, screen, point)) {
      if (g_navigation_tab_target) {
        if (g_navigation_tab_target != screen) g_replay.actions.RequestTab(g_navigation_tab_target);
      } else {
        g_replay.actions.pause = true;
      }
    }
  } else {
    g_navigation_transaction.Reset();
  }
  return true;
}

void ProcessMapEvent(const AbsolutePointerEvent& event, uint64_t epoch) {
  MapGestureOutput output;
  const Point point{event.x, event.y};
  switch (event.phase) {
    case AbsolutePointerPhase::kDown:
      if (!gta4::touch::MapCanvasContains(NormalizedPoint(event))) return;
      output = g_map_gesture.Down(event.pointer_id, event.generation, point, event.output_width,
                                  event.output_height, event.timestamp_ns);
      break;
    case AbsolutePointerPhase::kMove:
      output = g_map_gesture.Move(event.pointer_id, event.generation, point, event.timestamp_ns);
      break;
    case AbsolutePointerPhase::kUp:
      output = g_map_gesture.Up(event.pointer_id, event.generation, point, event.timestamp_ns);
      break;
    case AbsolutePointerPhase::kCancel:
      output = g_map_gesture.Cancel(event.pointer_id, event.generation);
      break;
  }
  AccumulateMapOutput(output, event);
  if (REXCVAR_GET(gta4_touch_trace) &&
      (output.consumed || output.cancelled || output.waypoint || output.zoom_steps)) {
    REXLOG_INFO(
        "gta4-touch: epoch={} event={} pointer={} generation={} owner=map phase={} "
        "pointer-pan={:.7g},{:.7g} zoom-steps={} pinch={} "
        "waypoint={} clear={} cancelled={} touch={:.5f},{:.5f}",
        epoch, event.sequence, event.pointer_id, event.generation,
        static_cast<uint32_t>(event.phase), output.pan_x, output.pan_y,
        output.zoom_steps, output.pinch, output.waypoint, output.clear_waypoint, output.cancelled,
        NormalizedPoint(event).x, NormalizedPoint(event).y);
  }
}

void ProcessFrontendEvent(PPCContext& context, uint8_t* base,
                          const AbsolutePointerEvent& event, uint64_t epoch,
                          const FrontendGeometry& geometry) {
  const Point point = NormalizedPoint(event);
  const std::optional<FrontendRow> hit =
      gta4::touch::HitTestFrontendRow(geometry.rows, point);
  switch (event.phase) {
    case AbsolutePointerPhase::kDown:
      if (hit && g_frontend_transaction.Begin(event.pointer_id, event.generation,
                                               geometry.generation, *hit)) {
        SelectFrontendRow(context, base, hit->channel, hit->row, epoch, event);
      }
      break;
    case AbsolutePointerPhase::kMove: {
      const auto move = g_frontend_transaction.Move(
          event.pointer_id, event.generation, geometry.generation, hit);
      if (move.selection_changed) {
        SelectFrontendRow(context, base, move.channel, move.row, epoch, event);
      }
      break;
    }
    case AbsolutePointerPhase::kUp:
      if (g_frontend_transaction.End(event.pointer_id, event.generation,
                                     geometry.generation, hit)) {
        g_replay.actions.accept = true;
        if (REXCVAR_GET(gta4_touch_trace)) {
          REXLOG_INFO(
              "gta4-touch: epoch={} event={} pointer={} generation={} owner=frontend op=accept",
              epoch, event.sequence, event.pointer_id, event.generation);
        }
      }
      break;
    case AbsolutePointerPhase::kCancel:
      g_frontend_transaction.Cancel(event.pointer_id, event.generation);
      break;
  }
}

bool ProcessMinimapEvent(const AbsolutePointerEvent& event, uint64_t epoch,
                         const RadarGeometry& radar) {
  const Point point = NormalizedPoint(event);
  if (event.phase == AbsolutePointerPhase::kDown) {
    // Radar vertices and point are both normalized. Keep tap slop in that
    // coordinate space rather than mixing it with guest-pixel output extents.
    if (!g_minimap_transaction.Begin(event.pointer_id, event.generation, radar.generation, point,
                                     1.0f, 1.0f, radar.bounds)) {
      return false;
    }
  } else if (!g_minimap_transaction.active() ||
             g_minimap_transaction.pointer_id() != event.pointer_id) {
    return false;
  } else if (event.phase == AbsolutePointerPhase::kMove) {
    g_minimap_transaction.Move(event.pointer_id, event.generation, radar.generation, point);
  } else if (event.phase == AbsolutePointerPhase::kUp) {
    if (g_minimap_transaction.End(event.pointer_id, event.generation, radar.generation, point)) {
      // The recovered direct-map bootstrap has two caller-dependent setup
      // paths and is not safe to invoke synthetically. Retail Pause is the
      // proven path; it leaves all subsequent map setup in game code.
      g_replay.actions.pause = true;
      if (REXCVAR_GET(gta4_touch_trace)) {
        REXLOG_INFO(
            "gta4-touch: epoch={} event={} pointer={} generation={} owner=minimap op=pause",
            epoch, event.sequence, event.pointer_id, event.generation);
      }
    }
  } else {
    g_minimap_transaction.Reset();
  }
  return true;
}

void UpdateWeaponGeometry(const gta4::input::TouchContextSnapshot& context, bool admitted) {
  Rect bounds;
  if (admitted && context.weapon_hud_bounds) {
    const auto& hud = *context.weapon_hud_bounds;
    bounds = {hud.left, hud.top, hud.right, hud.bottom};
    if (!bounds.valid() || bounds.left < 0.0f || bounds.top < 0.0f ||
        bounds.right > 1.0f || bounds.bottom > 1.0f) bounds = {};
  }
  if (context.generation != g_weapon_context_generation ||
      !RectNearlyEqual(bounds, g_weapon_geometry.bounds)) {
    g_weapon_geometry.bounds = bounds;
    g_weapon_context_generation = context.generation;
    ++g_weapon_geometry.generation;
  }
}

bool ProcessWeaponHudEvent(const AbsolutePointerEvent& event, uint64_t epoch) {
  if (gta4::input::ContextTouchWeaponHudSelectorActive()) {
    // The contextual runtime owns tap/swipe/hold on the observed native icon.
    // Returning false routes this contact to that single input owner below.
    g_weapon_transaction.Reset();
    return false;
  }
  const Point point = NormalizedPoint(event);
  const auto& geometry = g_weapon_geometry;
  if (event.phase == AbsolutePointerPhase::kDown) {
    if (!g_weapon_transaction.Begin(event.pointer_id, event.generation,
                                    geometry.generation, point, 1.0f, 1.0f,
                                    geometry.bounds)) {
      // A second finger on the occupied HUD region must not start a camera
      // gesture underneath the first finger's tap transaction.
      return geometry.bounds.contains(point);
    }
  } else if (!g_weapon_transaction.active() ||
             g_weapon_transaction.pointer_id() != event.pointer_id) {
    return false;
  } else if (event.phase == AbsolutePointerPhase::kMove) {
    g_weapon_transaction.Move(event.pointer_id, event.generation, geometry.generation, point);
  } else if (event.phase == AbsolutePointerPhase::kUp) {
    if (g_weapon_transaction.End(event.pointer_id, event.generation, geometry.generation, point)) {
      gta4::input::QueueContextTouchWeaponCycle(epoch, event.pointer_id);
    }
  } else {
    g_weapon_transaction.Reset();
  }
  return true;
}

void ResetTransactions() noexcept {
  g_navigation_transaction.Reset();
  g_frontend_transaction.Reset();
  g_minimap_transaction.Reset();
  g_weapon_transaction.Reset();
  g_map_gesture.Reset();
  ResetMapPan();
  ClearDirectMapRequest();
}

bool FrontendReplayCurrent(uint8_t* base, uint64_t epoch) noexcept {
  return g_replay.frontend_scope.Matches(
      epoch, gta4::input::ContextTouchPresentationRevision(),
      LoadU32(base, kCurrentScreenAddress),
      gta4::input::RetailPauseMenuActive(LoadU8(base, kPauseMenuVisibleAddress) != 0,
                                         LoadU32(base, kPauseMenuTransitionAddress)));
}

// Read the original projected point mapping without calling guest code or
// mutating the map camera. The matrix is row-major in guest memory, and
// sub_821478F8 treats the input as a row vector before the perspective divide.
std::optional<gta4::touch::MapPointProjection> ReadNativeMapPinProjection(uint8_t* base) noexcept {
  std::array<float,16> matrix;
  for (uint32_t i=0;i<matrix.size();++i) matrix[i]=LoadFloat(base,kMapProjectionMatrix+4*i);
  const double extent_x=LoadFloat(base,kMapViewportExtent+4);
  const double extent_y=LoadFloat(base,kMapViewportExtent);
  return gta4::touch::MapPointProjection::FromNative(
      matrix,LoadFloat(base,kMapPlaneZ),LoadFloat(base,kMapReciprocalNumerator),
      double(LoadFloat(base,kMapViewportParameters+8))*extent_x,
      double(LoadFloat(base,kMapViewportParameters+12))*extent_y,
      float(double(LoadFloat(base,kMapViewportParameters+16))*extent_x),
      float(double(LoadFloat(base,kMapViewportParameters+20))*extent_y));
}
// The Android map's displayed horizontal orientation differs from the
// native point projection (also observed by the tile/pan path). Keep the
// verified native projection intact and convert at the display boundary.
bool MapPinOutputMirrored(const gta4::touch::MapPointProjection& projection) noexcept {
#if defined(__ANDROID__) && !defined(GTA4_TOUCH_LEGACY_HOST)
  const auto left=projection.WorldAt({0.4,0.5});
  const auto right=projection.WorldAt({0.6,0.5});
  return left && right && right->x<left->x;
#else
  (void)projection;
  return false;
#endif
}

#if !defined(GTA4_TOUCH_LEGACY_HOST)
// The pause map is already projected into the full native output. Unlike
// menu text and fixed artwork, its point centers must share that geometry
// with the road tiles and GPS path. Applying the generic 16:9 UI layout
// moves point centers toward the screen midpoint on ultrawide Android.
gta4::aspect::UiContext MapCanvasUi(uint8_t* base) {
  auto layout=gta4::aspect::CurrentUi(base);
  if (!layout.active) layout=gta4::aspect::MenuBodyUi(base);
#if defined(__ANDROID__)
  if (REXCVAR_GET(gta4_touch_map_full_width)) layout.transform={};
#endif
  return layout;
}
#endif

// Reflection is its own inverse. Share the conversion between input,
// icon hit tests and modeled display-space diagnostics.
gta4::touch::MapCoordinate MapPinDisplayPoint(gta4::touch::MapCoordinate point,
                                              bool mirrored) noexcept {
  if (mirrored) point.x=1.0-point.x;
  return point;
}

bool SameMapPinView(const MapPinViewSnapshot& view, uint64_t epoch, uint64_t revision,
                    gta4::touch::MapCoordinate camera, float zoom) noexcept {
  return view.valid && view.revision==revision && view.epoch<=epoch && epoch-view.epoch<=8 &&
      std::isfinite(zoom) && zoom>0 && std::abs(view.zoom-zoom)<=std::max(0.01f,zoom*0.00001f) &&
      gta4::touch::BoundedMapWorld(camera) &&
      std::abs(view.camera.x-camera.x)<=0.01 && std::abs(view.camera.y-camera.y)<=0.01;
}

std::optional<gta4::touch::MapWorldBounds> ReadMapBounds(uint8_t* base) noexcept {
  const uint32_t style = LoadU32(base, kMapStylePointer);
  if (!style || style > UINT32_MAX - 540u) return std::nullopt;
  // Original clamp in sub_82252488: max X/Y and negated min X/Y.
  gta4::touch::MapWorldBounds bounds{
      .left=-LoadFloat(base,style+536), .right=LoadFloat(base,style+528),
      .bottom=-LoadFloat(base,style+540), .top=LoadFloat(base,style+532)};
  return bounds.Valid() ? std::optional{bounds} : std::nullopt;
}

// Caller holds g_map_projection_mutex. Validate current allocation and
// native selectability again; a removed or recycled blip cannot be snapped.
std::optional<uint32_t> FindMapBlip(uint8_t* base, uint64_t epoch,
    const gta4::touch::MapPointProjection& projection, gta4::touch::MapCoordinate tap,
    gta4::touch::MapCoordinate camera, float zoom,
    const gta4::touch::MapWorldBounds& bounds) {
  const uint32_t waypoint=LoadU32(base,kMapWaypointHandle);
  const uint32_t player=LoadU32(base,kMapPlayerBlipHandle);
  // A screen-space radius, not a world-space distance: the touch target
  // stays the same relative screen size while the map is zoomed.
  const double configured_radius=REXCVAR_GET(gta4_touch_map_pin_snap_radius);
  const double radius=std::isfinite(configured_radius) ?
      std::clamp(configured_radius,0.0,0.06) : 0.035;
  if (radius<=0) return std::nullopt;
  double nearest=radius;
  const bool mirrored=MapPinOutputMirrored(projection);
  std::optional<uint32_t> result;
  for (uint32_t index=0;index<kMapBlipCapacity;++index) {
    const auto& b=g_map_blips[index];
    if (!b.valid || b.epoch>epoch || epoch-b.epoch>3 ||
        b.revision!=g_replay.frontend_scope.presentation_revision ||
        std::abs(b.zoom-zoom)>std::max(1.0f,zoom*0.01f) ||
        std::hypot(b.camera.x-camera.x,b.camera.y-camera.y)>1.0 ||
        (waypoint && (waypoint&0xffffu)==index) ||
        (player!=UINT32_MAX && (player&0xffffu)==index) ||
        !bounds.Contains(b.world)) continue;
    const uint32_t object=LoadU32(base,kMapBlipTable+index*4);
    if (!object || object!=b.object || object>UINT32_MAX-92u ||
        (LoadU32(base,object)>>16)!=b.generation || !LoadU8(base,object+8) ||
        !gta4::touch::RetailSelectableMapBlip(LoadU32(base,object+76))) continue;
    // The native queue can clamp offscreen blips to the edge. A clamped
    // icon is not the actual world point at this screen coordinate.
    const auto raw=projection.WithOutputLayout(1,1,0,0);
    if (!raw.MatchesNativeSample({b.world,b.native_screen})) continue;
    const auto native_screen=projection.ScreenAt(b.world);
    if (!native_screen) continue;
    const auto screen=MapPinDisplayPoint(*native_screen,mirrored);
    if (screen.x<0 || screen.x>1 ||
        screen.y<gta4::touch::kPauseHeaderHeight ||
        screen.y>gta4::touch::kMapCanvasBottom) continue;
    const double distance=gta4::touch::MapPinDistance(tap,screen,g_replay.tap_aspect);
    // Strict nearest wins; keep the first candidate on equal distances.
    if (distance<=radius && (!result || distance<nearest)) {
      nearest=distance;
      result=index;
    }
  }
  if (result && REXCVAR_GET(gta4_touch_trace)) {
    const auto& hit=g_map_blips[*result];
    REXLOG_INFO("gta4-touch: epoch={} owner=map-pin-snap blip={} world={},{} distance={} radius={}",
                epoch,*result,hit.world.x,hit.world.y,nearest,radius);
  }
  return result;
}

void PrepareDirectMapRequest(uint8_t* base, uint64_t epoch) {
  if (!g_replay.map_active || !FrontendReplayCurrent(base, epoch) ||
      g_replay.actions.accept || g_replay.actions.pause ||
      g_replay.actions.tab_target || g_replay.actions.conflicting_tabs ||
      g_replay.actions.zoom_steps) {
    ClearDirectMapRequest();
    return;
  }
  const bool pan = g_replay.screen_delta.x != 0 || g_replay.screen_delta.y != 0;
  if (pan) g_replay.clear_waypoint = false;
  if (g_replay.clear_waypoint) {
    g_replay.actions.CancelMap();
    ResetMapPan();
    return; // no projection needed to clear a waypoint
  }
  if (!pan && !g_replay.screen_tap) return;
  MapProjectionSnapshot snapshot;
  MapPinViewSnapshot pin_view;
  {
    std::lock_guard lock(g_map_projection_mutex);
    snapshot = g_map_projection;
    pin_view = g_map_drawn_pin_projection;
  }
  const auto bounds = ReadMapBounds(base);
  const float zoom = LoadFloat(base, 0x82BF9D94);
  const bool fresh = snapshot.valid && snapshot.epoch <= epoch && epoch-snapshot.epoch <= 8 &&
      snapshot.revision == g_replay.frontend_scope.presentation_revision &&
      std::isfinite(zoom) && zoom > 0 && snapshot.zoom > 0 &&
      std::abs(zoom-snapshot.zoom) <= std::max(1.0f, zoom*0.03f) && bounds.has_value();
  if (fresh && pan) {
    const auto delta = snapshot.projection.AlignDisplayedMap().Delta(g_replay.screen_delta);
    if (gta4::touch::BoundedMapWorld(delta)) g_replay.direct_delta = delta;
  } else if (g_replay.screen_tap && bounds) {
    // Invert the verified point-camera projection, accounting for the
    // displayed orientation independently of the camera-pan path.
    const gta4::touch::MapCoordinate camera{LoadFloat(base,kMapCameraPosition),
                                           LoadFloat(base,kMapCameraPosition+4)};
    const float native_zoom=LoadFloat(base,kMapCameraPosition+8);
    const bool current=SameMapPinView(pin_view,epoch,
        g_replay.frontend_scope.presentation_revision,camera,native_zoom) &&
        std::isfinite(zoom) && std::abs(native_zoom-zoom)<=std::max(0.01f,zoom*0.00001f);
    const bool mirrored=current && MapPinOutputMirrored(pin_view.projection);
    const auto native_tap=MapPinDisplayPoint(*g_replay.screen_tap,mirrored);
    auto point=current ? pin_view.projection.WorldAt(native_tap) : std::nullopt;
    if (point && bounds->Contains(*point)) {
      if (REXCVAR_GET(gta4_touch_map_pin_snap_icons)) {
        std::lock_guard lock(g_map_projection_mutex);
        const auto hit=FindMapBlip(base,epoch,pin_view.projection,*g_replay.screen_tap,
                                  camera,native_zoom,*bounds);
        if (hit) {
          point=g_map_blips[*hit].world;
          g_replay.snapped_blip=hit;
        }
      }
      g_replay.direct_waypoint=*point;
    }
    if (REXCVAR_GET(gta4_touch_trace)) {
      const auto roundtrip=point ? pin_view.projection.ScreenAt(*point) : std::nullopt;
      const auto modeled=roundtrip ? MapPinDisplayPoint(*roundtrip,mirrored) :
                                    gta4::touch::MapCoordinate{};
      REXLOG_INFO("gta4-touch: epoch={} owner=map-pin-native touch={},{} world={},{} predicted={},{} current={} snapped={} matrix-epoch={} native-zoom={} ui={},{},{},{} reflected-x={} projection-input={},{}",
                  epoch,g_replay.screen_tap->x,g_replay.screen_tap->y,
                  point?point->x:0,point?point->y:0,
                  modeled.x,modeled.y,
                  current,bool(g_replay.snapped_blip),pin_view.epoch,native_zoom,
                  pin_view.projection.scale_x,pin_view.projection.scale_y,
                  pin_view.projection.offset_x,pin_view.projection.offset_y,
                   mirrored,native_tap.x,native_tap.y);
      // Separate, independently fitted tile samples provide a world-space
      // reference; the point projection round trip alone cannot detect a
      // mismatch between the street geometry and the point-sprite pass.
      if (point && current && fresh &&
          std::hypot(snapshot.camera.x-camera.x,snapshot.camera.y-camera.y)<=0.01 &&
          std::abs(snapshot.zoom-native_zoom)<=std::max(0.01f,native_zoom*0.00001f)) {
        const auto tile=snapshot.projection.AlignDisplayedMap().ScreenAt(*point);
        if (tile) {
          REXLOG_INFO("gta4-touch: epoch={} owner=map-pin-map-reference tile={},{} touch={},{} delta-px={},{} tile-epoch={} snapped={}",
                      epoch,tile->x,tile->y,g_replay.screen_tap->x,g_replay.screen_tap->y,
                      (tile->x-g_replay.screen_tap->x)*g_replay.tap_width,
                      (tile->y-g_replay.screen_tap->y)*g_replay.tap_height,snapshot.epoch,
                      bool(g_replay.snapped_blip));
        }
      }
    }
  }
  if (g_replay.direct_delta) {
    // The native controller is not also driven by the same touch.
    g_replay.actions.map_x = g_replay.actions.map_y = 0;
  } else if (pan) {
    // Retail's controller-axis fallback has its own directional convention.
    // Do not change that path based on the observed projection reflection.
    g_replay.actions.map_x = gta4::touch::MapFallbackAxis(g_replay.actions.map_x);
    g_replay.actions.map_y = gta4::touch::MapFallbackAxis(g_replay.actions.map_y);
  }
  if (REXCVAR_GET(gta4_touch_trace) && !g_replay.direct_delta && !g_replay.direct_waypoint) {
    REXLOG_INFO("gta4-touch: epoch={} owner=map-projection unavailable fresh={} pan={} tap={} snapshot-epoch={} zoom={}/{}",
                epoch,fresh,pan,bool(g_replay.screen_tap),snapshot.epoch,zoom,snapshot.zoom);
  }
}

// Called on the guest input thread after navigation arbitration, before
// publishing this poll's map actions. Do not simulate SELECT: that action
// has unrelated frontend and waypoint semantics. Use retail's own widget
// activation helper (the gate tested by sub_82252488).
void ActivateTouchMapWidget(PPCContext& context, uint8_t* base, uint64_t epoch,
                            bool map_admitted) {
  auto focus_actions = g_replay.actions;
  if (g_replay.direct_delta) focus_actions.map_x = 1;
  if (!base || !map_admitted || !g_replay.map_active ||
      !g_replay.frontend_scope.pause_menu || !FrontendReplayCurrent(base, epoch) ||
      !focus_actions.WantsMapInteraction() ||
      !rex::input::TouchPointerInputActive() || !rex::input::TouchControlsActive() ||
      GTA4_TouchTitleInputOwned() || gta4::input::ContextTouchEditorCapturesInput() ||
      gta4::input::GamepadTouchLayoutSelected()) return;
  const uint32_t slot = LoadU32(base, kPrimaryFrontendWidgetSlotAddress);
  if (!gta4::touch::ValidMapWidgetSlot(slot)) return;
  const bool allocated = LoadU8(base, kFrontendWidgetAllocatedTableAddress + slot) != 0;
  if (!allocated) return;
  const uint32_t object = LoadU32(base, kFrontendChannelTableAddress + slot * sizeof(uint32_t));
  if (!object || object > UINT32_MAX - kFrontendWidgetActiveOffset) return;
  const bool active = LoadU8(base, object + kFrontendWidgetActiveOffset) != 0;
  if (!gta4::touch::ShouldActivateMapWidget(map_admitted, true, focus_actions,
                                           slot, allocated, object, active)) return;

  PPCContext nested = context;
  nested.r3.u32 = slot;
  __imp__sub_8229C478(nested, base);
  const bool observed = LoadU8(base, object + kFrontendWidgetActiveOffset) != 0;
  if (REXCVAR_GET(gta4_touch_trace)) {
    REXLOG_INFO(
        "gta4-touch: epoch={} owner=map-activation slot={} widget={:08X} "
        "active={}->{} pan={}/{} zoom={} accept={}",
        epoch, slot, object, active, observed, g_replay.actions.map_x,
        g_replay.actions.map_y, g_replay.actions.zoom_steps, g_replay.actions.accept);
  }
}

void ApplyMapZoom(uint8_t* base, uint64_t epoch) noexcept {
  if (!g_replay.actions.zoom_steps || !g_replay.map_active) {
    return;
  }
  const uint32_t before = LoadU32(base, kMapZoomLevelAddress);
  const int32_t bounded_before = static_cast<int32_t>(std::min(before, kMapZoomMaximum));
  const int32_t after = std::clamp(bounded_before + g_replay.actions.zoom_steps,
                                   static_cast<int32_t>(kMapZoomMinimum),
                                   static_cast<int32_t>(kMapZoomMaximum));
  if (after == bounded_before) {
    return;
  }
  StoreU32(base, kMapZoomLevelAddress, static_cast<uint32_t>(after));
  if (REXCVAR_GET(gta4_touch_trace)) {
    REXLOG_INFO("gta4-touch: epoch={} owner=map op=zoom level={}->{} steps={}", epoch, before,
                after, g_replay.actions.zoom_steps);
  }
}

void FreezeVirtualKeys(const GTA4TouchExtension& extension, uint64_t epoch,
                       bool controls_active) noexcept {
  const uint64_t revision = gta4::input::ContextTouchPresentationRevision();
  VirtualKeySnapshot snapshot;
  snapshot.epoch = epoch;
  if (controls_active && extension.collect_virtual_keys) {
    extension.collect_virtual_keys(epoch, snapshot.down, snapshot.pressed);
  }
  const bool gameplay_admitted = gta4::input::ContextTouchGameplayInputAdmitted();
  if (!gameplay_admitted) snapshot = {};
  std::lock_guard lock(g_extension_mutex);
  // A presentation transition can cancel input while collection is in flight.
  // Recheck under the same lock used by immediate cancellation so an old poll
  // cannot republish held keys after the cancellation has completed.
  const bool current = revision == gta4::input::ContextTouchPresentationRevision();
  const bool active = controls_active && gameplay_admitted && current &&
      !GTA4_TouchTitleInputOwned();
  if (!active) snapshot = {};
  g_virtual_keys = snapshot;
  rex::input::mnk::PublishVirtualControllerCompatibilityKeys(0, snapshot.down, active);
}

void DisableContextControls(const GTA4TouchExtension& extension,
                            PPCContext& context, uint8_t* base,
                            uint64_t epoch) noexcept {
  if (g_context_controls_were_active && extension.on_controls_disabled) {
    extension.on_controls_disabled(context, base, epoch);
  }
  g_context_controls_were_active = false;
}

}  // namespace

void GTA4_RegisterTouchExtension(GTA4TouchExtension extension) noexcept {
  std::lock_guard lock(g_extension_mutex);
  g_extension = extension;
}

void GTA4_TouchConsumePoll(PPCContext& context, uint8_t* base, uint64_t epoch) {
  g_replay = {.epoch = epoch};
  g_poll_epoch.store(epoch, std::memory_order_release);
  const GTA4TouchExtension extension = ReadExtension();
  const uint32_t screen = LoadU32(base, kCurrentScreenAddress);
  const bool frontend_active = FrontendActive(context, base);
  const bool map_active = frontend_active && screen == kMapScreen;
  // Native screens can change without leaving the frontend or changing the
  // captured presentation mode. Never complete a tap on a different page.
  static uint32_t previous_screen = screen;
  if (previous_screen != screen) {
    ResetTransactions();
    previous_screen = screen;
  }
  gta4::input::CaptureTouchContext(context, base, epoch, frontend_active, map_active);
  const uint64_t presentation_revision = gta4::input::ContextTouchPresentationRevision();
  if (g_hud_presentation_revision != presentation_revision) {
    // A complete loading/cutscene transition may occur between input polls.
    // No HUD, frontend or map gesture may survive a presentation transition.
    ResetTransactions();
    g_hud_presentation_revision = presentation_revision;
  }
  g_replay.frontend_scope = {
      .epoch = epoch, .presentation_revision = presentation_revision,
      .screen = screen, .pause_menu = LoadU8(base, kPauseMenuVisibleAddress) != 0};
  const auto touch_context = gta4::input::GetTouchContextSnapshot();
  g_replay.input_user = touch_context.input_user;
  g_replay.input_user_known = touch_context.input_user_known;
  const bool pointer_input_active = rex::input::TouchPointerInputActive();
  const bool controls_active = rex::input::TouchControlsActive();
  const bool title_input_owned = GTA4_TouchTitleInputOwned();
  const bool editor_captures = gta4::input::ContextTouchEditorCapturesInput();



  // Native menu rows stay directly touchable when the gameplay overlay is
  // Off, including the native setting needed to turn it back on. Focus and
  // host/title modal ownership still gate every guest pointer transaction.
  // The on-screen gamepad (gta4_touch_layout=gamepad) reads its own fingers
  // and drives the title like a controller; touches are not game input then.
  if (!pointer_input_active || title_input_owned || gta4::input::GamepadTouchLayoutSelected() ||
      (!controls_active && !frontend_active && !editor_captures)) {
    AbsolutePointerEvent discarded;
    while (rex::input::TryDequeueAbsolutePointerEvent(&discarded)) {
    }
    ResetTransactions();
    g_touch_pause_screen.store(0, std::memory_order_release);
    DisableContextControls(extension, context, base, epoch);
    FreezeVirtualKeys(extension, epoch, false);
    return;
  }

  const bool frontend_navigation_active = frontend_active && !editor_captures;
  const bool navigation_buttons_active = frontend_active && !editor_captures &&
      controls_active && touch_context.valid && touch_context.input_user_known &&
      !touch_context.loading && !touch_context.cutscene;
  const bool direct_tabs = navigation_buttons_active && g_replay.frontend_scope.pause_menu &&
      gta4::frontend_menu::policy::IsPauseTabScreen(screen);
  g_touch_pause_screen.store(direct_tabs ? screen : 0, std::memory_order_release);
  if (!navigation_buttons_active) g_navigation_transaction.Reset();
  const bool context_controls_active = editor_captures || (!frontend_active && controls_active);
  if (context_controls_active && extension.begin_poll) {
    extension.begin_poll(context, base, epoch, frontend_active, map_active);
  }
  const bool gameplay_active = !frontend_active && controls_active && !editor_captures &&
      gta4::input::ContextTouchGameplayInputAdmitted();
  g_replay.frontend_active = frontend_navigation_active;
  // No hidden canvas gestures while controls are off or the pause UI is not admitted.
  g_replay.map_active = map_active && direct_tabs;
  g_replay.context_controls_active = context_controls_active;
  const FrontendGeometry frontend =
      frontend_navigation_active ? ReadFrontendGeometry(screen) : FrontendGeometry{};
  const RadarGeometry radar = gameplay_active ? ReadRadarGeometry() : RadarGeometry{};
  UpdateWeaponGeometry(touch_context, gameplay_active &&
      gta4::input::ContextTouchWeaponCycleAdmitted());

  if (!frontend_navigation_active) {
    g_frontend_transaction.Reset();
  }
  if (!g_replay.map_active) {
    g_map_gesture.Reset();
    ResetMapPan();
  }
  if (!gameplay_active) {
    g_minimap_transaction.Reset();
    g_weapon_transaction.Reset();
  }
  if (!context_controls_active) {
    DisableContextControls(extension, context, base, epoch);
  }

  AbsolutePointerEvent event;
  while (rex::input::TryDequeueAbsolutePointerEvent(&event)) {
    if (editor_captures) {
      // The whole gesture belongs to the editor, including unused screen
      // space and the noninteractive fade after Done.
      if (extension.on_pointer_event) extension.on_pointer_event(event, context, base, epoch);
      continue;
    }
    if (navigation_buttons_active && ProcessNavigationEvent(event, screen, direct_tabs)) continue;
    if (map_active) {
      // Canvas owns contacts outside the header. Stale retail list geometry
      // must not accept or switch pages on a map drag.
      if (g_replay.map_active) ProcessMapEvent(event, epoch);
      continue;
    }
    if (frontend_navigation_active) {
      ProcessFrontendEvent(context, base, event, epoch, frontend);
      continue;
    }
    if (gameplay_active && ProcessMinimapEvent(event, epoch, radar)) {
      continue;
    }
    if (gameplay_active && ProcessWeaponHudEvent(event, epoch)) {
      continue;
    }
    if (!frontend_active && context_controls_active && extension.on_pointer_event) {
      extension.on_pointer_event(event, context, base, epoch);
    }
  }

  if (g_replay.map_active) {
    const auto pan = g_map_pan.Take(g_map_gesture.active());
    g_replay.actions.map_x = pan[0];
    g_replay.actions.map_y = pan[1];
    if (g_replay.actions.accept) {
      // Native accept must not combine with simultaneous canvas gestures.
      g_replay.actions.CancelMap();
      g_map_gesture.Reset();
      ResetMapPan();
      ClearDirectMapRequest();
    }
  } else {
    ResetMapPan();
  }
  if (g_replay.frontend_active) {
    if (!FrontendReplayCurrent(base, epoch)) {
      g_replay.actions = {};
      ResetTransactions();
    } else if (g_replay.actions.FinalizeNavigation()) {
      // No old drag, row acceptance or zoom may accompany a tab/exit.
      ResetTransactions();
    }
  }
  PrepareDirectMapRequest(base, epoch);
  ActivateTouchMapWidget(context, base, epoch, direct_tabs && screen == kMapScreen);
  ApplyMapZoom(base, epoch);
  if (context_controls_active) {
    g_context_controls_were_active = true;
  }
  FreezeVirtualKeys(extension, epoch, context_controls_active);
}

// Re-check the retail gate immediately before the real map consumer.
void GTA4_TouchEnsureMapWidgetActive(PPCContext& context, uint8_t* base, uint64_t epoch) {
  if (!base || LoadU32(base, kCurrentScreenAddress) != kMapScreen) return;
  ActivateTouchMapWidget(context, base, epoch, true);
  // The original map consumer is the only place direct requests are applied.
  // One write/call per poll, after native navigation arbitration; retail still
  // owns all subsequent rendering, clamping and marker lifecycle.
  if (g_replay.direct_applied || !g_replay.map_active ||
      !FrontendReplayCurrent(base, epoch) || !g_replay.frontend_scope.pause_menu ||
      !g_replay.input_user_known || !rex::input::TouchPointerInputActive() ||
      !rex::input::TouchControlsActive() || GTA4_TouchTitleInputOwned() ||
      gta4::input::ContextTouchEditorCapturesInput() ||
      gta4::input::GamepadTouchLayoutSelected() || g_replay.actions.accept ||
      g_replay.actions.pause || g_replay.actions.tab_target ||
      g_replay.actions.conflicting_tabs) return;
  if (!g_replay.direct_delta && !g_replay.direct_waypoint && !g_replay.clear_waypoint) return;
  g_replay.direct_applied = true;
  if (g_replay.clear_waypoint) {
    const uint32_t before = LoadU32(base,kMapWaypointHandle);
    if (before) {
      PPCContext nested = context;
      __imp__sub_8224F9D0(nested,base);
    }
    if (REXCVAR_GET(gta4_touch_trace))
      REXLOG_INFO("gta4-touch: epoch={} owner=map-clear-pin handle={:08X}->{:08X}",
                  epoch,before,LoadU32(base,kMapWaypointHandle));
    return;
  }
  const auto bounds = ReadMapBounds(base);
  if (!bounds) return;
  if (g_replay.direct_delta) {
    const gta4::touch::MapCoordinate before{LoadFloat(base,kMapCenter),LoadFloat(base,kMapCenter+4)};
    if (!gta4::touch::BoundedMapWorld(before)) return;
    const auto delta = *g_replay.direct_delta;
    // Content follows the finger: move the camera opposite the world delta.
    const auto after = bounds->Clamp({before.x-delta.x,before.y-delta.y});
    for (uint32_t address : {kMapCenter,kMapReference}) {
      StoreU32(base,address,std::bit_cast<uint32_t>(float(after.x)));
      StoreU32(base,address+4,std::bit_cast<uint32_t>(float(after.y)));
    }
    if (REXCVAR_GET(gta4_touch_trace))
      REXLOG_INFO("gta4-touch: epoch={} owner=map-direct-pan delta={},{} center={},{}->{},{}",
                  epoch,delta.x,delta.y,before.x,before.y,after.x,after.y);
  } else if (g_replay.direct_waypoint && bounds->Contains(*g_replay.direct_waypoint)) {
    const auto point = *g_replay.direct_waypoint;
    const uint32_t before = LoadU32(base,kMapWaypointHandle);
    // Retail's own removal and creation routines. A snapped touch already
    // has the exact destination coordinates; r6=0 bypasses the unrelated
    // controller-selected blip (sub_8224F8A8, file 9).
    PPCContext nested = context;
    __imp__sub_8224F9D0(nested,base);
    nested = context;
    nested.r3.u32 = 8;
    nested.r6.u32 = 0;
    nested.f1.f64 = point.x;
    nested.f2.f64 = point.y;
    __imp__sub_8224F8A8(nested,base);
    if (REXCVAR_GET(gta4_touch_trace)) {
      const uint32_t handle=LoadU32(base,kMapWaypointHandle);
      {
        std::lock_guard lock(g_map_projection_mutex);
        g_map_pin_draw_trace={.view=g_map_drawn_pin_projection,.touch=*g_replay.screen_tap,
                              .width=g_replay.tap_width,.height=g_replay.tap_height,.handle=handle};
      }
      REXLOG_INFO("gta4-touch: epoch={} owner=map-direct-pin touch={},{} world={},{} handle={:08X}->{:08X} snapped={} blip={}",
                  epoch,g_replay.screen_tap->x,g_replay.screen_tap->y,point.x,point.y,
                  before,handle,bool(g_replay.snapped_blip),
                  g_replay.snapped_blip.value_or(UINT32_MAX));
      const uint32_t index=handle&0xffffu;
      if (handle && handle!=UINT32_MAX && index<kMapBlipCapacity) {
        const uint32_t object=LoadU32(base,kMapBlipTable+index*4);
        if (object && object<=UINT32_MAX-92u && LoadU32(base,object+4)==handle) {
          // sub_82147F48 reads +48/+52 for active objects or +32/+36 otherwise.
          const uint32_t pos=object+(LoadU8(base,object+8)?48u:32u);
          const gta4::touch::MapCoordinate stored{LoadFloat(base,pos),LoadFloat(base,pos+4)};
          if (gta4::touch::BoundedMapWorld(stored))
            REXLOG_INFO("gta4-touch: epoch={} owner=map-pin-stored world={},{} error-world={},{}",
                        epoch,stored.x,stored.y,stored.x-point.x,stored.y-point.y);
        }
      }
    }
  }
}

bool GTA4_TouchMapPanPending(uint64_t epoch) noexcept {
  return g_replay.epoch == epoch && g_replay.map_active &&
      (g_replay.actions.map_x || g_replay.actions.map_y ||
       g_replay.direct_delta || g_replay.direct_waypoint || g_replay.clear_waypoint);
}

uint32_t GTA4_TouchPauseScreen() noexcept {
  return g_touch_pause_screen.load(std::memory_order_acquire);
}

uint32_t GTA4_TouchTakePauseTabTarget(uint8_t* base, uint64_t epoch) {
  if (g_replay.epoch != epoch || !g_replay.frontend_active) return 0;
  const uint32_t target = g_replay.actions.TakeTabTarget(g_replay.frontend_scope.screen);
  if (!target || !base || !g_replay.frontend_scope.pause_menu ||
      !FrontendReplayCurrent(base, epoch) ||
      !rex::input::TouchPointerInputActive() || !rex::input::TouchControlsActive() ||
      GTA4_TouchTitleInputOwned() || gta4::input::ContextTouchEditorCapturesInput()) {
    return 0;
  }
  return target;
}

void GTA4_TouchObserveControlReplay(PPCContext& context, uint8_t* base, uint32_t control,
                                    uint32_t caller, uint64_t epoch) {
  if (!base || !control || uint64_t{control} + 3412 + sizeof(uint32_t) >
                              uint64_t{UINT32_MAX} + 1) {
    return;
  }

  const bool touch_replay_enabled =
      g_replay.epoch == epoch && g_replay.input_user_known &&
      LoadU32(base, control + 3412) == g_replay.input_user &&
      rex::input::TouchPointerInputActive() && !GTA4_TouchTitleInputOwned() &&
      ((g_replay.frontend_active || g_replay.map_active)
           ? FrontendReplayCurrent(base, epoch)
           : gta4::input::ContextTouchGameplayInputAdmitted()) &&
      !gta4::input::ContextTouchEditorCapturesInput();
  if (!touch_replay_enabled && g_replay.epoch == epoch && g_replay.map_active &&
      (g_replay.actions.map_x || g_replay.actions.map_y) && REXCVAR_GET(gta4_touch_trace)) {
    REXLOG_INFO(
        "gta4-touch: epoch={} owner=map-replay rejected caller={:08X} control={:08X} "
        "screen={}->{} user={}->{} requested={}/{}",
        epoch, caller, control, g_replay.frontend_scope.screen,
        LoadU32(base, kCurrentScreenAddress), g_replay.input_user,
        LoadU32(base, control + 3412), g_replay.actions.map_x, g_replay.actions.map_y);
  }
  const bool controller_navigation =
      ReadAction(base, control, Action::kFrontendDown) ||
      ReadAction(base, control, Action::kFrontendUp) ||
      ReadAction(base, control, Action::kFrontendLeft) ||
      ReadAction(base, control, Action::kFrontendRight);
  if (controller_navigation && touch_replay_enabled && g_replay.frontend_active &&
      !g_replay.actions.previous && !g_replay.actions.next && !g_replay.actions.tab_target) {
    ResetTransactions();
    // Navigation observed during the same immutable replay wins over a touch
    // selection, including a complete Down+Up transaction drained this poll.
    g_replay.actions.accept = false;
  }


  bool changed = false;
  if (touch_replay_enabled) {
    if (g_replay.map_active) {
      const bool trace_pan = REXCVAR_GET(gta4_touch_trace) &&
          (g_replay.actions.map_x || g_replay.actions.map_y);
      const uint32_t x_address = ActionAddress(control, Action::kMapX);
      const uint32_t y_address = ActionAddress(control, Action::kMapY);
      const uint8_t before_x = trace_pan ? LoadU8(base, x_address + kActionCurrentOffset) : 0;
      const uint8_t before_y = trace_pan ? LoadU8(base, y_address + kActionCurrentOffset) : 0;
      const bool changed_x = MergeSignedAction(base, control, Action::kMapX, g_replay.actions.map_x);
      const bool changed_y = MergeSignedAction(base, control, Action::kMapY, g_replay.actions.map_y);
      changed |= changed_x || changed_y;
      if (trace_pan) {
        REXLOG_INFO(
            "gta4-touch: epoch={} owner=map-replay caller={:08X} control={:08X} "
            "requested={}/{} polarity={}/{} raw-x={}->{} raw-y={}->{} changed={}/{}",
            epoch, caller, control, g_replay.actions.map_x, g_replay.actions.map_y,
            unsigned(LoadU8(base, x_address)), unsigned(LoadU8(base, y_address)),
            unsigned(before_x), unsigned(LoadU8(base, x_address + kActionCurrentOffset)),
            unsigned(before_y), unsigned(LoadU8(base, y_address + kActionCurrentOffset)),
            changed_x, changed_y);
      }
    }
    changed |= MergeButton(base, control, Action::kFrontendAccept,
                           g_replay.actions.accept ? kPressed : 0);
    changed |= MergeButton(base, control, Action::kFrontendPause,
                           g_replay.actions.pause && rex::input::TouchControlsActive() ? kPressed : 0);
  }
  if (changed) {
    StoreU32(base, control + kLastInputTimeOffset, LoadU32(base, kGameInputTimeAddress));
  }

  const GTA4TouchExtension extension = ReadExtension();
  if (extension.on_control_replay && touch_replay_enabled &&
      g_replay.context_controls_active) {
    extension.on_control_replay(context, base, control, caller, epoch);
  }

  if (REXCVAR_GET(gta4_touch_trace) &&
      (changed || controller_navigation) && touch_replay_enabled) {
    REXLOG_INFO(
        "gta4-touch: epoch={} owner=replay caller={:08X} control={:08X} "
        "map={}/{} accept={} pause={} changed={} controller-nav={}",
        epoch, caller, control, g_replay.actions.map_x, g_replay.actions.map_y, g_replay.actions.accept, g_replay.actions.pause,
        changed, controller_navigation);
  }
}

uint64_t GTA4_TouchCurrentEpoch() noexcept {
  return g_poll_epoch.load(std::memory_order_acquire);
}

bool GTA4_TouchVirtualKeyDown(uint16_t key) noexcept {
  const uint64_t revision = gta4::input::ContextTouchPresentationRevision();
  if (GTA4_TouchTitleInputOwned() || !rex::input::TouchControlsActive() ||
      !gta4::input::ContextTouchGameplayInputAdmitted()) {
    return false;
  }
  std::lock_guard lock(g_extension_mutex);
  return revision == gta4::input::ContextTouchPresentationRevision() &&
      key < g_virtual_keys.down.size() && g_virtual_keys.down[key] != 0;
}

bool GTA4_TouchVirtualKeyPressed(uint64_t epoch, uint16_t key) noexcept {
  const uint64_t revision = gta4::input::ContextTouchPresentationRevision();
  if (GTA4_TouchTitleInputOwned() || !rex::input::TouchControlsActive() ||
      !gta4::input::ContextTouchGameplayInputAdmitted()) {
    return false;
  }
  std::lock_guard lock(g_extension_mutex);
  return revision == gta4::input::ContextTouchPresentationRevision() &&
         g_virtual_keys.epoch == epoch && key < g_virtual_keys.pressed.size() &&
         g_virtual_keys.pressed[key] != 0;
}

void GTA4_CancelTouchGameplayReplay() noexcept {
  std::lock_guard lock(g_extension_mutex);
  g_virtual_keys = {};
  rex::input::mnk::PublishVirtualControllerCompatibilityKeys(0, {}, false);
}

void GTA4_SetTouchTitleInputOwned(bool owned) noexcept {
  g_title_input_owned.store(owned, std::memory_order_release);
  if (owned) GTA4_CancelTouchGameplayReplay();
}

bool GTA4_TouchTitleInputOwned() noexcept {
  return g_title_input_owned.load(std::memory_order_acquire);
}

void GTA4_TouchObserveHudSubmit(const PPCContext& context, uint8_t* base) noexcept {
  if (!g_row_capture.active || context.lr != kFrontendHudCaller ||
      !g_row_capture.channel_object) {
    return;
  }
  const uint32_t row = context.r23.u32;
  const uint32_t list = context.r28.u32;
  if (row >= kMaximumFrontendRows || list >= kMaximumFrontendLists ||
      !LoadU8(base, g_row_capture.channel_object + kFrontendRowVisibleOffset + row) ||
      !LoadU8(base, g_row_capture.channel_object + kFrontendRowSelectableOffset + row)) {
    return;
  }
  const uint32_t payload_address =
      g_row_capture.channel_object + row * kFrontendRowStride + list * kFrontendListStride +
      kFrontendPayloadPresentOffset;
  if (!LoadU8(base, payload_address)) {
    return;
  }

  const float text_x = static_cast<float>(context.f1.f64);
  const float text_y = static_cast<float>(context.f2.f64);
  const float horizontal_base =
      LoadFloat(base, g_row_capture.channel_object + kFrontendHorizontalBaseOffset);
  float cell_left = horizontal_base;
  for (uint32_t prior = 0; prior < list; ++prior) {
    cell_left += LoadFloat(base, g_row_capture.channel_object + kFrontendColumnOffsetBase +
                                    prior * sizeof(float));
  }
  const float column_width = LoadFloat(
      base, g_row_capture.channel_object + kFrontendColumnOffsetBase + list * sizeof(float));
  const float row_height =
      std::abs(LoadFloat(base, g_row_capture.channel_object + kFrontendRowHeightOffset));
  if (!std::isfinite(text_x) || !std::isfinite(text_y) || !std::isfinite(horizontal_base) ||
      !std::isfinite(cell_left) || !std::isfinite(column_width) ||
      !std::isfinite(row_height) || row_height <= 0.0f) {
    return;
  }

  const float cell_right = cell_left + column_width;
  const float padding = row_height * 0.5f;
  Rect cell{
      .left = std::min({cell_left, cell_right, text_x}) - padding,
      .top = text_y - row_height * 0.5f,
      .right = std::max({cell_left, cell_right, text_x}) + padding,
      .bottom = text_y + row_height * 0.5f,
  };
#if !defined(GTA4_TOUCH_LEGACY_HOST)
  const auto layout = gta4::aspect::CurrentUi(base);
  const auto mapped = layout.transform.Map(gta4::aspect::Rect{cell.left, cell.top, cell.right, cell.bottom});
  cell = {.left = float(mapped.left), .top = float(mapped.top),
          .right = float(mapped.right), .bottom = float(mapped.bottom)};
#endif
  if (!cell.valid()) {
    return;
  }

  auto found = std::find_if(g_row_capture.rows.begin(), g_row_capture.rows.end(),
                            [row](const FrontendRow& candidate) {
                              return candidate.channel == kFrontendChannel &&
                                     candidate.row == row;
                            });
  if (found == g_row_capture.rows.end()) {
    g_row_capture.rows.push_back({.bounds = cell,
                                  .channel = kFrontendChannel,
                                  .row = row,
                                  .selectable = true});
  } else {
    IncludeRect(found->bounds, cell);
  }
}

void GTA4_TouchCaptureFrontendDraw(PPCContext& context, uint8_t* base,
                                   GTA4GuestFunction draw_function) {
#if !defined(GTA4_TOUCH_LEGACY_HOST)
  const gta4::aspect::Scope aspect_scope(gta4::aspect::MenuBodyUi(base));
  const gta4::aspect::FrontendLayoutScope adaptive_columns(context, base);
#endif
  RowCapture previous = std::move(g_row_capture);
  g_row_capture = {};
  if (context.r3.u32 == kFrontendChannel) {
    g_row_capture.active = true;
    g_row_capture.screen = LoadU32(base, kCurrentScreenAddress);
    g_row_capture.channel_object =
        LoadU32(base, kFrontendChannelTableAddress + context.r3.u32 * sizeof(uint32_t));
  }
  draw_function(context, base);
  if (g_row_capture.active) {
    PublishFrontendGeometry(g_row_capture.screen, std::move(g_row_capture.rows));
  }
  g_row_capture = std::move(previous);
}

extern "C" void sub_821BF050(PPCContext& context, uint8_t* base) {
  if (g_radar_capture.active && context.lr == kRadarQuadCaller && context.r4.u32) {
    Rect quad{};
    bool first = true;
    for (uint32_t vertex = 0; vertex < kRadarVertexCount; ++vertex) {
      const uint32_t address = context.r4.u32 + vertex * kRadarVertexStride;
      const float x = LoadFloat(base, address + kRadarVertexXOffset);
      const float y = LoadFloat(base, address + kRadarVertexYOffset);
      if (!std::isfinite(x) || !std::isfinite(y)) {
        first = true;
        break;
      }
      if (first) {
        quad = {.left = x, .top = y, .right = x, .bottom = y};
        first = false;
      } else {
        quad.left = std::min(quad.left, x);
        quad.top = std::min(quad.top, y);
        quad.right = std::max(quad.right, x);
        quad.bottom = std::max(quad.bottom, y);
      }
    }
    if (!first && quad.valid()) {
#if !defined(GTA4_TOUCH_LEGACY_HOST)
      const auto layout = gta4::aspect::CurrentUi(base);
      const auto mapped = layout.transform.Map(gta4::aspect::Rect{quad.left, quad.top, quad.right, quad.bottom});
      quad = {.left = float(mapped.left), .top = float(mapped.top),
              .right = float(mapped.right), .bottom = float(mapped.bottom)};
#endif
      IncludeRect(g_radar_capture.bounds, quad);
      g_radar_capture.has_quad = true;
    }
  }
  __imp__sub_821BF050(context, base);
}

extern "C" void sub_8239C468(PPCContext& context, uint8_t* base) {
  const auto pass = gta4::input::ConsumeTouchRadarPass(base, context.r3.u32);
  RadarCapture previous = g_radar_capture;
  g_radar_capture = {.active = true};
#if !defined(GTA4_TOUCH_LEGACY_HOST)
  // Apply display layout once, to the queued viewport. Its tiles, blips,
  // circles and callback-drawn mask/frame all retain their local coordinates.
  // A native pause-map phase keeps the pre-existing frontend drawing context.
  const gta4::aspect::Scope aspect_scope(pass.gameplay ? gta4::aspect::RadarLocalUi() :
                                         gta4::aspect::CurrentUi(base));
#endif
  __imp__sub_8239C468(context, base);
  const auto bounds = pass.bounds;
  const bool visible = pass.gameplay && g_radar_capture.has_quad &&
      bounds.right > bounds.left && bounds.bottom > bounds.top;
  PublishRadarGeometry(visible ? Rect{.left = float(bounds.left), .top = float(bounds.top),
                                     .right = float(bounds.right), .bottom = float(bounds.bottom)} :
                                Rect{});
  g_radar_capture = previous;
}


// Observe four actual world->screen map tile vertices, not approximate
// touchscreen-to-world constants. The retail routine itself is always called
// once; samples are read-only and the fourth point validates the inverse.
// The original selection helper is gated on cursor focus; observing its
// projection would miss icons when Map is first opened. Observe point icons
// that retail actually queues instead, using the same native visibility
// modes as the selection helper. Never change the queue or controller state.
extern "C" void sub_82332C78(PPCContext& context, uint8_t* base) {
  const uint32_t caller=context.lr;
  const uint32_t index=context.r3.u32;
  const bool admitted=base && index<kMapBlipCapacity &&
      (caller==kMapBlipIconCaller || caller==kMapBlipAlternateIconCaller ||
       caller==kMapBlipEntityIconCaller) &&
      (context.r4.u32==1 || context.r4.u32==3) &&
      g_touch_pause_screen.load(std::memory_order_acquire)==kMapScreen &&
      LoadU8(base,kPauseMenuVisibleAddress) && LoadU32(base,kCurrentScreenAddress)==kMapScreen;
  __imp__sub_82332C78(context,base);
  if (!admitted) return;
  const uint32_t object=LoadU32(base,kMapBlipTable+index*4);
  if (!object || object>UINT32_MAX-92u) return;
  if (REXCVAR_GET(gta4_touch_trace)) {
    // The native queue stores the projected icon center at +16/+20.
    // Report one sample per waypoint handle, not a line for every map frame.
    static thread_local uint32_t traced_handle=0;
    const uint32_t handle=LoadU32(base,kMapWaypointHandle);
    if (handle && handle!=UINT32_MAX && handle!=traced_handle &&
        (handle&0xffffu)==index && LoadU32(base,object+4)==handle) {
      gta4::touch::MapCoordinate queued{LoadFloat(base,object+16),LoadFloat(base,object+20)};
      if (gta4::touch::FiniteMapCoordinate(queued)) {
        auto mapped=queued;
#if !defined(GTA4_TOUCH_LEGACY_HOST)
        const auto layout=MapCanvasUi(base);
        if (layout.active) {
          const auto point=layout.transform.Map(gta4::aspect::Point{queued.x,queued.y});
          mapped={point.x,point.y};
        }
#endif
        traced_handle=handle;
        REXLOG_INFO("gta4-touch: epoch={} owner=map-pin-queued handle={:08X} native={},{} ui-mapped={},{}",
                    g_poll_epoch.load(std::memory_order_acquire),handle,
                    queued.x,queued.y,mapped.x,mapped.y);
      }
    }
  }
  if (!LoadU8(base,object+8) ||
      !gta4::touch::RetailSelectableMapBlip(LoadU32(base,object+76))) return;
  // Active blip position is the same +48 vector used by sub_82147F48
  // and native waypoint snapping in sub_8224F8A8.
  const gta4::touch::MapCoordinate world{LoadFloat(base,object+48),LoadFloat(base,object+52)};
  const gta4::touch::MapCoordinate camera{LoadFloat(base,kMapCameraPosition),LoadFloat(base,kMapCameraPosition+4)};
  const float zoom=LoadFloat(base,kMapCameraPosition+8);
  if (!gta4::touch::BoundedMapWorld(world) || !gta4::touch::BoundedMapWorld(camera) ||
      !std::isfinite(zoom) || zoom<=0) return;
  const uint64_t epoch=g_poll_epoch.load(std::memory_order_acquire);
  const uint64_t revision=gta4::input::ContextTouchPresentationRevision();
  const uint32_t generation=LoadU32(base,object)>>16;
  std::lock_guard lock(g_map_projection_mutex);
  g_map_blips[index]={.world=world,.camera=camera,
                     .native_screen={LoadFloat(base,object+16),LoadFloat(base,object+20)},
                     .epoch=epoch,.revision=revision,
                     .zoom=zoom,.object=object,.generation=generation,.valid=true};
}

extern "C" void sub_82333CD0(PPCContext& context, uint8_t* base) {
  const uint32_t caller = context.lr;
  const uint32_t world = context.r3.u32, screen = context.r4.u32;
  const bool tile_caller=caller==kMapTileProjectionCaller || caller==kMapOverviewProjectionCaller;
  const bool point_caller=caller==kMapPointProjectionCaller ||
      caller==kMapAlternatePointProjectionCaller || caller==kMapEntityPointProjectionCaller;
  const bool capture = base && world && screen &&
      world <= UINT32_MAX-16u && screen <= UINT32_MAX-8u &&
      context.r5.u32 == kMapCamera && (tile_caller || point_caller) &&
      g_touch_pause_screen.load(std::memory_order_acquire) == kMapScreen &&
      LoadU8(base,kPauseMenuVisibleAddress) && LoadU32(base,kCurrentScreenAddress) == kMapScreen;
  gta4::touch::MapCoordinate input{};
  // The original LVX aligns the source address down to 16 bytes.
  if (capture) input = {LoadFloat(base,world&~15u),LoadFloat(base,(world&~15u)+4)};
  __imp__sub_82333CD0(context,base);
  if (!capture) return;

  const gta4::touch::MapCoordinate raw{LoadFloat(base,screen),LoadFloat(base,screen+4)};
  auto output=raw;
  const uint64_t epoch = g_poll_epoch.load(std::memory_order_acquire);
  const uint64_t revision = gta4::input::ContextTouchPresentationRevision();
  const gta4::touch::MapCoordinate camera{LoadFloat(base,kMapCameraPosition),LoadFloat(base,kMapCameraPosition+4)};
  const float zoom = LoadFloat(base,kMapCameraPosition+8);
  if (!gta4::touch::BoundedMapWorld(camera) || !std::isfinite(zoom) || zoom<=0) return;

  // Successful original calls are unclipped. Check the analytic mapping
  // against the real title output; never publish an unverified inverse.
  if (context.r3.u8) {
    const auto native=ReadNativeMapPinProjection(base);
    const bool verified=native && native->MatchesNativeSample({input,raw});
    if (verified) {
      std::lock_guard lock(g_map_projection_mutex);
      auto& target=point_caller ? g_map_native_pin_projection : g_map_tile_pin_projection;
      target={.projection=*native,.camera=camera,.zoom=zoom,
              .epoch=epoch,.revision=revision,.valid=true};
#if defined(GTA4_TOUCH_LEGACY_HOST)
      // The legacy host has no aspect-layout renderer; point coordinates
      // already are in the output coordinate space.
      if (point_caller || !SameMapPinView(g_map_native_pin_projection,epoch,revision,camera,zoom))
        g_map_drawn_pin_projection=target;
#endif
    } else if (REXCVAR_GET(gta4_touch_trace)) {
      static thread_local uint64_t last_failure=UINT64_MAX;
      if (last_failure!=epoch) {
        last_failure=epoch;
        const auto predicted=native ? native->ScreenAt(input) : std::nullopt;
        REXLOG_INFO("gta4-touch: epoch={} owner=map-native-projection-rejected caller={:08X} world={},{} native={},{} predicted={},{}",
                    epoch,caller,input.x,input.y,raw.x,raw.y,
                    predicted?predicted->x:0,predicted?predicted->y:0);
      }
    }
  }
  if (!tile_caller) return;
#if !defined(GTA4_TOUCH_LEGACY_HOST)
  const auto layout=MapCanvasUi(base);
  if (layout.active) {
    const auto point = layout.transform.Map(gta4::aspect::Point{output.x,output.y});
    output = {point.x,point.y};
  }
#endif
  auto& batch = g_map_projection_capture;
  if (batch.count && (batch.epoch!=epoch || batch.revision!=revision ||
      batch.caller!=caller || batch.camera.x!=camera.x || batch.camera.y!=camera.y ||
      batch.zoom!=zoom)) batch.count=0;
  if (!batch.count) {
    batch.epoch=epoch; batch.revision=revision; batch.caller=caller;
    batch.camera=camera; batch.zoom=zoom;
  }
  batch.points[batch.count++]={input,output};
  if (batch.count != batch.points.size()) return;
  batch.count=0;
  const auto projection=gta4::touch::MapProjection::Fit(batch.points);
  // A one-frame camera lag must not discard useful drag scale. The strict
  // center check is applied only to absolute waypoint placement.
  if (!projection) return;
  bool trace=false;
  {
    std::lock_guard lock(g_map_projection_mutex);
    trace=!g_map_projection.valid || g_map_projection.revision!=revision ||
          g_map_projection.zoom!=zoom || epoch>=g_map_projection.epoch+30;
    g_map_projection={.projection=*projection,.camera=camera,.zoom=zoom,
                      .epoch=epoch,.revision=revision,.valid=true};
  }
  if (trace && REXCVAR_GET(gta4_touch_trace)) {
    const auto center=projection->WorldAt({0.5,0.5});
    REXLOG_INFO("gta4-touch: epoch={} owner=map-projection caller={:08X} camera={},{} zoom={} screen-center-world={},{} basis-x={},{} basis-y={},{}",
                epoch,caller,camera.x,camera.y,zoom,center.x,center.y,
                projection->along_x.x,projection->along_x.y,
                projection->along_y.x,projection->along_y.y);
  }
}


#if !defined(GTA4_TOUCH_LEGACY_HOST)
// Retail's actual point-sprite pass calls sub_82336CE8 with object+16
// (native projected center, caller 0x8233B934). A scope makes the exact same
// output transform available to both immediate and deferred draw commands.
extern "C" void sub_8233B330(PPCContext& context, uint8_t* base) {
  if (!base || g_touch_pause_screen.load(std::memory_order_acquire)!=kMapScreen ||
      !LoadU8(base,kPauseMenuVisibleAddress) || LoadU32(base,kCurrentScreenAddress)!=kMapScreen) {
    __imp__sub_8233B330(context,base);
    return;
  }
  const auto layout=MapCanvasUi(base);
  const gta4::aspect::Scope scope(layout);
  const uint64_t epoch=g_poll_epoch.load(std::memory_order_acquire);
  const uint64_t revision=gta4::input::ContextTouchPresentationRevision();
  const gta4::touch::MapCoordinate camera{LoadFloat(base,kMapCameraPosition),
                                         LoadFloat(base,kMapCameraPosition+4)};
  const float zoom=LoadFloat(base,kMapCameraPosition+8);
  {
    std::lock_guard lock(g_map_projection_mutex);
    // Prefer a verified point-icon sample. An overview/tile sample is a
    // fallback only if its full native mapping agrees with the draw-pass camera.
    const auto native=ReadNativeMapPinProjection(base);
    const auto matches=[&](const MapPinViewSnapshot& view) {
      return native && SameMapPinView(view,epoch,revision,camera,zoom) &&
          native->x==view.projection.x && native->y==view.projection.y &&
          native->w==view.projection.w;
    };
    const bool queued_this_poll=SameMapPinView(g_map_native_pin_projection,epoch,revision,camera,zoom) &&
        g_map_native_pin_projection.epoch==epoch;
    // A same-poll point projection belongs to queued icons even if another
    // drawing phase has temporarily repurposed the camera matrix.
    const auto* view=(queued_this_poll || matches(g_map_native_pin_projection)) ?
        &g_map_native_pin_projection :
        matches(g_map_tile_pin_projection) ? &g_map_tile_pin_projection : nullptr;
    if (layout.active && view) {
      g_map_drawn_pin_projection=*view;
      const auto t=layout.transform;
      g_map_drawn_pin_projection.projection=
          view->projection.WithOutputLayout(t.sx,t.sy,t.ox,t.oy);
      g_map_drawn_pin_projection.epoch=epoch;
    } else {
      g_map_drawn_pin_projection.valid=false;
    }
  }
  __imp__sub_8233B330(context,base);
}

// Observe the actual normal point-sprite center passed to the retail renderer.
// Do not infer the visual position solely from the queued projection result.
extern "C" void sub_82336CE8(PPCContext& context, uint8_t* base) {
  if (base && context.lr==0x8233B934 && REXCVAR_GET(gta4_touch_trace) &&
      g_touch_pause_screen.load(std::memory_order_acquire)==kMapScreen &&
      LoadU8(base,kPauseMenuVisibleAddress) && LoadU32(base,kCurrentScreenAddress)==kMapScreen) {
    const uint32_t handle=LoadU32(base,kMapWaypointHandle), index=handle&0xffffu;
    if (handle && handle!=UINT32_MAX && index<kMapBlipCapacity) {
      const uint32_t object=LoadU32(base,kMapBlipTable+index*4);
      if (object && object<=UINT32_MAX-92u && LoadU32(base,object+4)==handle &&
          context.r4.u32==object+16) {
        MapPinDrawTrace trace;
        MapPinViewSnapshot drawn;
        {
          std::lock_guard lock(g_map_projection_mutex);
          if (g_map_pin_draw_trace.handle==handle) {
            trace=g_map_pin_draw_trace;
            drawn=g_map_drawn_pin_projection;
            g_map_pin_draw_trace.handle=0;
          }
        }
        if (trace.handle==handle) {
          const gta4::touch::MapCoordinate raw{LoadFloat(base,object+16),LoadFloat(base,object+20)};
          const auto layout=gta4::aspect::CurrentUi(base);
          const auto mapped=layout.transform.Map(gta4::aspect::Point{raw.x,raw.y});
          const bool mirrored=trace.view.valid && MapPinOutputMirrored(trace.view.projection);
          const auto modeled=MapPinDisplayPoint({mapped.x,mapped.y},mirrored);
          const bool same=trace.view.valid && drawn.valid && layout.active &&
              trace.view.revision==drawn.revision && trace.view.zoom==drawn.zoom &&
              trace.view.camera.x==drawn.camera.x && trace.view.camera.y==drawn.camera.y &&
              trace.view.projection.x==drawn.projection.x &&
              trace.view.projection.y==drawn.projection.y &&
              trace.view.projection.w==drawn.projection.w &&
              trace.view.projection.scale_x==drawn.projection.scale_x &&
              trace.view.projection.scale_y==drawn.projection.scale_y &&
              trace.view.projection.offset_x==drawn.projection.offset_x &&
              trace.view.projection.offset_y==drawn.projection.offset_y;
          // This sprite argument precedes final GPU presentation: report a
           // modeled display-space residual, not a measured pixel.
          REXLOG_INFO("gta4-touch: epoch={} owner=map-pin-sprite handle={:08X} native={},{} ui-anchor={},{} modeled-anchor={},{} touch={},{} model-error-px={},{} same-view={} reflected-x={}",
                      g_poll_epoch.load(std::memory_order_acquire),handle,raw.x,raw.y,
                      mapped.x,mapped.y,modeled.x,modeled.y,trace.touch.x,trace.touch.y,
                      (modeled.x-trace.touch.x)*trace.width,(modeled.y-trace.touch.y)*trace.height,same,mirrored);
        }
      }
    }
  }
  __imp__sub_82336CE8(context,base);
}
#endif
