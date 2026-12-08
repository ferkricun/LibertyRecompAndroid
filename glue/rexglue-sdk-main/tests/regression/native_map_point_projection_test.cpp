#include "gta4_map_projection.h"
#include <cassert>
#include <cstdio>
#include <limits>
using namespace gta4::touch;

// Independently reproduce the native float row-vector projection and viewport
// normalization. Unlike testing ScreenAt(WorldAt(p)), this catches axis,
// matrix-order, viewport-origin and homogeneous-denominator mistakes.
static MapCoordinate RetailForward(const std::array<float,16>& m, MapCoordinate p,
                                   float z, float numerator, float ox, float oy,
                                   float ex, float ey, float sx, float sy) {
  auto row=[&](int j) {
    float v=float(m[4+j]*float(p.y));
    v=float(std::fma(double(m[8+j]),double(z),double(v)));
    v=float(std::fma(double(m[j]),double(float(p.x)),double(v)));
    return float(v+m[12+j]);
  };
  float inv=float(numerator/row(3));
  float u=float(row(0)*inv),v=float(row(1)*inv);
  return {float(-std::fma(double(ox),double(ex),-double(u)))/float(sx*ex),
          float(-std::fma(double(oy),double(ey),-double(v)))/float(sy*ey)};
}

int main() {
  unsigned cases=0;
  double max_pixel_error=0;
  for(float zoom:{650.f,1175.f,5263.f,6540.f})
  for(float direction:{-1.f,1.f})
  for(float perspective:{0.f,0.00001f,-0.00001f})
  for(double aspect:{16./9.,2.5,1.,0.8})
  for(double cx:{-900.,1100.})
  for(double cy:{-600.,350.}) {
    constexpr float z=2.f, numerator=1.f, ox=.15f, oy=.07f;
    constexpr float ex=1.8f, ey=1.1f, sx=.75f,sy=.85f;
    std::array<float,16> m{};
    m[0]=direction/zoom; m[4]=.08f/zoom;
    m[1]=.05f/zoom; m[5]=-1.f/zoom;
    m[8]=.00002f; m[9]=-.00003f;
    m[3]=perspective; m[7]=perspective/2; m[11]=.002f; m[15]=1.f;
    m[12]=float(ox*ex+sx*ex*.5-cx*m[0]-cy*m[4]);
    m[13]=float(oy*ey+sy*ey*.5-cx*m[1]-cy*m[5]);
    auto native=MapPointProjection::FromNative(m,z,numerator,double(ox)*ex,double(oy)*ey,
                                              float(sx*ex),float(sy*ey));
    assert(native);
    double lx=aspect>1.8?1.8/aspect:1.,ly=aspect<1.8?aspect/1.8:1.;
    double tx=(1-lx)/2,ty=(1-ly)/2;
    auto output=native->WithOutputLayout(lx,ly,tx,ty);
    for(double dx:{-.35,-.1,0.,.1,.35})
    for(double dy:{-.35,-.1,0.,.1,.35}) {
      MapCoordinate w{cx+dx*zoom,cy+dy*zoom};
      auto raw=RetailForward(m,w,z,numerator,ox,oy,ex,ey,sx,sy);
      assert(native->MatchesNativeSample({w,raw}));
      MapCoordinate touch{raw.x*lx+tx,raw.y*ly+ty};
      auto pin=output.WorldAt(touch);
      assert(pin);
      auto placed=RetailForward(m,*pin,z,numerator,ox,oy,ex,ey,sx,sy);
      double error=std::hypot((placed.x*lx+tx-touch.x)*2640,(placed.y*ly+ty-touch.y)*1080);
      assert(error<.01);
      max_pixel_error=std::max(max_pixel_error,error);
      assert(!native->MatchesNativeSample({w,{raw.x+.01,raw.y}}));
      ++cases;
    }
  }
  std::array<float,16> singular{};
  singular[15]=1;
  auto bad=MapPointProjection::FromNative(singular,0,1,0,0,1,1);
  assert(bad && !bad->WorldAt({.5,.5}));
  assert(!MapPointProjection::FromNative(singular,0,1,0,0,0,1));
  singular[0]=std::numeric_limits<float>::quiet_NaN();
  assert(!MapPointProjection::FromNative(singular,0,1,0,0,1,1));
  printf("%u independent native-forward pin cases; max simulated error %.8f px\n",cases,max_pixel_error);
}
