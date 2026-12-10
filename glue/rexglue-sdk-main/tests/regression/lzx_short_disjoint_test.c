#define _POSIX_C_SOURCE 200809L
#define REX_LZX_FAST_SHORT_DISJOINT 1
#include "rex_lzx_match_copy.h"
static inline void old_copy(unsigned char *dest, size_t distance,
                                      size_t count) {
    const unsigned char *src = dest - distance;
    if (count < 24 || distance == 0) {
        while (count--) *dest++ = *src++;
    } else if (distance >= count) {
        memcpy(dest, src, count);
    } else if (distance == 1) {
        memset(dest, *src, count);
    } else if (distance == 2) {
        uint16_t word;
        memcpy(&word, src, sizeof word);
        const uint64_t pattern = (uint64_t)word * UINT64_C(0x0001000100010001);
        while (count >= 8) { memcpy(dest, &pattern, 8); dest += 8; count -= 8; }
        if (count) memcpy(dest, &pattern, count);
    } else {
        size_t done = distance;
        memcpy(dest, src, distance);
        while (done < count) {
            size_t chunk = count - done < done ? count - done : done;
            memcpy(dest + done, dest, chunk);
            done += chunk;
        }
    }
}

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
static uint32_t state=12345;
static uint32_t rnd(void){state^=state<<13;state^=state>>17;state^=state<<5;return state;}
static void check(size_t d,size_t n,size_t off){unsigned char a[1024],b[1024]; for(size_t i=0;i<sizeof a;i++)a[i]=(unsigned char)rnd();memcpy(b,a,sizeof a);for(size_t i=0;i<n;i++)a[off+i]=a[off+i-d];rex_lzx_copy_match(b+off,d,n);assert(!memcmp(a,b,sizeof a));}
#define N (1u<<20)
static struct {uint16_t d,n;} jobs[N];
static volatile unsigned checksum;
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return 1000.*t.tv_sec+t.tv_nsec/1e6;}
static double bench(int fast){unsigned char b[1024];for(unsigned i=0;i<sizeof b;i++)b[i]=(unsigned char)(i*73+19); unsigned sum=0; double start=now(); if(fast){for(unsigned i=0;i<N;i++){unsigned off=512+(i&15);rex_lzx_copy_match(b+off,jobs[i].d,jobs[i].n);sum+=b[off+jobs[i].n-1];}}else{for(unsigned i=0;i<N;i++){unsigned off=512+(i&15);old_copy(b+off,jobs[i].d,jobs[i].n);sum+=b[off+jobs[i].n-1];}}checksum=sum;return now()-start;}
static int cmp(const void*a,const void*b){double x=*(const double*)a,y=*(const double*)b;return (x>y)-(x<y);}
int main(int argc,char**argv){(void)argv;if(argc==1){for(size_t d=0;d<=256;d++)for(size_t n=0;n<=40;n++)for(size_t off=384;off<392;off++)check(d,n,off);for(unsigned i=0;i<100000;i++)check(rnd()%385,rnd()%258,384+rnd()%16);puts("184296 exact dictionary comparisons passed");return 0;}for(unsigned mode=0;mode<5;mode++){for(unsigned i=0;i<N;i++){unsigned n=mode==3?24+rnd()%234:mode==4?2+rnd()%256:2+rnd()%22;unsigned d=mode==1?1+rnd()%n:mode==2||mode==4?1+rnd()%384:n+rnd()%(385-n);jobs[i].d=d;jobs[i].n=n;}double a[7],b[7];for(unsigned t=0;t<7;t++){unsigned x,y;if(t&1){b[t]=bench(1);y=checksum;a[t]=bench(0);x=checksum;}else{a[t]=bench(0);x=checksum;b[t]=bench(1);y=checksum;}assert(x==y);}qsort(a,7,sizeof(double),cmp);qsort(b,7,sizeof(double),cmp);printf("mode %u %.3f %.3f\n",mode,a[3],b[3]);} }
