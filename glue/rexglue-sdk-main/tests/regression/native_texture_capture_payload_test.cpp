#include "native_texture_capture_payload.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <memory>
#include <thread>
using namespace rex::graphics::gta4_native;
using Buffer=NativeCapturePayloadPool::Buffer;
struct Resource {
  Buffer payload;
  NativeCapturePayloadPool* pool=nullptr;
  ~Resource(){if(pool)pool->Return(payload);}
};
int main(){
  NativeCapturePayloadPool pool;
  constexpr size_t n=65536;
  Buffer seed(n,0xDA);pool.Return(seed);assert(!seed.capacity());
  std::shared_ptr<Resource> resource;
  {
    Buffer converted,raw;ScopedTextureCapturePayloads capture(&pool,converted,raw);
    capture.TakeInitial(raw,n);assert(raw.empty()&&raw.capacity()==n);
    raw.insert(raw.end(),n,0x76);
    converted=std::move(raw);
    resource=std::make_shared<Resource>();resource->payload=std::move(converted);resource->pool=capture.pool();
  }
  assert(pool.Take(n).capacity()==0);
  auto second=resource;resource.reset();assert(pool.Take(n).capacity()==0);
  std::thread retire([&]{assert(std::all_of(second->payload.begin(),second->payload.end(),[](uint8_t v){return v==0x76;}));second.reset();});retire.join();
  {
    Buffer converted,raw;ScopedTextureCapturePayloads capture(&pool,converted,raw);
    capture.TakeInitial(converted,n);assert(converted.empty()&&converted.capacity()==n);
    converted.resize(n);assert(std::all_of(converted.begin(),converted.end(),[](uint8_t v){return v==0;}));
    capture.TakeInitial(converted,n);assert(converted.size()==n);
  }
  auto reused=pool.Take(n);assert(reused.empty()&&reused.capacity()==n);
  pool.Return(reused);
  {Buffer converted,raw;ScopedTextureCapturePayloads capture(nullptr,converted,raw);capture.TakeInitial(raw,n);assert(!raw.capacity());raw.resize(n);}
  assert(pool.Take(n).capacity()==n);
  for(size_t i=0;i<20000;++i){
    Buffer converted,raw;ScopedTextureCapturePayloads capture(&pool,converted,raw);
    size_t size=4096+(i*997)%258049;Buffer& chosen=i%2?converted:raw;
    capture.TakeInitial(chosen,size);assert(chosen.empty());chosen.resize(size,0);
    assert(std::all_of(chosen.begin(),chosen.end(),[](uint8_t v){return v==0;}));chosen.back()=0x45;
  }
  puts("texture scratch recycling, final ownership and 20000 fills passed");
}
