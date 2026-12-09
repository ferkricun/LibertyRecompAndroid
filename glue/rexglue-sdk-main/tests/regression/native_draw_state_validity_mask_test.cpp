#include "native_draw_state_cache.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <optional>
#include <random>
#include <chrono>
#include <vector>
using rex::graphics::gta4_native::NativeDrawStateCache;
// Reference uses independent optionals, matching the previous invalidation rules.
template<class T> bool put(std::optional<T>& s, const T& v) {if(s && *s==v)return false;s=v;return true;}
struct Ref {
 std::optional<uint64_t> p;
 std::optional<std::array<uint64_t,4>> desc,push,idx;
 std::optional<std::array<uint32_t,6>> view,stencil;
 std::optional<std::array<int64_t,4>> scissor;
 std::optional<std::array<uint32_t,3>> depth;
 std::optional<std::array<uint32_t,4>> blend;
 std::array<std::optional<std::array<uint64_t,3>>,32> vert;
 void Reset(){*this={};}
 bool UpdatePipeline(uint64_t v){if(!put(p,v))return false;view.reset();stencil.reset();scissor.reset();depth.reset();blend.reset();push.reset();return true;}
 bool UpdateDescriptors(uint64_t l,const std::array<uint64_t,3>& a){return put(desc,{l,a[0],a[1],a[2]});}
 bool UpdateViewport(const std::array<uint32_t,6>& a){return put(view,a);}
 bool UpdateScissor(const std::array<int64_t,4>& a){return put(scissor,a);}
 bool UpdateDepthBias(const std::array<uint32_t,3>& a){return put(depth,a);}
 bool UpdateStencil(const std::array<uint32_t,6>& a){return put(stencil,a);}
 bool UpdateBlendConstants(const std::array<uint32_t,4>& a){return put(blend,a);}
 bool UpdatePushConstants(uint64_t l,const std::array<uint64_t,3>& a){return put(push,{l,a[0],a[1],a[2]});}
 bool UpdateVertexBuffer(uint64_t c,uint32_t b,uint64_t v,uint64_t o){if(b>=vert.size())return true;return put(vert[b],{c,v,o});}
 bool UpdateIndexBuffer(uint64_t c,uint64_t v,uint64_t o,uint32_t t){return put(idx,{c,v,o,t});}
};
struct Event{uint32_t op,b;uint64_t a,c,d,e;};
template<class Cache> bool apply(Cache& s,const Event& v){
 const auto x=uint32_t(v.a),y=uint32_t(v.c),z=uint32_t(v.d),w=uint32_t(v.e);
 switch(v.op){case 0:s.Reset();return false;case 1:return s.UpdatePipeline(v.a);case 2:return s.UpdateDescriptors(v.a,{v.c,v.d,v.e});case 3:return s.UpdateViewport({x,y,z,w,x,y});case 4:return s.UpdateScissor({int64_t(x),-int64_t(y),int64_t(z),int64_t(w)});case 5:return s.UpdateDepthBias({x,y,z});case 6:return s.UpdateStencil({x,y,z,w,x,y});case 7:return s.UpdateBlendConstants({x,y,z,w});case 8:return s.UpdatePushConstants(v.a,{v.c,v.d,v.e});case 9:return s.UpdateVertexBuffer(v.a,v.b,v.c,v.d);default:return s.UpdateIndexBuffer(v.a,v.c,v.d,w);}
}
int main(){
 NativeDrawStateCache<3> s;Ref r;std::mt19937_64 rng(42);std::vector<Event> events;events.reserve(1000000);
 for(unsigned i=0;i<1000000;++i){Event e{uint32_t(rng()%11),uint32_t(rng()%36),rng()%3,rng()%3,rng()%3,rng()%3};if(i%7==0)e.a=rng();events.push_back(e);assert(apply(s,e)==apply(r,e));assert(apply(s,e)==apply(r,e));}
 s.Reset();assert(s.UpdateVertexBuffer(0,31,0,0));assert(!s.UpdateVertexBuffer(0,31,0,0));assert(s.UpdatePipeline(0));assert(!s.UpdateVertexBuffer(0,31,0,0));assert(s.UpdateIndexBuffer(0,0,0,0));assert(!s.UpdateIndexBuffer(0,0,0,0));s.Reset();assert(s.UpdateIndexBuffer(0,0,0,0));assert(s.UpdateVertexBuffer(0,31,0,0));
 std::printf("2,000,000 differential transitions passed; sizeof new/reference %zu/%zu\n",sizeof(s),sizeof(r));
}
