/* SPDX-License-Identifier: LGPL-2.1-or-later
 * Synthetic nonzero LC access units exercise both frame lengths, every window
 * sequence and both window shapes. No external audio fixture is needed. */
#include <stdio.h>
#include <string.h>
#include "faad3.h"

typedef struct { uint8_t data[128]; unsigned bits; } Bits;
static void put(Bits *b, unsigned value, unsigned width)
{
    while (width--) {
        b->data[b->bits / 8] |= (uint8_t)(((value >> width) & 1) << (7 - b->bits % 8));
        b->bits++;
    }
}

static unsigned frame(Bits *b, unsigned sequence, unsigned shape)
{
    memset(b, 0, sizeof *b);
    unsigned groups = sequence == 2 ? 8 : 1;
    put(b, 0, 3); put(b, 0, 4); /* SCE, tag 0 */
    put(b, 180, 8);             /* global_gain */
    put(b, 0, 1); put(b, sequence, 2); put(b, shape, 1);
    put(b, 1, sequence == 2 ? 4 : 6); /* max_sfb */
    put(b, 0, sequence == 2 ? 7 : 1); /* grouping / predictor */
    for (unsigned g = 0; g < groups; ++g) {
        put(b, 1, 4); /* signed quad book 1 */
        put(b, 1, sequence == 2 ? 3 : 5); /* one section band */
    }
    for (unsigned g = 0; g < groups; ++g) put(b, 0, 1); /* SF delta 0 */
    put(b, 0, 1); put(b, 0, 1); put(b, 0, 1); /* pulse, TNS, gain */
    for (unsigned g = 0; g < groups; ++g) put(b, 16, 5); /* (1,0,0,0) */
    put(b, 7, 3); /* END */
    return (b->bits + 7) / 8;
}

int main(int argc, char **argv)
{
    FILE *dump = argc == 2 ? fopen(argv[1], "wb") : NULL;
    if (argc == 2 && !dump) return 1;
    unsigned lengths[] = { 1024,
#ifndef FAAD_DISABLE_DAB
        960,
#endif
    };
    static const unsigned sequences[] = { 0, 1, 2, 3, 0 };
    for (unsigned n = 0; n < sizeof lengths / sizeof lengths[0]; ++n) {
        for (unsigned shape = 0; shape < 2; ++shape) {
            uint8_t asc[] = { 0x11, lengths[n] == 960 ? 0x8c : 0x88 };
            faad_config cfg;
            faad_decoder *dec = NULL;
            faad_config_init(&cfg, sizeof cfg);
            cfg.stream_format = FAAD_STREAM_RAW;
            cfg.output_format = FAAD_OUTPUT_FLOAT;
            if (faad_decoder_open(&cfg, asc, sizeof asc, &dec) != FAAD_OK) return 1;
            for (unsigned j = 0; j < sizeof sequences / sizeof sequences[0]; ++j) {
                Bits b;
                float pcm[2 * 2048];
                uint32_t used = 0, wrote = 0, flags = 0;
                unsigned bytes = frame(&b, sequences[j], (shape + j / 2) % 2);
                faad_status st = faad_decode_frame(dec, b.data, bytes, &used,
                    pcm, sizeof pcm, &wrote, &flags);
                if (st != FAAD_OK || (flags & FAAD_FRAME_CONCEALED) || wrote != lengths[n] * sizeof(float)) {
                    fprintf(stderr, "window decode failed: length=%u sequence=%u shape=%u status=%d flags=%u bytes=%u\n",
                        lengths[n], sequences[j], shape, st, flags, wrote);
                    return 1;
                }
                int nonzero = 0;
                for (unsigned k = 0; k < wrote / sizeof(float); ++k) nonzero |= pcm[k] != 0;
                if (!nonzero) return 1;
                if (dump && fwrite(pcm, 1, wrote, dump) != wrote) return 1;
            }
            faad_decoder_close(&dec);
        }
    }
    if (dump && fclose(dump)) return 1;
    return 0;
}
