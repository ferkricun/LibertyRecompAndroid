#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace gta4::touch {

// Coordinates observed at retail's map projection, in normalized output space.
struct MapCoordinate {
  double x = 0, y = 0;
};
struct MapProjectionSample {
  MapCoordinate world, screen;
};
inline bool FiniteMapCoordinate(MapCoordinate p) noexcept {
  return std::isfinite(p.x) && std::isfinite(p.y);
}
inline bool BoundedMapWorld(MapCoordinate p) noexcept {
  return FiniteMapCoordinate(p) && std::abs(p.x) <= 50000 && std::abs(p.y) <= 50000;
}

struct MapProjection {
  MapCoordinate origin_world{}, origin_screen{};
  // Columns of inverse linear transform (world units per normalized screen).
  MapCoordinate along_x{}, along_y{};

  [[nodiscard]] MapCoordinate Delta(MapCoordinate screen) const noexcept {
    return {along_x.x * screen.x + along_y.x * screen.y,
            along_x.y * screen.x + along_y.y * screen.y};
  }
  [[nodiscard]] MapCoordinate WorldAt(MapCoordinate screen) const noexcept {
    const auto delta = Delta({screen.x - origin_screen.x, screen.y - origin_screen.y});
    return {origin_world.x + delta.x, origin_world.y + delta.y};
  }

  // Invert the two world-per-screen basis columns for screen-space hit tests.
  [[nodiscard]] std::optional<MapCoordinate> ScreenAt(MapCoordinate world) const noexcept {
    if (!BoundedMapWorld(world)) return std::nullopt;
    const double determinant=along_x.x*along_y.y-along_x.y*along_y.x;
    if (!std::isfinite(determinant) || std::abs(determinant)<1e-9) return std::nullopt;
    const double dx=world.x-origin_world.x,dy=world.y-origin_world.y;
    const MapCoordinate screen{
        origin_screen.x+(dx*along_y.y-dy*along_y.x)/determinant,
        origin_screen.y+(along_x.x*dy-along_x.y*dx)/determinant};
    return FiniteMapCoordinate(screen) ? std::optional{screen} : std::nullopt;
  }

  // Retail projected X is mirrored relative to the displayed map on Android.
  // Device trace confirms the negative X basis and the reversed drag; Y
  // already follows the finger. Reflect about the output midpoint, not
  // about a guessed map rectangle. This correction is for camera pan only.
  [[nodiscard]] MapProjection AlignDisplayedMap() const noexcept {
    auto aligned = *this;
    if (along_x.x < 0) {
      aligned.origin_screen.x = 1.0 - origin_screen.x;
      aligned.along_x.x = -along_x.x;
      aligned.along_x.y = -along_x.y;
    }
    return aligned;
  }

  [[nodiscard]] bool MatchesCamera(MapCoordinate camera, double zoom) const noexcept {
    if (!BoundedMapWorld(camera) || !std::isfinite(zoom) || zoom <= 0) return false;
    const auto center = WorldAt({0.5, 0.5});
    // Actual device traces have a small authored Y offset, proportional to
    // zoom, but a stale camera matrix can be hundreds of units away.
    return FiniteMapCoordinate(center) &&
           std::abs(center.x-camera.x) <= std::max(1.0, zoom*0.0005) &&
           std::abs(center.y-camera.y) <= std::max(1.5, zoom*0.002);
  }

  // Four points from the same tile/view. Use the most stable triangle and
  // independently verify the fourth; reject perspective/degenerate/stale data.
  [[nodiscard]] static std::optional<MapProjection> Fit(
      const std::array<MapProjectionSample, 4>& points) noexcept {
    for (const auto& p : points) {
      if (!BoundedMapWorld(p.world) || !FiniteMapCoordinate(p.screen) ||
          std::abs(p.screen.x) > 64 || std::abs(p.screen.y) > 64) return std::nullopt;
    }
    double best = 0;
    size_t i0 = 0, i1 = 0, i2 = 0;
    for (size_t i = 0; i < points.size(); ++i) {
      for (size_t j = i + 1; j < points.size(); ++j) {
        for (size_t k = j + 1; k < points.size(); ++k) {
          const auto a = points[i].screen, b = points[j].screen, c = points[k].screen;
          const double det = std::abs((b.x-a.x)*(c.y-a.y) - (b.y-a.y)*(c.x-a.x));
          if (det > best) { best = det; i0 = i; i1 = j; i2 = k; }
        }
      }
    }
    if (best < 1e-9) return std::nullopt;
    const auto a = points[i0], b = points[i1], c = points[i2];
    const double sx = b.screen.x-a.screen.x, sy = b.screen.y-a.screen.y;
    const double tx = c.screen.x-a.screen.x, ty = c.screen.y-a.screen.y;
    const double wx = b.world.x-a.world.x, wy = b.world.y-a.world.y;
    const double vx = c.world.x-a.world.x, vy = c.world.y-a.world.y;
    const double det = sx*ty-sy*tx;
    if (std::abs(wx*vy-wy*vx) < 1.0) return std::nullopt;
    MapProjection p{.origin_world=a.world, .origin_screen=a.screen,
                    .along_x={(wx*ty-vx*sy)/det, (wy*ty-vy*sy)/det},
                    .along_y={(vx*sx-wx*tx)/det, (vy*sx-wy*tx)/det}};
    if (!FiniteMapCoordinate(p.along_x) || !FiniteMapCoordinate(p.along_y) ||
        std::hypot(p.along_x.x,p.along_x.y)>100000 ||
        std::hypot(p.along_y.x,p.along_y.y)>100000) return std::nullopt;
    const double tolerance = std::max(0.5, 0.001 *
        std::max(std::hypot(wx,wy),std::hypot(vx,vy)));
    for (const auto& sample : points) {
      const auto actual = p.WorldAt(sample.screen);
      if (!FiniteMapCoordinate(actual) ||
          std::hypot(actual.x-sample.world.x, actual.y-sample.world.y)>tolerance)
        return std::nullopt;
    }
    return p;
  }
};

// Absolute waypoint projection from the original map camera, independent
// of the touch-pan direction convention. Coordinates before the UI layout
// are the point-icon coordinates returned by sub_82333CD0.
struct MapPointProjection {
  std::array<double,3> x{}, y{}, w{};
  double scale_x=1, scale_y=1, offset_x=0, offset_y=0;

  [[nodiscard]] static std::optional<MapPointProjection> FromNative(
      const std::array<float,16>& m, double plane_z, double reciprocal_numerator,
      double viewport_origin_x, double viewport_origin_y,
      double viewport_scale_x, double viewport_scale_y) noexcept {
    if (!std::isfinite(viewport_scale_x) || !std::isfinite(viewport_scale_y) ||
        viewport_scale_x==0 || viewport_scale_y==0 ||
        !std::isfinite(reciprocal_numerator) || reciprocal_numerator==0) return {};
    MapPointProjection p;
    p.w={m[3],m[7],double(m[11])*plane_z+m[15]};
    const std::array<double,3> nx{m[0],m[4],double(m[8])*plane_z+m[12]};
    const std::array<double,3> ny{m[1],m[5],double(m[9])*plane_z+m[13]};
    for (size_t i=0;i<3;++i) {
      p.x[i]=(reciprocal_numerator*nx[i]-viewport_origin_x*p.w[i])/viewport_scale_x;
      p.y[i]=(reciprocal_numerator*ny[i]-viewport_origin_y*p.w[i])/viewport_scale_y;
      if (!std::isfinite(p.x[i]) || !std::isfinite(p.y[i]) || !std::isfinite(p.w[i])) return {};
    }
    return p;
  }

  [[nodiscard]] std::optional<MapCoordinate> ScreenAt(MapCoordinate world) const noexcept {
    if (!BoundedMapWorld(world)) return {};
    const auto dot=[&](const auto& row) { return row[0]*world.x+row[1]*world.y+row[2]; };
    const double denominator=dot(w);
    if (!std::isfinite(denominator) || std::abs(denominator)<1e-12) return {};
    const MapCoordinate out{scale_x*dot(x)/denominator+offset_x,
                            scale_y*dot(y)/denominator+offset_y};
    return FiniteMapCoordinate(out) ? std::optional{out} : std::nullopt;
  }

  [[nodiscard]] std::optional<MapCoordinate> WorldAt(MapCoordinate screen) const noexcept {
    if (!FiniteMapCoordinate(screen) || !std::isfinite(scale_x) ||
        !std::isfinite(scale_y) || scale_x<=0 || scale_y<=0) return {};
    const double u=(screen.x-offset_x)/scale_x,v=(screen.y-offset_y)/scale_y;
    const double a=x[0]-u*w[0],b=x[1]-u*w[1],c=u*w[2]-x[2];
    const double d=y[0]-v*w[0],e=y[1]-v*w[1],f=v*w[2]-y[2];
    const double det=a*e-b*d;
    const double norm=std::max(std::abs(a*e),std::abs(b*d));
    if (!std::isfinite(det) || norm==0 || std::abs(det)<=norm*1e-12) return {};
    const MapCoordinate world{(c*e-b*f)/det,(a*f-c*d)/det};
    if (!BoundedMapWorld(world)) return {};
    const auto check=ScreenAt(world);
    if (!check || std::hypot(check->x-screen.x,check->y-screen.y)>1e-7) return {};
    return world;
  }

  [[nodiscard]] MapPointProjection WithOutputLayout(double sx,double sy,double ox,double oy) const noexcept {
    auto result=*this;
    result.scale_x=sx; result.scale_y=sy; result.offset_x=ox; result.offset_y=oy;
    return result;
  }
  [[nodiscard]] bool MatchesNativeSample(const MapProjectionSample& sample,
                                         double tolerance=0.0001) const noexcept {
    const auto screen=ScreenAt(sample.world);
    return screen && FiniteMapCoordinate(sample.screen) &&
           std::hypot(screen->x-sample.screen.x,screen->y-sample.screen.y)<=tolerance;
  }
};

struct MapWorldBounds {
  double left=0, right=0, bottom=0, top=0;
  [[nodiscard]] bool Valid() const noexcept {
    return BoundedMapWorld({left,bottom}) && BoundedMapWorld({right,top}) &&
           left<right && bottom<top;
  }
  [[nodiscard]] bool Contains(MapCoordinate p) const noexcept {
    return Valid() && FiniteMapCoordinate(p) &&
           p.x>=left && p.x<=right && p.y>=bottom && p.y<=top;
  }
  [[nodiscard]] MapCoordinate Clamp(MapCoordinate p) const noexcept {
    return {std::clamp(p.x,left,right),std::clamp(p.y,bottom,top)};
  }
};

// Distances and calibration are in fractions of the shorter output side.
// This preserves a circular touch target on ultrawide and 16:9 displays.
[[nodiscard]] inline double MapPinDistance(MapCoordinate a, MapCoordinate b,
                                           double aspect) noexcept {
  if (!FiniteMapCoordinate(a) || !FiniteMapCoordinate(b) ||
      !std::isfinite(aspect) || aspect<=0) return INFINITY;
  return std::hypot((a.x-b.x)*std::max(1.0,aspect),
                    (a.y-b.y)*std::max(1.0,1.0/aspect));
}
// Select an icon only on a direct hit, not within a wide attraction halo.
inline constexpr double kMapPinSnapRadius=0.012;
inline constexpr double kDefaultMapPinOffsetX=0.0;

[[nodiscard]] inline MapCoordinate CalibrateMapPinTouch(
    MapCoordinate touch, double aspect, double horizontal_offset) noexcept {
  if (!FiniteMapCoordinate(touch) || !std::isfinite(aspect) || aspect<=0 ||
      !std::isfinite(horizontal_offset)) return touch;
  // Device reports a small leftward error. This is a tunable visual offset,
  // not a change to the world projection, pan, or zoom.
  touch.x=std::clamp(touch.x+std::clamp(horizontal_offset,-0.05,0.05)/
                    std::max(1.0,aspect),0.0,1.0);
  return touch;
}

[[nodiscard]] inline bool RetailSelectableMapBlip(uint32_t visibility) noexcept {
  // The original selection helper sub_823344C8 admits these four modes.
  return visibility==2 || visibility==3 || visibility==4 || visibility==6;
}

// Only the fallback uses controller axes. Compensate the native response
// dead band once a real drag has crossed the gesture threshold.
[[nodiscard]] inline int32_t MapFallbackAxis(int32_t value) noexcept {
  if (!value) return 0;
  const int32_t bounded=std::clamp(value,-255,255);
  const int32_t magnitude=std::min(255,64+3*std::abs(bounded));
  return bounded<0 ? -magnitude : magnitude;
}

}  // namespace gta4::touch
