#pragma once
#include <stdint.h>
#include <string.h>

/* Derived from libmspack readhuff.h (C) 2003-2014 Stuart Caie;
 * canonical table algorithm originally by David Tritscher. LGPL 2.1;
 * see thirdparty/libmspack/COPYING.LIB.
 *
 * MSB-first canonical decode table. Same traversal and writes as libmspack's
 * make_decode_table; bucket symbols by length once instead of rescanning
 * the entire alphabet for each length. LZX's largest alphabet is 2576.
 * Caller must restrict to nbits == 12 and nsyms == 250 or 2576. */
static inline int rex_lzx_make_decode_table_impl(unsigned int nsyms, unsigned int nbits,
                                            unsigned char *length, unsigned short *table, int packed) {
    /* Only consume lengths 1..16. Clang's grouped path skips all-zero
     * groups and buckets other byte values without a per-symbol branch.
     * GCC showed a dense-tree regression, so retain its previous path. */
#if defined(__clang__)
    uint16_t head[256], next[2576];
#else
    uint16_t head[17], next[2576];
#endif
    unsigned int pos = 0, table_mask = 1u << nbits, bit_mask = table_mask >> 1;
    unsigned int leaf, fill, sym, bit_num, next_symbol;
    for (bit_num = 0; bit_num < sizeof head / sizeof head[0]; ++bit_num) head[bit_num] = UINT16_MAX;
#if defined(__clang__)
    sym = nsyms;
    while (sym >= 8) {
        uint64_t group;
        memcpy(&group, length + sym - 8, sizeof group);
        if (!group) { sym -= 8; continue; }
        for (unsigned int i = 0; i < 8; ++i) {
            --sym;
            unsigned int len = length[sym];
            next[sym] = head[len];
            head[len] = (uint16_t)sym;
        }
    }
    while (sym != 0) {
        --sym;
        unsigned int len = length[sym];
        next[sym] = head[len];
        head[len] = (uint16_t)sym;
    }
#else
    for (sym = nsyms; sym != 0;) {
        --sym;
        unsigned int len = length[sym];
        if (len && len <= 16) {
            next[sym] = head[len];
            head[len] = (uint16_t)sym;
        }
    }
#endif
    for (bit_num = 1; bit_num <= nbits; ++bit_num) {
        for (sym = head[bit_num]; sym != UINT16_MAX; sym = next[sym]) {
            leaf = pos;
            if ((pos += bit_mask) > table_mask) return 1;
            /* Direct entries: high nibble 2..13 encodes length+1; raw
             * branch indices fit below 8192 (maximum node index 4623). */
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

static inline int rex_lzx_make_decode_table(unsigned int nsyms, unsigned int nbits,
                                            unsigned char *length, unsigned short *table) {
    return rex_lzx_make_decode_table_impl(nsyms, nbits, length, table, 0);
}
static inline int rex_lzx_make_packed_decode_table(unsigned int nsyms, unsigned int nbits,
                                                   unsigned char *length, unsigned short *table) {
    return rex_lzx_make_decode_table_impl(nsyms, nbits, length, table, 1);
}

/* Used only for MAINTREE and LENGTH after successful construction. The
 * indirect subtree retains the upstream representation and traversal. */
#define REX_LZX_READ_PACKED_HUFFSYM(tbl, var) do { \
    ENSURE_BITS(HUFF_MAXBITS); \
    huff_sym = HUFF_TABLE(tbl, PEEK_BITS(TABLEBITS(tbl))); \
    if (huff_sym >= 0x2000u) { \
        huff_idx = (huff_sym >> 12) - 1; \
        (var) = huff_sym & 0x0FFFu; \
    } else { \
        HUFF_TRAVERSE(tbl); \
        (var) = huff_sym; \
        huff_idx = HUFF_LEN(tbl, huff_sym); \
    } \
    REMOVE_BITS(huff_idx); \
} while (0)
