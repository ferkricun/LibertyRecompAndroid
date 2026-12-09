#pragma once

/* Called after readbits.h. Keep the original two independent refill checks
 * on the boundary path (including synthetic EOF bytes and read errors).
 * In the common case both bytes are already in the same input buffer. */
#undef READ_BYTES
#define READ_BYTES do {                                                \
    unsigned char b0, b1;                                              \
    if (i_end - i_ptr >= 2) {                                           \
        b0 = i_ptr[0]; b1 = i_ptr[1]; i_ptr += 2;                       \
    } else {                                                           \
        READ_IF_NEEDED; b0 = *i_ptr++;                                  \
        READ_IF_NEEDED; b1 = *i_ptr++;                                  \
    }                                                                  \
    INJECT_BITS((b1 << 8) | b0, 16);                                    \
} while (0)
