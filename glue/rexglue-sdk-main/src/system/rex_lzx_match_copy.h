#pragma once
#include <stddef.h>
#include <string.h>

/* LZ matches may read bytes just produced by the same match. A single
 * memmove is NOT equivalent when source precedes destination and overlaps.
 * Keep the short/common path simple; use bounded nonoverlapping copies for
 * long matches. Caller has already validated the dictionary bounds. */
static inline void rex_lzx_copy_match(unsigned char *dest, size_t distance,
                                      size_t count) {
    const unsigned char *src = dest - distance;
    if (count < 24 || distance == 0) {
        while (count--) *dest++ = *src++;
    } else if (distance >= count) {
        memcpy(dest, src, count);
    } else if (distance == 1) {
        memset(dest, *src, count);
    } else {
        /* Seed one period, then double the initialized prefix. Every copy
         * is disjoint, including the final partial period. */
        size_t done = distance;
        memcpy(dest, src, distance);
        while (done < count) {
            size_t chunk = count - done < done ? count - done : done;
            memcpy(dest + done, dest, chunk);
            done += chunk;
        }
    }
}
