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

/* A build plays streams of more channels than it holds if they are mixed down.
 * The streams are written by hand, since the encoder has the same limit, and
 * the wanted output is mixed here from each channel decoded as a mono stream. */
#include <math.h>
#include <stdbool.h>
#include <string.h>
#include "faad3.h"
#include "../../tests/ftest.h"
#include "bitwriter.h"

enum { FRAMES = 12, N = 1024, ID_SCE = 0, ID_CPE = 1, ID_LFE = 3, ID_PCE = 5, ID_FIL = 6, ID_END = 7 };
enum { BAD_FRAME = 6, GAIN = 170, HUGE_GAIN = 240 };
#define K 0.70710678f

typedef struct {
    const char *name;
    uint32_t config, channels;
    uint8_t elements[6];      /* 0xff ends the list */
    float left[8], right[8];  /* by channel in stream order, before scaling */
} layout;

static const layout layouts[] = {
    { "5.0", 5, 5, { ID_SCE, ID_CPE, ID_CPE, 0xff }, { K, 1, 0, K, 0 }, { K, 0, 1, 0, K } },
    { "5.1", 6, 6, { ID_SCE, ID_CPE, ID_CPE, ID_LFE, 0xff }, { K, 1, 0, K, 0, 0 }, { K, 0, 1, 0, K, 0 } },
    { "7.1", 12, 8, { ID_SCE, ID_CPE, ID_CPE, ID_CPE, ID_LFE, 0xff },
      { K, 1, 0, K, 0, K, 0, 0 }, { K, 0, 1, 0, K, 0, K, 0 } },
    { "5.1.2", 14, 8, { ID_SCE, ID_CPE, ID_CPE, ID_LFE, ID_CPE, 0xff },
      { K, 1, 0, K, 0, 0, K, 0 }, { K, 0, 1, 0, K, 0, 0, K } },
};

static faad_library_info lib = { .struct_size = sizeof(lib) };
static uint32_t frame_len = N;      /* or 960, as in digital radio */

/* If set, all channels change windows together, else at different times. The
 * decoder mixes spectra in the first case only. */
static bool same_windows;

/* If set, the streams are HE-AAC, with SBR at twice the rate. */
static bool sbr;
static uint32_t out_len(void) { return frame_len << sbr; }

/* One channel's block: two pulses over zeros, at a place of its own. */
static void put_ics(bitwriter *w, uint32_t frame, uint32_t ch, uint32_t gain)
{
    uint32_t seq = same_windows ? frame % 4 : ch % 3 == 1 ? (frame + ch) % 4 : 0;
    put(w, gain + ch, 8);             /* global_gain */
    put(w, 0, 1);
    put(w, seq, 2);
    put(w, (frame / 2 + (same_windows ? 0 : ch)) & 1, 1);  /* window shape */
    if (seq == 2) {
        put(w, 0, 4);                 /* eight short windows, silent */
        put(w, 0, 7);
        put(w, 0, 3);                 /* no pulse, TNS or gain control */
        return;
    }
    put(w, 8, 6);                     /* max_sfb: 32 lines */
    put(w, 0, 1);
    put(w, 1, 4);                     /* one section of codebook 1 */
    put(w, 8, 5);
    put(w, 0, 8);                     /* scalefactors that do not change */
    put(w, 1, 1);
    put(w, 1, 2);                     /* two pulses */
    put(w, 0, 6);
    put(w, 1 + ch, 5);
    put(w, 5 + frame % 7, 4);
    put(w, 9 + ch, 5);
    put(w, 3 + ch, 4);
    put(w, 0, 2);                     /* no TNS or gain control */
    put(w, 0, 8);                     /* eight quads of zeros */
}

/* One envelope of six bands, two noise bands and a sinusoid for each channel. */
static void put_sbr(bitwriter *w, uint32_t ch, uint32_t nch)
{
    enum { BYTES = 24 };
    put(w, ID_FIL, 3);
    put(w, 15, 4);
    put(w, BYTES - 14, 8);
    uint32_t end = w->bits + 8 * BYTES;
    put(w, 13, 4);                    /* EXT_SBR_DATA */
    put(w, 1, 1);                     /* header */
    put(w, 1, 1);
    put(w, 10, 4);                    /* bands 16 to 34, at 96 kHz */
    put(w, 8, 4);
    put(w, 0, 3 + 2 + 2);
    put(w, 0, nch);                   /* no reserved bits; a pair is not coupled */
    for (uint32_t i = 0; i < nch; i++) put(w, 0, 2 + 2 + 1); /* fixed grid, low resolution */
    put(w, 0, nch * 2);               /* deltas in frequency */
    put(w, 0, nch * 4);               /* no inverse filtering */
    for (uint32_t i = 0; i < nch; i++) {
        put(w, 20 + ch + i, 7);
        put(w, 0, 5 * 2);
    }
    for (uint32_t i = 0; i < nch; i++) {
        put(w, 30, 5);                /* next to none: its phase depends on the past */
        put(w, 0, 1);
    }
    for (uint32_t i = 0; i < nch; i++) {
        put(w, 1, 1);
        put(w, 1u << ((ch + i) % 12), 12);
    }
    while (w->bits < end) put(w, 0, 1);
}

static void put_elements(bitwriter *w, const layout *l, uint32_t frame, uint32_t gain)
{
    uint32_t tag[8] = { 0 }, ch = 0;
    for (const uint8_t *e = l->elements; *e != 0xff; e++) {
        put(w, *e, 3);
        put(w, tag[*e]++, 4);
        if (*e == ID_CPE) {
            put(w, 0, 1);             /* no common window */
            put_ics(w, frame, ch++, gain);
        }
        put_ics(w, frame, ch++, gain);
        uint32_t nch = *e == ID_CPE ? 2 : 1;
        if (sbr && *e != ID_LFE) put_sbr(w, ch - nch, nch);
    }
}

/* A cut of 24 steps for all bands and channels, placed after the audio. */
static void put_drc(bitwriter *w)
{
    put(w, ID_FIL, 3);
    put(w, 2, 4);
    put(w, 11, 4);                    /* EXT_DYNAMIC_RANGE */
    put(w, 0, 4);                     /* no tag, exclusions, bands or reference level */
    put(w, 1, 1);                     /* cut */
    put(w, 24, 7);
}

static void put_pce_5_1(bitwriter *w)
{
    put(w, ID_PCE, 3);
    put(w, 0, 4);
    put(w, 1, 2);                     /* profile: LC */
    put(w, 3, 4);                     /* 48 kHz */
    put(w, 2, 4);                     /* front: a centre and a pair */
    put(w, 0, 4);
    put(w, 1, 4);                     /* back: a pair */
    put(w, 1, 2);
    put(w, 0, 3 + 4 + 3);             /* no data, coupling or mixdown */
    put(w, 0x00, 5);
    put(w, 0x10, 5);
    put(w, 0x11, 5);
    put(w, 0, 4);
    while (w->bits % 8) put(w, 0, 1);
    put(w, 0, 8);
}

static faad_decoder *open_config(uint32_t config, const faad_config *cfg, faad_status *st)
{
    bitwriter w = { .bits = 0 };
    put(&w, sbr ? 5 : 2, 5);          /* HE-AAC or LC */
    put(&w, 3, 4);                    /* 48 kHz */
    put(&w, config, 4);
    if (sbr) {
        put(&w, 0, 4);                /* 96 kHz */
        put(&w, 2, 5);
    }
    put(&w, frame_len == 960, 1);
    put(&w, 0, 7);
    faad_decoder *dec = NULL;
    *st = faad_decoder_open(cfg, w.data, (w.bits + 7) / 8, &dec);
    return dec;
}

static faad_config float_config(enum faad_stream_format format, enum faad_downmix_mode mode)
{
    faad_config cfg;
    FT_REQUIRE(faad_config_init(&cfg, sizeof(cfg)) == FAAD_OK);
    cfg.stream_format = format;
    cfg.output_format = FAAD_OUTPUT_FLOAT;
    cfg.downmix_mode = mode;
    return cfg;
}

static uint32_t decode(faad_decoder *dec, const bitwriter *w, uint32_t bytes, float *pcm, uint32_t *flags)
{
    static float room[2 * N * 8];
    uint32_t used = 0, written = 0;
    FT_REQUIRE(faad_decode_frame(dec, w->data, bytes, &used, room, sizeof(room), &written, flags) == FAAD_OK);
    memcpy(pcm, room, written);
    return written / sizeof(float);
}

static float channels_pcm[8][FRAMES][2 * N];

/* Each channel of the layouts, as a mono stream. */
static void decode_channels(void)
{
    static float pcm[2 * N * 8];
    faad_config cfg = float_config(FAAD_STREAM_RAW, FAAD_DOWNMIX_NONE);
    for (uint32_t ch = 0; ch < 8; ch++) {
        faad_status st;
        faad_decoder *dec = open_config(1, &cfg, &st);
        FT_REQUIRE(dec);
        for (uint32_t f = 0; f < FRAMES; f++) {
            bitwriter w = { .bits = 0 };
            uint32_t flags = 0;
            put(&w, ID_SCE, 3);
            put(&w, 0, 4);
            put_ics(&w, f, ch, GAIN);
            if (sbr) put_sbr(&w, ch, 1);
            put(&w, ID_END, 3);
            FT_REQUIRE(decode(dec, &w, (w.bits + 7) / 8 + 8, pcm, &flags) == out_len());
            FT_REQUIRE(!(flags & FAAD_FRAME_CONCEALED));
            memcpy(channels_pcm[ch][f], pcm, sizeof(channels_pcm[ch][f]));
        }
        faad_decoder_close(&dec);
    }
}

static float wanted(const layout *l, enum faad_downmix_mode mode, uint32_t out, uint32_t frame, uint32_t i)
{
    float left = 0, right = 0, scale = 0;
    for (uint32_t c = 0; c < l->channels; c++) {
        left += l->left[c] * channels_pcm[c][frame][i];
        right += l->right[c] * channels_pcm[c][frame][i];
        scale += l->left[c];
    }
    return (mode == FAAD_DOWNMIX_MONO ? 0.5f * (left + right) : out ? right : left) / scale;
}

static void check_pcm(const char *name, const layout *l, enum faad_downmix_mode mode, uint32_t frame,
                      const float *pcm, float gain)
{
    uint32_t outs = mode == FAAD_DOWNMIX_MONO ? 1 : 2;
    float error = 0, peak = 0;
    for (uint32_t i = 0; i < out_len() * outs; i++) {
        float want = gain * wanted(l, mode, i % outs, frame, i / outs);
        error = fmaxf(error, fabsf(pcm[i] - want));
        peak = fmaxf(peak, fabsf(want));
    }
    if (error > 1e-6f || peak < 1e-3f)
        fprintf(stderr, "%s %s, frame %u: error %g, peak %g\n", l->name, name, frame, error, peak);
    FT_CHECK(error <= 1e-6f);
    FT_CHECK(peak >= 1e-3f);          /* the comparison means something */
}

typedef enum { PLAIN, DRC, DAMAGED, TOO_LOUD } kind;

static void check_layout(const layout *l, enum faad_downmix_mode mode, kind what)
{
    static const char *const names[] = { "plain", "DRC", "damaged", "too loud" };
    static float pcm[2 * N * 8];
    uint32_t outs = mode == FAAD_DOWNMIX_MONO ? 1 : 2;
    faad_config cfg = float_config(FAAD_STREAM_RAW, mode);
    cfg.drc_cut = what == DRC ? 127 : 0;
    faad_status st;
    faad_decoder *dec = open_config(l->config, &cfg, &st);
    if (outs > lib.max_channels) {
        FT_CHECK_INT(st, FAAD_ERR_UNSUPPORTED);
        return;
    }
    FT_REQUIRE(dec);
    faad_stream_info info = { .struct_size = sizeof(info) };
    FT_REQUIRE(faad_decoder_get_info(dec, &info) == FAAD_OK);
    FT_CHECK_INT(info.channels, outs);
    FT_CHECK_INT(info.channel_mask, (int)mode);
    FT_CHECK_INT(info.sample_rate, 48000 << sbr);
    /* The second round checks that a flush leaves nothing behind. */
    for (uint32_t f = 0; f < 2 * FRAMES; f++) {
        uint32_t frame = f % FRAMES, flags = 0;
        bitwriter w = { .bits = 0 };
        if (f == FRAMES) FT_REQUIRE(faad_decoder_flush(dec) == FAAD_OK);
        /* What a damaged frame held before the damage would be far too loud. */
        bool damaged = what == DAMAGED || what == TOO_LOUD, bad = damaged && frame == BAD_FRAME;
        put_elements(&w, l, frame, !bad ? GAIN : what == DAMAGED ? HUGE_GAIN : 255 - 8);
        if (what == DRC) put_drc(&w);
        /* A complete frame can hold lines on which SBR would overflow. */
        bool cut = bad && what == DAMAGED;
        if (!cut) put(&w, ID_END, 3);
        FT_REQUIRE(decode(dec, &w, cut ? w.bits / 16 : (w.bits + 7) / 8 + 8, pcm, &flags) == out_len() * outs);
        FT_CHECK_INT(!!(flags & FAAD_FRAME_CONCEALED), bad);
        if (what == DRC) FT_CHECK(flags & FAAD_FRAME_DRC);
        /* The overlap after a damaged frame is not the original's, nor are the
         * noise and the sinusoids of SBR. Its gain moves over the first frame. */
        if (damaged ? frame < BAD_FRAME || (!sbr && frame > BAD_FRAME + 1) : !sbr || what != DRC || frame > 1)
            check_pcm(names[what], l, mode, frame, pcm, what == DRC ? 0.5f : 1.0f);
        else
            for (uint32_t i = 0; i < out_len() * outs; i++) FT_REQUIRE(fabsf(pcm[i]) < 1.0f);
    }
    faad_decoder_close(&dec);
}

/* A mono stream turns into 5.1 and back. The 5.1 has a channel configuration,
 * or a PCE that the decoder first sees inside the frame. If the first frame
 * after it is damaged, there is nothing of the new stream to repeat. */
static void check_switch(bool pce, bool damage)
{
    static const layout mono = { "mono", 1, 1, { ID_SCE, 0xff }, { 1 }, { 1 } };
    const layout *l = &layouts[1];
    static float pcm[2 * N * 8];
    faad_config cfg = float_config(FAAD_STREAM_ADTS, FAAD_DOWNMIX_MONO);
    faad_decoder *dec = NULL;
    FT_REQUIRE(faad_decoder_open(&cfg, NULL, 0, &dec) == FAAD_OK);
    for (uint32_t f = 0; f < FRAMES; f++) {
        const layout *now = f / 4 == 1 ? l : &mono;
        bitwriter w = { .bits = 0 };
        uint32_t flags = 0;
        bool bad = damage && f == 8;
        put_adts_begin(&w, now == &mono ? 1 : pce ? 0 : l->config);
        if (now == l && pce) put_pce_5_1(&w);
        put_elements(&w, now, f, GAIN);
        put(&w, bad ? ID_SCE : ID_END, 3);
        FT_REQUIRE(decode(dec, &w, put_adts_end(&w), pcm, &flags) == out_len());
        FT_CHECK_INT(!!(flags & FAAD_FRAME_CONCEALED), bad);
        for (uint32_t i = 0; bad && !sbr && l->channels > lib.max_channels && i < out_len(); i++) FT_REQUIRE(pcm[i] == 0.0f);
        /* The filters of SBR remember the stream before for longer. */
        if (sbr ? !damage && f % 4 == 3 : f % 4 > (damage ? 1u : 0u))
            check_pcm(pce ? "PCE switch" : "switch", now, FAAD_DOWNMIX_MONO, f, pcm, 1.0f);
    }
    faad_decoder_close(&dec);
}

/* A channel too few or too many makes a damaged frame of a stream that has to
 * be mixed as it is decoded. */
static void check_count(uint32_t elements)
{
    static const layout wrong[] = {
        { "short 5.1", 6, 5, { ID_SCE, ID_CPE, ID_CPE, 0xff }, { 0 }, { 0 } },
        { "long 5.1", 6, 7, { ID_SCE, ID_CPE, ID_CPE, ID_LFE, ID_SCE, 0xff }, { 0 }, { 0 } },
    };
    static float pcm[2 * N * 8];
    faad_config cfg = float_config(FAAD_STREAM_ADTS, FAAD_DOWNMIX_MONO);
    faad_decoder *dec = NULL;
    FT_REQUIRE(faad_decoder_open(&cfg, NULL, 0, &dec) == FAAD_OK);
    for (uint32_t f = 0; f < 4; f++) {
        bitwriter w = { .bits = 0 };
        uint32_t flags = 0;
        put_adts_begin(&w, 6);
        put_elements(&w, f == 2 ? &wrong[elements] : &layouts[1], f, GAIN);
        put(&w, ID_END, 3);
        FT_REQUIRE(decode(dec, &w, put_adts_end(&w), pcm, &flags) == out_len());
        if (lib.max_channels < 6) FT_CHECK_INT(!!(flags & FAAD_FRAME_CONCEALED), f == 2);
    }
    faad_decoder_close(&dec);
}

static void put_pce_mono(bitwriter *w)
{
    put(w, ID_PCE, 3);
    put(w, 0, 4);
    put(w, 1, 2);                     /* profile: LC */
    put(w, 3, 4);                     /* 48 kHz */
    put(w, 1, 4);                     /* front: a centre */
    put(w, 0, 4 + 4 + 2 + 3 + 4 + 3);
    put(w, 0, 5);
    while (w->bits % 8) put(w, 0, 1);
    put(w, 0, 8);
}

/* The frame after a 5.1 one is damaged and either names no layout, which means
 * that of the frame before, or changes it. The sanitizers watch the buffers. */
static void check_carried_count(bool pce)
{
    static float pcm[2 * N * 8];
    faad_config cfg = float_config(FAAD_STREAM_ADTS, FAAD_DOWNMIX_MONO);
    faad_decoder *dec = NULL;
    FT_REQUIRE(faad_decoder_open(&cfg, NULL, 0, &dec) == FAAD_OK);
    for (uint32_t f = 0; f < 3; f++) {
        bitwriter w = { .bits = 0 };
        uint32_t flags = 0;
        put_adts_begin(&w, f == 0 && !pce ? 6 : 0);
        if (f == 0) {
            if (pce) put_pce_5_1(&w);
            put_elements(&w, &layouts[1], f, GAIN);
            put(&w, ID_END, 3);
        } else {
            if (pce) put_pce_mono(&w);
            put(&w, ID_SCE, 3);
        }
        FT_REQUIRE(decode(dec, &w, put_adts_end(&w), pcm, &flags) == out_len());
        FT_CHECK_INT(!!(flags & FAAD_FRAME_CONCEALED), f > 0);
    }
    faad_decoder_close(&dec);
}

/* A second PCE takes channels away behind an element of the first layout: the
 * back pair, which the new one does not have, or the centre, which it has. The
 * frame is damaged, and the next one plays. The sanitizers watch the buffers. */
static void check_late_pce(bool pair)
{
    static float pcm[2 * N * 8];
    faad_config cfg = float_config(FAAD_STREAM_ADTS, FAAD_DOWNMIX_MONO);
    faad_decoder *dec = NULL;
    FT_REQUIRE(faad_decoder_open(&cfg, NULL, 0, &dec) == FAAD_OK);
    for (uint32_t f = 0; f < 2; f++) {
        bitwriter w = { .bits = 0 };
        uint32_t flags = 0;
        put_adts_begin(&w, 0);
        put_pce_5_1(&w);
        if (f == 0) {
            if (pair) {
                put(&w, ID_CPE, 3);
                put(&w, 1, 4);
                put(&w, 0, 1);
                put_ics(&w, f, 3, GAIN);
                put_ics(&w, f, 4, GAIN);
                put_pce_mono(&w);
            }
            put(&w, ID_SCE, 3);
            put(&w, 0, 4);
            put_ics(&w, f, 0, GAIN);
            if (!pair) put_pce_mono(&w);
            if (sbr) put_sbr(&w, 0, 1);
        } else {
            put_elements(&w, &layouts[1], f, GAIN);
        }
        put(&w, ID_END, 3);
        FT_REQUIRE(decode(dec, &w, put_adts_end(&w), pcm, &flags) == out_len());
        if (lib.max_channels < 6) FT_CHECK_INT(!!(flags & FAAD_FRAME_CONCEALED), f == 0);
    }
    faad_decoder_close(&dec);
}

static void check_layouts(void)
{
    decode_channels();
    for (uint32_t i = 0; i < sizeof(layouts) / sizeof(layouts[0]); i++) {
        const layout *l = &layouts[i];
        faad_config cfg = float_config(FAAD_STREAM_RAW, FAAD_DOWNMIX_NONE);
        faad_status st;
        faad_decoder *dec = open_config(l->config, &cfg, &st);
        FT_CHECK_INT(st, l->channels > lib.max_channels ? FAAD_ERR_UNSUPPORTED : FAAD_OK);
        faad_decoder_close(&dec);
        if (!(lib.flags & FAAD_LIB_DOWNMIX)) {
            cfg.downmix_mode = FAAD_DOWNMIX_MONO;
            FT_CHECK(!open_config(l->config, &cfg, &st));
            FT_CHECK_INT(st, FAAD_ERR_UNSUPPORTED);
            continue;
        }
        for (int mode = 0; mode < 2; mode++) {
            enum faad_downmix_mode target = mode ? FAAD_DOWNMIX_STEREO : FAAD_DOWNMIX_MONO;
            check_layout(l, target, PLAIN);
            check_layout(l, target, DAMAGED);
            if (sbr) check_layout(l, target, TOO_LOUD);
            if (lib.flags & FAAD_LIB_DRC) check_layout(l, target, DRC);
        }
    }
}

int main(void)
{
    FT_REQUIRE(faad_get_library_info(&lib) == FAAD_OK);
    for (int i = 0; i < (lib.flags & FAAD_LIB_SBR ? 3 : 2); i++) {
        same_windows = i & 1;
        sbr = i == 2;
        if (lib.flags & FAAD_LIB_DAB) {
            frame_len = 960;
            check_layouts();
            frame_len = N;
        }
        check_layouts();
    }
    if (!(lib.flags & FAAD_LIB_DOWNMIX)) return ft_done();
    same_windows = false;
    for (int i = 0; i < (lib.flags & FAAD_LIB_SBR ? 2 : 1); i++) {
        sbr = i;
        decode_channels();
        for (int k = 0; k < 4; k++) check_switch(k & 1, k & 2);
        check_carried_count(false);
        check_carried_count(true);
        check_late_pce(false);
        check_late_pce(true);
        check_count(0);
        check_count(1);
    }
    return ft_done();
}
