#define _POSIX_C_SOURCE 200809L
#include "rex_lzx_huffman.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <time.h>
static inline int old_build(unsigned int nsyms, unsigned int nbits,
                                            unsigned char *length, unsigned short *table, int packed) {
    uint16_t head[17], next[2576];
    unsigned int pos = 0, table_mask = 1u << nbits, bit_mask = table_mask >> 1;
    unsigned int leaf, fill, sym, bit_num, next_symbol;
    for (bit_num = 0; bit_num <= 16; ++bit_num) head[bit_num] = UINT16_MAX;
    for (sym = nsyms; sym != 0;) {
        --sym;
        unsigned int len = length[sym];
        if (len && len <= 16) {
            next[sym] = head[len];
            head[len] = (uint16_t)sym;
        }
    }
    for (bit_num = 1; bit_num <= nbits; ++bit_num) {
        for (sym = head[bit_num]; sym != UINT16_MAX; sym = next[sym]) {
            leaf = pos;
            if ((pos += bit_mask) > table_mask) return 1;
            const unsigned short entry = (unsigned short)(sym | (packed ? ((bit_num + 1) << 12) : 0));
            for (fill = bit_mask; fill-- > 0;) table[leaf++] = entry;
        }
        bit_mask >>= 1;
    }
    if (pos == table_mask) return 0;
    for (sym = pos; sym < table_mask; ++sym) table[sym] = 0xFFFF;
    next_symbol = ((table_mask >> 1) < nsyms) ? nsyms : (table_mask >> 1);
    pos <<= 16;
    table_mask <<= 16;
    bit_mask = 1u << 15;
    for (bit_num = nbits + 1; bit_num <= 16; ++bit_num) {
        for (sym = head[bit_num]; sym != UINT16_MAX; sym = next[sym]) {
            if (pos >= table_mask) return 1;
            leaf = pos >> 16;
            for (fill = 0; fill < bit_num - nbits; ++fill) {
                if (table[leaf] == 0xFFFF) {
                    table[next_symbol << 1] = 0xFFFF;
                    table[(next_symbol << 1) + 1] = 0xFFFF;
                    table[leaf] = (unsigned short)next_symbol++;
                }
                leaf = table[leaf] << 1;
                if ((pos >> (15 - fill)) & 1) ++leaf;
            }
            table[leaf] = (unsigned short)sym;
            pos += bit_mask;
        }
        bit_mask >>= 1;
    }
    return pos == table_mask ? 0 : 1;
}

static uint32_t rng=0x9898292; static uint32_t rnd(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
static unsigned char lengths[2576], bank[256][2576];
static unsigned short a[9248],b[9248];
static void tree(unsigned n,unsigned count,int random_split,int shuffle){memset(lengths,0,n);lengths[0]=1;lengths[1]=1;for(unsigned j=2;j<count;++j){unsigned k=0;if(random_split){do{k=rnd()%j;}while(lengths[k]>=16);}else{for(unsigned i=1;i<j;i++)if(lengths[i]<lengths[k])k=i;}lengths[j]=++lengths[k];}if(shuffle)for(unsigned j=n-1;j;j--){unsigned k=rnd()%(j+1);unsigned char v=lengths[j];lengths[j]=lengths[k];lengths[k]=v;}}
static void check(unsigned n){for(int p=0;p<2;p++){memset(a,0xa5,sizeof a);memset(b,0xa5,sizeof b);assert(old_build(n,12,lengths,a,p)==rex_lzx_make_decode_table_impl(n,12,lengths,b,p));assert(!memcmp(a,b,sizeof a));}}
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return 1000.*t.tv_sec+t.tv_nsec/1e6;}
static volatile unsigned sink;
static double bench(unsigned n,int opt){unsigned sum=0;double t=now();for(unsigned rep=0;rep<80;rep++)for(unsigned k=0;k<256;k++){int rc=opt?rex_lzx_make_decode_table_impl(n,12,bank[k],b,1):old_build(n,12,bank[k],b,1);assert(!rc);sum+=b[(k+rep)&4095];}sink=sum;return now()-t;}
static int cmp(const void* a,const void*b){double x=*(const double*)a,y=*(const double*)b;return (x>y)-(x<y);}
int main(int argc,char**argv){(void)argv;for(unsigned i=0;i<4000;i++){unsigned n=i&1?2576:250;tree(n,2+rnd()%(n-1),i%3==0,i%5!=0);check(n);if(i%4==0)lengths[rnd()%n]=(unsigned char)(17+rnd()%239);else if(i%4==1)lengths[rnd()%n]=0;else if(i%4==2)lengths[rnd()%n]=1;else memset(lengths,0,n);check(n);}puts("16000 table comparisons passed");if(argc<2)return 0;unsigned sizes[]={250,2576,2576,2576,2576,2576,2576,250};unsigned counts[]={200,320,650,1800,320,2576,2,2};for(unsigned mode=0;mode<8;mode++){unsigned n=sizes[mode];for(unsigned k=0;k<256;k++){tree(n,counts[mode],k%2,mode<4);memcpy(bank[k],lengths,n);}double x[7],y[7];for(unsigned i=0;i<7;i++){if(i&1){y[i]=bench(n,1);unsigned z=sink;x[i]=bench(n,0);assert(z==sink);}else{x[i]=bench(n,0);unsigned z=sink;y[i]=bench(n,1);assert(z==sink);}}qsort(x,7,sizeof(double),cmp);qsort(y,7,sizeof(double),cmp);printf("mode %u %u/%u %.3f -> %.3f ms\n",mode,n,counts[mode],x[3],y[3]);}}
