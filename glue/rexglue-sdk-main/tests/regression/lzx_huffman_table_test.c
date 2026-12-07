#include "rex_lzx_huffman.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <stdlib.h>
/* MSB branch of pinned libmspack make_decode_table, for differential test.
 * (C) 2003-2014 Stuart Caie; LGPL 2.1. */
static int original(unsigned int nsyms, unsigned int nbits, unsigned char *length, unsigned short *table) {
    unsigned short sym, next_symbol;
    unsigned int leaf, fill;
    unsigned char bit_num;
    unsigned int pos=0, table_mask=1u<<nbits, bit_mask=table_mask>>1;
    for(bit_num=1;bit_num<=nbits;bit_num++) {
        for(sym=0;sym<nsyms;sym++) {
            if(length[sym]!=bit_num)continue;
            leaf=pos;
            if((pos+=bit_mask)>table_mask)return 1;
            for(fill=bit_mask;fill-->0;)table[leaf++]=sym;
        }
        bit_mask>>=1;
    }
    if(pos==table_mask)return 0;
    for(sym=pos;sym<table_mask;sym++)table[sym]=0xFFFF;
    next_symbol=((table_mask>>1)<nsyms)?nsyms:(table_mask>>1);
    pos<<=16;table_mask<<=16;bit_mask=1u<<15;
    for(bit_num=nbits+1;bit_num<=16;bit_num++) {
        for(sym=0;sym<nsyms;sym++) {
            if(length[sym]!=bit_num)continue;
            if(pos>=table_mask)return 1;
            leaf=pos>>16;
            for(fill=0;fill<(unsigned)(bit_num-nbits);fill++) {
                if(table[leaf]==0xFFFF) {
                    table[next_symbol<<1]=0xFFFF;
                    table[(next_symbol<<1)+1]=0xFFFF;
                    table[leaf]=next_symbol++;
                }
                leaf=table[leaf]<<1;
                if((pos>>(15-fill))&1)leaf++;
            }
            table[leaf]=sym;pos+=bit_mask;
        }
        bit_mask>>=1;
    }
    return pos==table_mask?0:1;
}
static uint32_t rng=31971;
static uint32_t rnd(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
static void lengths(unsigned char *l,unsigned n,unsigned leaves){
    unsigned char depths[2576]={0}; depths[0]=0;
    for(unsigned k=1;k<leaves;k++){
        unsigned i;do{i=rnd()%k;}while(depths[i]==16);
        ++depths[i];depths[k]=depths[i];
    }
    memset(l,0,n);memcpy(l,depths,leaves);
    for(unsigned i=n-1;i;i--){unsigned j=rnd()%(i+1);unsigned char x=l[i];l[i]=l[j];l[j]=x;}
}
static unsigned short a[4096+2576*2],b[4096+2576*2];
static unsigned char l[2576];
static void verify(void){
    unsigned successes=0, failures=0;
    for(unsigned t=0;t<40000;t++){
        unsigned n=t%2?2576:250, leaves=2+rnd()%(n-1);
        lengths(l,n,leaves);
        switch(t%8){case 0:memset(l,0,n);break;case 1:l[rnd()%n]=17;break;case 2:l[rnd()%n]=1;break;case 3:l[rnd()%n]=0;break;default:break;}
        memset(a,0xA5,sizeof(a));memset(b,0xA5,sizeof(b));
        int x=original(n,12,l,a),y=rex_lzx_make_decode_table(n,12,l,b);
        assert(x==y);assert(!memcmp(a,b,sizeof(a)));successes+=!x;failures+=!!x;
    }
    for(unsigned t=0;t<2000;t++) {
        unsigned n=t%2?2576:250;
        memset(l,0,n);for(unsigned k=0;k<15;k++)l[k]=(unsigned char)(k+1);l[15]=l[16]=16;
        for(unsigned k=n-1;k;k--){unsigned j=rnd()%(k+1);unsigned char x=l[k];l[k]=l[j];l[j]=x;}
        memset(a,0xA5,sizeof(a));memset(b,0xA5,sizeof(b));
        int x=original(n,12,l,a),y=rex_lzx_make_decode_table(n,12,l,b);
        assert(x==0 && y==0);assert(!memcmp(a,b,sizeof(a)));++successes;
    }
    printf("42000 exact comparisons: %u success, %u failure\n",successes,failures);
}
static volatile unsigned sink;
static double bench(int mode,unsigned n,unsigned leaves){
    enum {N=128};static unsigned char inputs[N][2576];
    rng=11;for(unsigned i=0;i<N;i++)lengths(inputs[i],n,leaves);
    clock_t start=clock();for(unsigned i=0;i<16000;i++){
        int r=mode?rex_lzx_make_decode_table(n,12,inputs[i%N],a):original(n,12,inputs[i%N],a);
        sink+=r+a[i%4096];
    }
    return 1000.0*(clock()-start)/CLOCKS_PER_SEC;
}
int main(int argc,char **argv){(void)argv;if(argc==1){verify();return 0;}unsigned n[]={250,2576,2576,2576};unsigned leaves[]={200,320,650,1800};for(unsigned j=0;j<4;j++){printf("%u/%u:",n[j],leaves[j]);for(unsigned k=0;k<5;k++){double x,y;if(k%2){y=bench(1,n[j],leaves[j]);x=bench(0,n[j],leaves[j]);}else{x=bench(0,n[j],leaves[j]);y=bench(1,n[j],leaves[j]);}printf(" %.2f/%.2f",x,y);}puts("");}return 0;}
