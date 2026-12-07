#include "gta4_audio_peak_window.h"
#define gta4 old_gta4
#include "old.h"
#undef gta4
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>
using namespace gta4::audio;
using Input=std::array<uint32_t, kPeakHistory+kPeakFastSamples>;
static bool Old(PeakWindow& p,const Input& x){return old_gta4::audio::BuildPeakWindow(p,[&](unsigned i){return x[i];},[&](unsigned i){return x[kPeakHistory+i];});}
static bool New(PeakWindow& p,const Input& x){return BuildPeakWindow(p,[&](unsigned i){return x[i];},[&](unsigned i){return x[kPeakHistory+i];});}
int main(int argc,char**){std::mt19937 rng(0x12345678);std::vector<Input> data(4096);for(unsigned k=0;k<100000;++k){Input x;for(unsigned i=0;i<x.size();++i){uint32_t v=0x10000000u+rng()%0x6f800000u;switch(k%7){case 1:v=0;break;case 2:v=0x3f000000+i;break;case 3:v=0x3f000000-i;break;case 4:v=0x3f800000;break;case 5:v=(i%21==0)?0x40000000:0x3e800000;break;}x[i]=v|(rng()&0x80000000u);}if(k%11==0)x[rng()%x.size()]=0x7f800000;if(k%13==0)x[rng()%x.size()]=1;PeakWindow a{},b{};bool p=Old(a,x),q=New(b,x);assert(p==q&&a==b);if(q){for(unsigned i=0;i<b.size();++i){uint32_t m=0;for(unsigned j=i;j<=i+kPeakHistory;++j)m=std::max(m,x[j]&0x7fffffffu);assert(b[i]==m);}}if(k<data.size()){for(auto& v:x)if((v&0x7fffffffu)<0x10000000u||(v&0x7fffffffu)>=0x7f800000u)v=0;data[k]=x;}}puts("PASS 100000 windows");if(argc==1)return 0;for(unsigned mode=0;mode<3;++mode){if(mode==1)for(auto& x:data)for(auto& v:x)v=0x10000000u+rng()%0x6f800000u;if(mode==2)for(auto& x:data)for(unsigned i=0;i<x.size();++i)x[i]=0x3f000000+i;double t[2][7];uint64_t sum[2]{};for(unsigned r=0;r<7;++r)for(unsigned k=0;k<2;++k){unsigned n=(r+k)&1;auto f=n?New:Old;auto st=std::chrono::steady_clock::now();uint64_t s=0;for(unsigned rep=0;rep<32;++rep)for(auto& x:data){PeakWindow p;assert(f(p,x));s+=p[(rep+5)%p.size()];}t[n][r]=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-st).count();sum[n]=s;}assert(sum[0]==sum[1]);for(auto& a:t)std::sort(a,a+7);printf("mode %u %.3f -> %.3f ms (%+.1f%%)\n",mode,t[0][3],t[1][3],100*(t[1][3]/t[0][3]-1));}}
