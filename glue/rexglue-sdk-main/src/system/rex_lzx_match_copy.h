#pragma once
#include <stddef.h>
#include <string.h>
#include <stdint.h>

/* LZ matches may read bytes just produced by the same match. A single
 * memmove is NOT equivalent when source precedes destination and overlaps.
 * Caller has already validated the dictionary bounds. */
static inline void rex_lzx_copy_match(unsigned char *dest, size_t distance,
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
