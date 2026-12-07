#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

/* Search only the bytes the original E8 loop would examine. The caller
 * retains the existing four-byte operand handling and five-byte skip. */
static inline unsigned char *rex_lzx_find_e8(unsigned char *data,
                                             unsigned char *end) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__ && (defined(__GNUC__) || defined(__clang__))
    if (data == end || *data == 0xe8) return data;
    while ((size_t)(end - data) >= 8) {
        uint64_t word;
        memcpy(&word, data, sizeof(word));
        word ^= UINT64_C(0xe8e8e8e8e8e8e8e8);
        uint64_t hits = (word - UINT64_C(0x0101010101010101)) & ~word & UINT64_C(0x8080808080808080);
        /* A borrow can flag a later byte, but never precedes the first zero. */
        if (hits) return data + ((unsigned)__builtin_ctzll(hits) >> 3);
        data += 8;
    }
#endif
    while (data < end && *data != 0xe8) ++data;
    return data;
}
