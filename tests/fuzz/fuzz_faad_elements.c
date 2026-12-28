/*
 * FAAD - Freeware Advanced Audio Decoder
 * Copyright (C) 2026 Nils Schimmelmann
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 */

/*
 * libFuzzer harness for the order of elements in a frame. The input is a list of elements, each
 * well formed, so that it takes few bytes to change the layout in the middle of a frame.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "faad3.h"
#include "bitwriter.h"

enum { ID_SCE = 0, ID_CPE = 1, ID_LFE = 3, ID_PCE = 5, ID_FIL = 6, ID_END = 7 };
enum { SBR_BYTES = 24 };

typedef struct {
    const uint8_t *data;
    size_t left;
} input;

static uint8_t next(input *in)
{
    return in->left ? (in->left--, *in->data++) : 0;
}

/* A silent channel. The windows decide whether spectra or blocks are mixed. */
static void put_ics(bitwriter *w, uint32_t seq)
{
    put(w, 100, 8);                   /* global_gain */
    put(w, 0, 1);
    put(w, seq, 2);
    put(w, 0, 1);
    put(w, 0, seq == 2 ? 4 + 7 : 6 + 1); /* max_sfb 0 */
    put(w, 0, 3);                     /* no pulse, TNS or gain control */
}

static void put_channels(bitwriter *w, uint32_t id, uint32_t arg)
{
    put(w, id, 3);
    put(w, arg & 3, 4);
    if (id == ID_CPE) {
        put(w, 0, 1);                 /* no common window */
        put_ics(w, arg >> 2 & 3);
    }
    put_ics(w, arg >> 2 & 3);
}

static void put_pce(bitwriter *w, uint32_t arg)
{
    uint32_t sce = arg & 1, front = arg >> 1 & 3, back = arg >> 3 & 3, lfe = arg >> 5 & 1;
    put(w, ID_PCE, 3);
    put(w, 0, 4);
    put(w, 1, 2);                     /* profile: LC */
    put(w, 3, 4);                     /* 48 kHz */
    put(w, sce + front, 4);
    put(w, 0, 4);
    put(w, back, 4);
    put(w, lfe, 2);
    put(w, 0, 3 + 4 + 3);
    if (sce) put(w, 0, 5);
    for (uint32_t i = 0; i < front + back; i++) put(w, 16 | i, 5);
    if (lfe) put(w, 0, 4);
    while (w->bits % 8) put(w, 0, 1);
    put(w, 0, 8);
}

static void put_sbr(bitwriter *w, input *in)
{
    put(w, ID_FIL, 3);
    put(w, 15, 4);
    put(w, SBR_BYTES - 14, 8);
    put(w, 13, 4);                    /* EXT_SBR_DATA */
    put(w, next(in), 4);
    for (int i = 1; i < SBR_BYTES; i++) put(w, next(in), 8);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    input in = { data, size };
    faad_config cfg;
    if (faad_config_init(&cfg, sizeof(cfg)) != FAAD_OK) abort();
    cfg.stream_format = FAAD_STREAM_ADTS;
    cfg.downmix_mode = next(&in) & 1 ? FAAD_DOWNMIX_STEREO : FAAD_DOWNMIX_MONO;
    faad_decoder *dec = NULL;
    if (faad_decoder_open(&cfg, NULL, 0, &dec) != FAAD_OK) return 0;

    static uint8_t pcm[2048 * 8 * 4];
    for (int f = 0; f < 16 && in.left; f++) {
        bitwriter w = { .bits = 0 };
        uint32_t config = next(&in), id;
        put_adts_begin(&w, config & 7);
        do {
            uint32_t op = next(&in);
            id = op & 7;
            if (id == ID_PCE) put_pce(&w, next(&in));
            else if (id == ID_FIL) put_sbr(&w, &in);
            else if (id == ID_SCE || id == ID_CPE || id == ID_LFE) put_channels(&w, id, op >> 3);
        } while (id != ID_END && in.left && w.bits < 8 * (sizeof(w.data) - 64));
        if (config & 8) put(&w, ID_SCE, 3); /* cut short */
        else put(&w, ID_END, 3);

        /* A buffer of exactly the frame, so that ASan sees one byte too many. */
        uint32_t len = put_adts_end(&w), used = 0, written = 0, flags = 0;
        uint8_t *frame = malloc(len);
        if (!frame) break;
        memcpy(frame, w.data, len);
        (void)faad_decode_frame(dec, frame, len, &used, pcm, sizeof(pcm), &written, &flags);
        free(frame);
        if (used > len || written > sizeof(pcm)) abort();
    }
    faad_decoder_close(&dec);
    return 0;
}
