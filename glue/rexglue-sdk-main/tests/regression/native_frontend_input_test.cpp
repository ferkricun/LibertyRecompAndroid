// Standalone regression: no title image, SDL, Vulkan or Catch2 required.
#include "gta4_native_frontend_input.h"
#include "gta4_map_pan_policy.h"
#include "gta4_map_projection.h"
#include "gta4_touch_policy.h"

#include <cassert>
#include <iostream>

using namespace gta4::touch;

int main() {
  const FrontendInputScope scope{.epoch = 12, .presentation_revision = 8,
                                 .screen = 3, .pause_menu = true};
  assert(scope.Matches(12, 8, 3, true));
  assert(!scope.Matches(13, 8, 3, true));
  assert(!scope.Matches(12, 9, 3, true));
  assert(!scope.Matches(12, 8, 4, true));
  assert(!scope.Matches(12, 8, 3, false));
  auto widget = scope;
  widget.pause_menu = false;
  assert(widget.Matches(12, 8, 3, false));

  FrontendActions tab{.map_x = 50, .map_y = -20, .zoom_steps = 1,
                      .accept = true, .next = true};
  assert(tab.FinalizeNavigation());
  assert(tab.map_x == 0 && tab.map_y == 0 && tab.zoom_steps == 0 && !tab.accept);
  assert(tab.TakeTabDirection() == 1);
  assert(tab.TakeTabDirection() == 0);

  FrontendActions previous{.previous = true};
  assert(previous.FinalizeNavigation() && previous.TakeTabDirection() == -1);
  FrontendActions resume{.map_x = 10, .accept = true, .pause = true,
                         .previous = true};
  assert(resume.FinalizeNavigation());
  assert(resume.pause && !resume.accept && resume.map_x == 0);
  assert(resume.TakeTabDirection() == 0);
  FrontendActions opposite{.map_y = 20, .previous = true, .next = true};
  assert(!opposite.FinalizeNavigation());
  assert(opposite.map_y == 20 && opposite.TakeTabDirection() == 0);
  opposite.CancelMap();
  assert(opposite.map_y == 0);

  using gta4::input::ResolveTouchMapPan;
  auto pan = ResolveTouchMapPan({40, -30}, {200, 200}, false);
  assert(pan.horizontal == 40 && pan.vertical == -30);
  pan = ResolveTouchMapPan({}, {100, 100}, true);
  assert(pan.horizontal == 0 && pan.vertical == 0);
  pan = ResolveTouchMapPan({}, {100, -100}, false);
  assert(pan.horizontal == 100 && pan.vertical == -100);

  MapGesture gesture;
  assert(gesture.Down(1, 3, {200, 300}, 1280, 720).consumed);
  auto output = gesture.Up(1, 3, {260, 270});
  assert(output.consumed && output.pan_x == 60 && output.pan_y == -30);
  assert(!output.waypoint && !gesture.active());

  assert(gesture.Down(1, 4, {200, 300}, 1280, 720).consumed);
  output = gesture.Move(1, 4, {230, 320});
  assert(output.pan_x == 30 && output.pan_y == 20);
  output = gesture.Up(1, 4, {240, 315});
  assert(output.pan_x == 10 && output.pan_y == -5 && !output.waypoint);

  assert(gesture.Down(1, 5, {200, 300}, 1280, 720).consumed);
  output = gesture.Up(1, 5, {203, 304});
  assert(output.waypoint && output.pan_x == 0 && output.pan_y == 0);

  assert(gesture.Down(1, 6, {100, 100}, 1280, 720).consumed);
  assert(gesture.Down(2, 6, {200, 100}, 1280, 720).consumed);
  assert(gesture.Move(2, 6, {300, 100}).zoom_steps == 1);
  output = gesture.Up(2, 6, {320, 100});
  assert(!output.waypoint && output.pan_x == 0);
  output = gesture.Up(1, 6, {160, 100});
  assert(!output.waypoint && output.pan_x == 0 && !gesture.active());

  assert(gesture.Down(1, 7, {100, 100}, 1280, 720).consumed);
  output = gesture.Cancel(1, 7);
  assert(output.cancelled && output.consumed && !gesture.active());
  assert(gesture.Down(1, 8, {100, 100}, 1280, 720).consumed);
  output = gesture.Move(1, 9, {150, 100});
  assert(output.cancelled && !gesture.active());

  // The visual strip and the pointer use identical, non-overlapping geometry.
  for (uint32_t target : gta4::frontend_menu::policy::kPauseTabScreens) {
    const auto bounds = PauseTabBounds(target);
    assert(bounds.valid());
    assert(HitPauseTab({(bounds.left + bounds.right) / 2,
                        (bounds.top + bounds.bottom) / 2}) == target);
    for (uint32_t other : gta4::frontend_menu::policy::kPauseTabScreens) {
      if (other != target) assert(!PauseTabBounds(other).contains({bounds.left, bounds.top}));
    }
  }
  assert(!PauseTabBounds(1).valid());
  assert(HitPauseTab({0.5f, 0.5f}) == 0);
  assert(HitPauseTab({0.95f, 0.92f}) == 0);
  assert(HitPauseTab({0.5f, 0.92f}) == 0);
  assert(PauseHeaderContains({0.0f, 0.05f}));
  assert(!PauseHeaderContains({0.5f, 0.5f}));
  using N = FrontendNavigation;
  const auto marker = PauseHeaderActionBounds(N::kMarker, 3);
  const auto resume_map = PauseHeaderActionBounds(N::kResume, 3);
  const auto resume_other = PauseHeaderActionBounds(N::kResume, 4);
  assert(!marker.valid() && resume_map.valid() && resume_other.valid());
  assert(!PauseHeaderActionBounds(N::kMarker, 4).valid());
  assert(!PauseHeaderActionBounds(N::kPrevious, 3).valid());
  assert(resume_map.left == resume_other.left && resume_map.right == resume_other.right);
  assert(!MapCanvasContains({0.5f,0.1f}) && !MapCanvasContains({0.5f,0.9f}));
  assert(MapCanvasContains({0.5f,0.5f}));
  assert(!marker.contains({0.83f, 0.78f}) && !resume_map.contains({0.95f, 0.92f}));
  for (uint32_t target : gta4::frontend_menu::policy::kPauseTabScreens) {
    const auto bounds = PauseTabBounds(target);
    assert(bounds.top == 0.0f && bounds.bottom == kPauseHeaderHeight);
    assert(bounds.right < resume_map.left);
  }

  // Jitter cannot activate/pan the map. Threshold crossing includes full travel.
  assert(gesture.Down(8, 10, {100, 100}, 1280, 720).consumed);
  output = gesture.Move(8, 10, {103, 104});
  assert(output.pan_x == 0 && output.pan_y == 0);
  output = gesture.Move(8, 10, {120, 120});
  assert(output.pan_x == 20 && output.pan_y == 20);
  output = gesture.Up(8, 10, {120, 120});
  assert(output.pan_x == 0 && output.pan_y == 0 && !output.waypoint);
  assert(gesture.Down(9, 11, {100, 100}, 1280, 720).consumed);
  assert(gesture.Move(9, 11, {104, 104}).pan_x == 0);
  output = gesture.Up(9, 11, {105, 105});
  assert(output.waypoint && output.pan_x == 0 && output.pan_y == 0);

  MapPanAccumulator accumulator;
  accumulator.Add(1, -1, 2040, 2040);
  auto delta = accumulator.Take(true);
  assert(delta[0] == 0 && delta[1] == 0);
  delta = accumulator.Take(true);
  assert(delta[0] == 0 && delta[1] == 0);
  accumulator.Add(1, -1, 2040, 2040);
  delta = accumulator.Take(true);
  assert(delta[0] == 1 && delta[1] == -1);
  accumulator.Add(2, -2, 2040, 2040);
  delta = accumulator.Take(false);
  assert(delta[0] == 1 && delta[1] == -1);
  accumulator.Add(5000, -5000, 2040, 2040);
  delta = accumulator.Take(false);
  assert(delta[0] == 255 && delta[1] == -255);
  delta = accumulator.Take(false);
  assert(delta[0] == 0 && delta[1] == 0);
  accumulator.Add(20, 20, 1020, 1020);
  accumulator.Reset();
  delta = accumulator.Take(false);
  assert(delta[0] == 0 && delta[1] == 0);

  assert(gesture.Down(10, 12, {100, 100}, 1280, 720).consumed);
  assert(gesture.Down(11, 12, {200, 100}, 1280, 720).pinch);
  output = gesture.Up(11, 12, {300, 100});
  assert(output.pinch && output.zoom_steps == 0 && !output.waypoint);
  output = gesture.Up(10, 12, {120, 100});
  assert(output.pinch && !output.waypoint && output.pan_x == 0);

  // Small movement and bursty Android events cannot skip through levels.
  assert(gesture.Down(30,16,{100,300},1280,720,1000000000ull).consumed);
  assert(gesture.Down(31,16,{200,300},1280,720,1000000001ull).pinch);
  assert(gesture.Move(31,16,{260,300},1010000000ull).zoom_steps==0);
  assert(gesture.Move(31,16,{290,300},1020000000ull).zoom_steps==1);
  assert(gesture.Move(31,16,{430,300},1030000000ull).zoom_steps==0);
  assert(gesture.Move(31,16,{430,300},1250000000ull).zoom_steps==0);
  assert(gesture.Move(31,16,{570,300},1260000000ull).zoom_steps==1);
  assert(gesture.Move(31,16,{740,300},1500000000ull).zoom_steps==0);
  assert(gesture.Move(31,16,{530,300},1750000000ull).zoom_steps==-1);
  assert(gesture.Move(31,16,{1e10f,300},2000000000ull).zoom_steps==0);
  output=gesture.Up(31,16,{1000,300},2200000000ull);
  assert(output.zoom_steps==0 && !output.waypoint && !output.clear_waypoint);
  output=gesture.Up(30,16,{100,300},2300000000ull);
  assert(!output.waypoint && !output.clear_waypoint && !gesture.active());

  // A new two-finger gesture may zoom again, in either direction.
  assert(gesture.Down(32,17,{100,300},1280,720,3000000000ull).consumed);
  assert(gesture.Down(33,17,{450,300},1280,720,3000000001ull).pinch);
  assert(gesture.Move(33,17,{350,300},3010000000ull).zoom_steps==-1);
  assert(gesture.Cancel(33,17).cancelled);
  assert(gesture.Up(32,17,{100,300},4000000000ull).zoom_steps==0);

  // Long stationary hold clears, never creates a waypoint. Pan/pinch
  // must not be classified as a hold even when they last longer.
  assert(gesture.Down(12,13,{100,300},1280,720,1000000000ull).consumed);
  output=gesture.Up(12,13,{102,303},1700000000ull);
  assert(output.clear_waypoint && !output.waypoint && !gesture.active());
  assert(gesture.Down(13,14,{100,300},1280,720,2000000000ull).consumed);
  output=gesture.Up(13,14,{130,300},2800000000ull);
  assert(!output.clear_waypoint && !output.waypoint && output.pan_x==30);
  assert(gesture.Down(14,15,{100,300},1280,720,3000000000ull).consumed);
  output=gesture.Up(14,15,{102,300},3100000000ull);
  assert(output.waypoint && !output.clear_waypoint);

  FrontendActions direct{.map_x = 60, .map_y = 40, .zoom_steps = 2,
                         .accept = true, .previous = true};
  direct.RequestTab(8);
  assert(direct.FinalizeNavigation());
  assert(!direct.accept && direct.map_x == 0 && direct.map_y == 0 && direct.zoom_steps == 0);
  assert(direct.TakeTabTarget(3) == 8);
  assert(direct.TakeTabTarget(3) == 0);

  FrontendActions conflict{};
  conflict.RequestTab(5);
  conflict.RequestTab(7);
  conflict.RequestTab(9);
  assert(!conflict.FinalizeNavigation());
  assert(conflict.TakeTabTarget(3) == 0);

  FrontendActions repeated{};
  repeated.RequestTab(6);
  repeated.RequestTab(6);
  assert(repeated.FinalizeNavigation());
  assert(repeated.TakeTabTarget(3) == 6);

  FrontendActions invalid{};
  invalid.RequestTab(99);
  assert(!invalid.FinalizeNavigation());
  assert(invalid.TakeTabTarget(3) == 0);
  invalid.RequestTab(3);
  assert(invalid.TakeTabTarget(3) == 0);
  invalid.RequestTab(8);
  assert(invalid.TakeTabTarget(0) == 0);

  FrontendActions wrap{.previous = true};
  assert(wrap.TakeTabTarget(3) == 9);
  wrap.next = true;
  assert(wrap.TakeTabTarget(9) == 3);

  FrontendActions exit{.pause = true};
  exit.RequestTab(9);
  assert(exit.FinalizeNavigation());
  assert(exit.TakeTabTarget(3) == 0);

  // Drag and pinch can request retail focus; PIN/SELECT is never synthesized.
  FrontendActions drag{.map_x = 40, .map_y = -50};
  FrontendActions pinch{.zoom_steps = -1};
  assert(drag.WantsMapInteraction() && !drag.accept);
  assert(pinch.WantsMapInteraction() && !pinch.accept);
  assert(!FrontendActions{}.WantsMapInteraction());
  assert(!FrontendActions{.accept = true}.WantsMapInteraction());
  assert(ValidMapWidgetSlot(0) && ValidMapWidgetSlot(1) && ValidMapWidgetSlot(2));
  assert(!ValidMapWidgetSlot(3) && !ValidMapWidgetSlot(UINT32_MAX));

  const uint32_t object = 0x83000000;
  auto should_activate = [&](const FrontendActions& actions, bool admitted = true,
                             bool current = true, uint32_t slot = 0,
                             bool allocated = true, uint32_t ptr = 0x83000000,
                             bool active = false) {
    return ShouldActivateMapWidget(admitted, current, actions, slot, allocated, ptr, active);
  };
  assert(should_activate(drag));
  assert(should_activate(pinch));
  assert(!should_activate(drag, false));
  assert(!should_activate(drag, true, false));
  assert(!should_activate(drag, true, true, 3));
  assert(!should_activate(drag, true, true, UINT32_MAX));
  assert(!should_activate(drag, true, true, 0, false));
  assert(!should_activate(drag, true, true, 0, true, 0));
  assert(!should_activate(drag, true, true, 0, true, UINT32_MAX));
  assert(!should_activate(drag, true, true, 0, true, object, true));
  assert(!should_activate({}));
  assert(!should_activate({.map_x = 20, .accept = true}));
  assert(!should_activate({.map_x = 20, .pause = true}));
  assert(!should_activate({.map_x = 20, .previous = true}));
  assert(!should_activate({.map_x = 20, .next = true}));
  assert(!should_activate({.map_x = 20, .tab_target = 8}));
  assert(!should_activate({.map_x = 20, .conflicting_tabs = true}));

  // Navigation has already won before the activation helper is considered.
  FrontendActions leave_map{.map_y = 100, .zoom_steps = 1};
  leave_map.RequestTab(7);
  assert(leave_map.FinalizeNavigation());
  assert(!should_activate(leave_map));
  assert(leave_map.TakeTabTarget(3) == 7);
  assert(!should_activate(leave_map));

  drag.CancelMap();
  assert(!should_activate(drag));

  // Native projected corners: rotation, inverted Y and nonuniform scaling.
  const std::array<MapProjectionSample,4> samples{{
      {{100,-200},{0.2,0.3}},{{1100,-200},{0.6,0.35}},
      {{100,800},{0.25,0.7}},{{1100,800},{0.65,0.75}}
  }};
  const auto projection=MapProjection::Fit(samples);
  assert(projection);
  const auto center=projection->WorldAt({0.425,0.525});
  assert(std::abs(center.x-600)<1e-6 && std::abs(center.y-300)<1e-6);
  const auto shift=projection->Delta({0.4,0.05});
  assert(std::abs(shift.x-1000)<1e-6 && std::abs(shift.y)<1e-6);
  // Reproduce the negative horizontal and vertical basis seen on Z Flip 6.
  const MapProjection native_projection{
      .origin_world={200,550},.origin_screen={0.5,0.5},
      .along_x={-13645.129,0},.along_y={0,-5564.675}};
  const auto displayed=native_projection.AlignDisplayedMap();
  assert(displayed.WorldAt({0.5,0.5}).x==200);
  assert(displayed.WorldAt({0.75,0.5}).x>200);
  assert(displayed.WorldAt({0.25,0.5}).x<200);
  assert(displayed.Delta({0,0.1}).y==native_projection.Delta({0,0.1}).y);
  assert(displayed.Delta({0.1,0}).x==-native_projection.Delta({0.1,0}).x);
  assert(displayed.MatchesCamera({200,555},6540));
  assert(!displayed.MatchesCamera({260,555},6540));
  assert(!displayed.MatchesCamera({200,650},6540));
  const auto once=displayed.AlignDisplayedMap();
  assert(once.along_x.x==displayed.along_x.x);
  // Round-trip native map coordinates for accurate icon hit-testing.
  const auto screen=displayed.ScreenAt(displayed.WorldAt({0.36,0.62}));
  assert(screen && std::abs(screen->x-0.36)<1e-9 && std::abs(screen->y-0.62)<1e-9);
  const auto rotated=projection->ScreenAt(center);
  assert(rotated && std::abs(rotated->x-0.425)<1e-9 && std::abs(rotated->y-0.525)<1e-9);
  assert(!MapProjection{}.ScreenAt({1,1}));
  const auto tap=CalibrateMapPinTouch({0.4,0.5},2.5,0.015);
  assert(std::abs(tap.x-0.406)<1e-9 && tap.y==0.5);
  assert(CalibrateMapPinTouch({0.999,0.5},1.0,0.015).x==1.0);
  assert(CalibrateMapPinTouch({0.4,0.5},2.5,0).x==0.4);
  assert(std::abs(MapPinDistance({0.4,0.5},{0.41,0.5},2.5)-0.025)<1e-9);
  // Free pins have no default bias, at every aspect and world scale.
  static_assert(kDefaultMapPinOffsetX==0.0);
  for (double aspect : {1.0,16.0/9.0,2.5,0.8}) {
    for (double x : {0.05,0.21,0.5,0.79,0.95}) {
      for (double y : {0.21,0.43,0.65,0.79}) {
        const MapCoordinate raw{x,y};
        const auto unbiased=CalibrateMapPinTouch(raw,aspect,kDefaultMapPinOffsetX);
        assert(unbiased.x==raw.x && unbiased.y==raw.y);
        const auto pixel=displayed.ScreenAt(displayed.WorldAt(unbiased));
        assert(pixel && MapPinDistance(*pixel,raw,aspect)<1e-9);
      }
    }
  }
  assert(MapPinDistance({0.4,0.5},{0.404,0.5},2.5)<kMapPinSnapRadius);
  assert(MapPinDistance({0.4,0.5},{0.41,0.5},2.5)>kMapPinSnapRadius);
  assert(MapPinDistance({0.4,0.5},{0.42,0.5},2.5)>kMapPinSnapRadius);
  for (uint32_t mode=0;mode<10;++mode)
    assert(RetailSelectableMapBlip(mode)==(mode==2||mode==3||mode==4||mode==6));
  auto invalid_samples=samples;
  invalid_samples[3].screen.x+=0.1;
  assert(!MapProjection::Fit(invalid_samples));
  invalid_samples=samples;
  for (auto& sample:invalid_samples) sample.screen.y=0.5;
  assert(!MapProjection::Fit(invalid_samples));
  const MapWorldBounds bounds{.left=-3000,.right=3000,.bottom=-4000,.top=4000};
  assert(bounds.Valid() && bounds.Contains(center));
  assert(!bounds.Contains({3001,0}));
  assert(bounds.Clamp({4000,-5000}).x==3000 && bounds.Clamp({4000,-5000}).y==-4000);
  assert(MapFallbackAxis(0)==0 && MapFallbackAxis(1)==67 && MapFallbackAxis(-20)==-124);
  assert(MapFallbackAxis(255)==255 && MapFallbackAxis(-255)==-255);
  assert(kPauseHeaderHeight>0.192f && kPauseHeaderHeight<kMapCanvasBottom);

  std::cout << "PASS native frontend scope, direct tabs, pan, gestures, map activation and projection\n";
}
