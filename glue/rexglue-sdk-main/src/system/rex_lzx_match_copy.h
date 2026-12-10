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
#if defined(REX_LZX_FAST_SHORT_DISJOINT)
        /* The two fixed-size transfers may overlap each other in the
         * destination, but neither overlaps the source range. Every load
         * and store remains inside the validated match. */
        if (count >= 4 && distance >= count) {
            if (count >= 16) { memcpy(dest, src, 16); memcpy(dest + count - 16, src + count - 16, 16); }
            else if (count >= 8) { memcpy(dest, src, 8); memcpy(dest + count - 8, src + count - 8, 8); }
            else { memcpy(dest, src, 4); memcpy(dest + count - 4, src + count - 4, 4); }
        } else
#endif
        {
            while (count--) *dest++ = *src++;
        }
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
