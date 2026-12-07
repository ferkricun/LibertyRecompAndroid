#define _POSIX_C_SOURCE 200809L
#include "rex_lzx_match_copy.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static void previous(unsigned char *dest, size_t distance, size_t count) {
    const unsigned char *src = dest - distance;
    if (count < 24 || distance == 0) {
        while (count--) *dest++ = *src++;
    } else if (distance >= count) {
        memcpy(dest, src, count);
    } else if (distance == 1) {
        memset(dest, *src, count);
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
static uint32_t seed = 0x828192u;
static uint32_t random_word(void) {
    seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
    return seed;
}
static void compare(size_t distance, size_t count, size_t off) {
    unsigned char a[1024], b[1024];
    for (size_t j = 0; j < sizeof a; ++j) a[j] = (unsigned char)random_word();
    memcpy(b, a, sizeof a);
    for (size_t j = 0; j < count; ++j) a[off+j] = a[off+j-distance];
    rex_lzx_copy_match(b+off, distance, count);
    assert(memcmp(a, b, sizeof a) == 0);
}
#define N (1u << 20)
struct match { unsigned short distance, count; };
static struct match matches[N];
static volatile unsigned checksum;
static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}
static double bench(int optimized) {
    unsigned char b[1024];
    for (unsigned i = 0; i < sizeof b; ++i) b[i] = (unsigned char)(i*73+19);
    unsigned sum = 0;
    double start = now();
    if (optimized) {
        for (unsigned i = 0; i < N; ++i) {
            const unsigned off = 512 + (i & 15);
            rex_lzx_copy_match(b+off, matches[i].distance, matches[i].count);
            sum += b[off+matches[i].count-1];
        }
    } else {
        for (unsigned i = 0; i < N; ++i) {
            const unsigned off = 512 + (i & 15);
            previous(b+off, matches[i].distance, matches[i].count);
            sum += b[off+matches[i].count-1];
        }
    }
    checksum = sum;
    return now()-start;
}
static int cmp(const void *a, const void *b) {
    double x = *(const double*)a, y = *(const double*)b;
    return (x>y)-(x<y);
}
int main(int argc, char **argv) {
    (void)argv;
    for (unsigned t = 0; t < 500000; ++t) {
        size_t d = t < 33024 ? t/129 : random_word()%513;
        size_t n = t < 33024 ? t%129 : random_word()%257;
        compare(d,n,512+random_word()%16);
    }
    for (unsigned off = 512; off < 528; ++off)
        for (unsigned n = 0; n <= 256; ++n) compare(2,n,off);
    puts("504112 exact whole-buffer comparisons");
    if (argc < 2) return 0;
    for (unsigned mode = 0; mode < 5; ++mode) {
        for (unsigned i = 0; i < N; ++i) {
            unsigned n = 2+random_word()%255, d = 1+random_word()%256;
            if (mode == 0) { n = 24+random_word()%232; d = 2; }
            if (mode == 1) { n = 24+random_word()%232; d = 4; }
            if (mode == 2) n = 2+random_word()%22;
            if (mode == 3) n = 24+random_word()%232;
            matches[i] = (struct match){d,n};
        }
        double a[7], b[7];
        for (unsigned k = 0; k < 7; ++k) {
            if (k & 1) { b[k] = bench(1); unsigned s = checksum; a[k] = bench(0); assert(s == checksum); }
            else { a[k] = bench(0); unsigned s = checksum; b[k] = bench(1); assert(s == checksum); }
        }
        qsort(a,7,sizeof(double),cmp); qsort(b,7,sizeof(double),cmp);
        printf("mode %u: %.3f -> %.3f ms\n",mode,a[3],b[3]);
    }
}
