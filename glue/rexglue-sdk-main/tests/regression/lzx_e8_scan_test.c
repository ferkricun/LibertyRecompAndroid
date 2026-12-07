#define _POSIX_C_SOURCE 200809L
#include "rex_lzx_e8_scan.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static uint32_t state = 123456789;
static uint32_t rng(void) { state ^= state << 13; state ^= state >> 17; state ^= state << 5; return state; }
static int32_t read32(const unsigned char *p) { return (int32_t)((uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24); }
static void operand(unsigned char *p, int curpos, int filesize) {
    int abs_off = read32(p);
    if (abs_off >= -curpos && abs_off < filesize) {
        int rel_off = abs_off >= 0 ? abs_off - curpos : abs_off + filesize;
        uint32_t bits = (uint32_t)rel_off;
        for (unsigned i=0;i<4;++i) p[i]=(unsigned char)(bits>>(8*i));
    }
}
__attribute__((noinline)) static void original(unsigned char *data, size_t size, int curpos, int filesize) {
    if (size <= 10) return;
    unsigned char *end=data+size-10;
    while (data<end) {
        if (*data++ != 0xE8) { ++curpos; continue; }
        operand(data,curpos,filesize);
        data+=4; curpos+=5;
    }
}
__attribute__((noinline)) static void next(unsigned char *data, size_t size, int curpos, int filesize) {
    if (size <= 10) return;
    unsigned char *end=data+size-10;
    while (data<end) {
        unsigned char *found=rex_lzx_find_e8(data,end);
        curpos+=(int)(found-data);
        if (found==end) break;
        data=found+1;
        operand(data,curpos,filesize);
        data+=4; curpos+=5;
    }
}
static void check(void) {
    unsigned char a[4096], b[4096];
    for(unsigned trial=0;trial<50000;++trial) {
        size_t n=rng()%4096, off=rng()%16;
        if(n+off>sizeof a) n=sizeof a-off;
        for(size_t i=0;i<sizeof a;++i) a[i]=(unsigned char)rng();
        if(trial%5==0) memset(a+off,0xE8,n);
        if(trial%5==1) memset(a+off,0,n);
        if(trial%5==2) for(size_t i=0;i+5<n;i+=11) {a[off+i]=0xE8; memset(a+off+i+1,0,4);}
        memcpy(b,a,sizeof a);
        int pos=(int)(rng()%100000000), file=(int)(rng()%100000000);
        original(a+off,n,pos,file); next(b+off,n,pos,file);
        assert(!memcmp(a,b,sizeof a));
    }
    puts("PASS 50000 differential frames");
}
static double now(void){struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return t.tv_sec*1000.0+t.tv_nsec/1e6;}
static int cmp(const void *a,const void *b){double x=*(const double*)a,y=*(const double*)b;return (x>y)-(x<y);}
int main(int argc,char **argv){(void)argv;check();if(argc==1)return 0;
    enum {N=32768,F=256,REPS=8};
    unsigned char *src=malloc(N*F), *dst=malloc(N*F); assert(src&&dst);
    for(unsigned pattern=0;pattern<4;++pattern){
        for(size_t i=0;i<N*F;++i)src[i]=(unsigned char)rng();
        if(pattern==1) memset(src,0,N*F);
        if(pattern==2) for(size_t i=0;i+5<N*F;i+=16){src[i]=0xE8;memset(src+i+1,0,4);}
        if(pattern==3) memset(src,0xE8,N*F);
        double ts[2][7];uint64_t sums[2];
        for(unsigned t=0;t<7;++t)for(unsigned k=0;k<2;++k){unsigned mode=(t+k)&1;uint64_t sum=0;double elapsed=0;
            for(unsigned rep=0;rep<REPS;++rep){memcpy(dst,src,N*F);double start=now();for(unsigned f=0;f<F;++f)(mode?next:original)(dst+N*f,N,(int)(N*f),N*F);elapsed+=now()-start;for(size_t i=0;i<N*F;i+=97)sum+=dst[i];}
            ts[mode][t]=elapsed;sums[mode]=sum;
        }assert(sums[0]==sums[1]);for(unsigned m=0;m<2;++m)qsort(ts[m],7,sizeof(double),cmp);printf("pattern %u: %.3f -> %.3f ms\n",pattern,ts[0][3],ts[1][3]);
    }free(src);free(dst);
}
