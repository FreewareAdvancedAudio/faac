/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef FAAC_DRM_AAC_H
#define FAAC_DRM_AAC_H

#include <stdint.h>

/* DRM protects the side information, including TNS, up to the first
 * spectral bit. The check byte precedes those bits on the wire. */
static inline uint8_t drm_crc8(const uint8_t *data, unsigned bits)
{
    uint8_t crc = 0xff;
    for (unsigned i = 0; i < bits; ++i) {
        unsigned bit = data[i / 8] >> (7 - i % 8);
        crc = (crc << 1) ^ (((crc >> 7) ^ bit) & 1 ? 0x1d : 0);
    }
    return (uint8_t)~crc;
}

/* ISO/IEC 14496-3, Huffman codeword reordering. Books 1..10 are
 * processed in pairs. Each virtual escape book has its own pass. */
static const uint8_t drm_order[] = {
    11, 31, 30, 29, 28, 27, 26, 25, 24, 23, 22, 21, 20, 19, 18, 17, 16, 9, 7, 5, 3, 1
};
static const uint8_t drm_max_bits[32] = {
    0,11,9,20,16,13,11,14,12,17,14,49,0,0,0,0,
    14,17,21,21,25,25,29,29,29,29,33,33,33,37,37,41
};

typedef struct { uint16_t lo, hi; } DrmSegment;

static inline int drm_match(unsigned pass, unsigned book)
{
    return book == pass || (pass < 11 && book == pass + 1);
}
#endif
