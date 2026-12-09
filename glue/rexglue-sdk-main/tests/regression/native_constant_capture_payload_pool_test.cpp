#include "native_constant_capture_payload_pool.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <thread>
using namespace rex::graphics::gta4_native;
using Pool=NativeConstantCapturePayloadPool;
using Buffer=Pool::Buffer;
void Bounds(){
  Pool p;
  size_t retained=0;
  for(size_t n:{Pool::kPixelBytes,Pool::kVertexBytes}){
    std::array<Buffer,Pool::kSlotsPerBank+1> buffers;
    for(auto& b:buffers){b=Buffer(n,0x44);p.Return(b);}
    for(size_t i=0;i<Pool::kSlotsPerBank;++i)assert(!buffers[i].capacity());
    assert(buffers.back().capacity()==n);
    Buffer sufficient(n), wrong(512);
    assert(!p.TakeInto(sufficient,n)); assert(sufficient.size()==n);
    assert(!p.TakeInto(wrong,n-1)); assert(wrong.size()==512);
    for(size_t i=0;i<Pool::kSlotsPerBank;++i){
      Buffer b(128);assert(p.TakeInto(b,n));assert(b.empty()&&b.capacity()==n);retained+=b.capacity();
    }
    Buffer b;assert(!p.TakeInto(b,n));
  }
  assert(retained==Pool::kMaximumRetainedBytes);
  Buffer invalid(5000);p.Return(invalid);assert(invalid.size()==5000);
}
void Concurrent(){
  Pool p; std::array<std::thread,4> threads;
  for(size_t t=0;t<threads.size();++t)threads[t]=std::thread([&,t]{
    for(size_t i=0;i<10000;++i){
      size_t n=(i+t)%2?Pool::kPixelBytes:Pool::kVertexBytes;
      Buffer b; p.TakeInto(b,n); assert(b.empty());
      b.assign(n,uint8_t(i+t));
      assert(std::all_of(b.begin(),b.end(),[&](uint8_t v){return v==uint8_t(i+t);}));
      p.Return(b);
      assert(!b.capacity()||(b.capacity()==n&&b.size()==n));
    }
  });
  for(auto& t:threads)t.join();
}
int main(){assert(&ConstantCapturePayloadPool()==&ConstantCapturePayloadPool());Bounds();Concurrent();std::puts("exact bank bounds and 40000 contended operations passed");}
