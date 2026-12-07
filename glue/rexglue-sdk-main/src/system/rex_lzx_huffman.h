#pragma once
#include <stdint.h>

/* Derived from libmspack readhuff.h (C) 2003-2014 Stuart Caie;
 * canonical table algorithm originally by David Tritscher. LGPL 2.1;
 * see thirdparty/libmspack/COPYING.LIB.
 *
 * MSB-first canonical decode table. Same traversal and writes as libmspack's
 * make_decode_table; bucket symbols by length once instead of rescanning
 * the entire alphabet for each length. LZX's largest alphabet is 2576.
 * Caller must restrict to nbits == 12 and nsyms == 250 or 2576. */
static inline int rex_lzx_make_decode_table(unsigned int nsyms, unsigned int nbits,
                                            unsigned char *length, unsigned short *table) {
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
            for (fill = bit_mask; fill-- > 0;) table[leaf++] = (unsigned short)sym;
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
