#include "rex_lzx_match_copy.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
static uint32_t seed=1729;
static uint32_t next(void){seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed;}
static void original(unsigned char *dest,size_t distance,size_t count){
  const unsigned char *src=dest-distance;
  while(count--)*dest++=*src++;
}
int main(void){
  unsigned char a[8192],b[8192];
  for(size_t t=0;t<100000;t++){
    size_t distance=t<32768?t%256:next()%4097;
    size_t count=t<32768?t/256:next()%4097;
    for(size_t i=0;i<sizeof(a);i++)a[i]=(unsigned char)next();
    memcpy(b,a,sizeof(a));
    original(a+4096,distance,count);
    rex_lzx_copy_match(b+4096,distance,count);
    assert(!memcmp(a,b,sizeof(a)));
  }
  puts("100000 exact dictionary match comparisons passed");
}
