#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Model readbits.h's refill contract: a short read is allowed; EOF yields
 * exactly one synthetic zero word, then a read error. */
struct state {
    unsigned char buf[64];
    const unsigned char *src;
    size_t size, pos, chunk, calls, fail_at;
    size_t ptr, end;
    unsigned int bit_buffer;
    int bits_left, eof;
};
static int refill(struct state *s, unsigned char **p, unsigned char **e) {
    if (++s->calls == s->fail_at) return -1;
    size_t n = s->size - s->pos;
    if (n > s->chunk) n = s->chunk;
    if (!n) {
        if (s->eof) return -1;
        s->eof = 1; n = 2; s->buf[0] = s->buf[1] = 0;
    } else {
        memcpy(s->buf, s->src + s->pos, n); s->pos += n;
    }
    *p = s->buf; *e = s->buf + n;
    return 0;
}
#define READ_IF_NEEDED do { if (i_ptr >= i_end && refill(s, &i_ptr, &i_end)) goto error; } while (0)
#define INJECT_BITS(v,n) (bit_buffer |= (unsigned int)(v) << (32-(n)-bits_left), bits_left += (n))
#define READ_BYTES do { unsigned char b0,b1; READ_IF_NEEDED; b0=*i_ptr++; READ_IF_NEEDED; b1=*i_ptr++; INJECT_BITS((b1<<8)|b0,16); } while(0)
#define RUN(name) \
static int name(struct state *s, unsigned n, unsigned *out) { \
    unsigned char *i_ptr=s->buf+s->ptr, *i_end=s->buf+s->end; \
    unsigned int bit_buffer=s->bit_buffer; int bits_left=s->bits_left; int rc=0; \
    while(bits_left < (int)n) READ_BYTES; \
    *out=bit_buffer>>(32-n); bit_buffer<<=n; bits_left-=(int)n; goto save; \
error: rc=-1; \
save: s->ptr=(size_t)(i_ptr-s->buf); s->end=(size_t)(i_end-s->buf); \
    s->bit_buffer=bit_buffer; s->bits_left=bits_left; return rc; \
}
RUN(original)
#include "rex_lzx_read_pair.h"
RUN(optimized)
static uint32_t random32(uint32_t *s) { *s ^= *s<<13; *s ^= *s>>17; *s ^= *s<<5; return *s; }
int main(void) {
    unsigned char data[257]; uint32_t rng=0x98765432; size_t steps=0;
    for (size_t trial=0; trial<50000; ++trial) {
        for (size_t i=0;i<sizeof data;++i) data[i]=(unsigned char)random32(&rng);
        struct state a={0}; a.src=data; a.size=random32(&rng)%258; a.chunk=1+random32(&rng)%64;
        a.fail_at=trial%3==0 ? 1+random32(&rng)%30 : 0;
        struct state b=a;
        for (;;) {
            unsigned n=1+random32(&rng)%17, x=0, y=0;
            int r=original(&a,n,&x), t=optimized(&b,n,&y); ++steps;
            assert(r==t && x==y && a.ptr==b.ptr && a.end==b.end && a.pos==b.pos &&
                   a.calls==b.calls && a.eof==b.eof && a.bit_buffer==b.bit_buffer && a.bits_left==b.bits_left);
            if(r) break;
        }
    }
    printf("50000 streams, %zu read transitions passed\n",steps);
}
