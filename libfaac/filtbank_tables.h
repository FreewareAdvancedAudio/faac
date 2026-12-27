/*
 * FAAC - Freeware Advanced Audio Coder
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

#ifndef FILTBANK_TABLES_H
#define FILTBANK_TABLES_H

#include <math.h>
#include <stdbool.h>

#include "coder.h"
#include "const_tables.h"
#include "fft.h"
#include "util.h"

/* Sine windows, ISO/IEC 13818-7 4.6.4, and the MDCT pre/post-twiddles
 * cos/sin(freq*(i+1/8)) for AAC and DRM block sizes, short slice first. Built once
 * per process in double, rounded to float when stored, and shared read-only
 * by every handle. Unlike a recurrence, a twiddle table lets the MDCT loops
 * vectorize. The two long slopes sit in one array indexed by ics_info
 * window_shape, so picking a window is address arithmetic, not a pointer select
 * the compiler would unswitch the windowing loops on. */
#ifdef FAAC_CONST_TABLES

#include "kbd_long.h"

#define DRM_SINE(i) (float)CT_SIN(CT_PI * ((i) + 0.5) / 1920)
#define DRM_COS_MDCT(i) (fftfloat)CT_COSQ(((i) + 0.125) / 480)
#define DRM_SIN_MDCT(i) (fftfloat)CT_SINQ(((i) + 0.125) / 480)
#define SINE_LONG(i) (float)CT_SIN(CT_PI * ((i) + 0.5) / (2 * BLOCK_LEN_LONG))
#define SINE_SHORT(i) (float)CT_SIN(CT_PI * ((i) + 0.5) / (2 * BLOCK_LEN_SHORT))
#define MDCT_COS_SHORT(i) (fftfloat)CT_COSQ(((i) + 0.125) / (1 << FFT_LOGM_SHORT))
#define MDCT_SIN_SHORT(i) (fftfloat)CT_SINQ(((i) + 0.125) / (1 << FFT_LOGM_SHORT))
#define MDCT_COS_LONG(i) (fftfloat)CT_COSQ(((i) + 0.125) / (1 << FFT_LOGM_LONG))
#define MDCT_SIN_LONG(i) (fftfloat)CT_SINQ(((i) + 0.125) / (1 << FFT_LOGM_LONG))

static const float window_long[2][BLOCK_LEN_LONG] = {
    [SINE_WINDOW] = { CT_REP1024(SINE_LONG, 0) },
    [KBD_WINDOW] = { KBD_LONG_WINDOW }
};
static const float drm_window[960] = {
    CT_REP512(DRM_SINE, 0), CT_REP256(DRM_SINE, 512), CT_REP128(DRM_SINE, 768), CT_REP64(DRM_SINE, 896)
};
static const float sin_window_short[BLOCK_LEN_SHORT] = { CT_REP128(SINE_SHORT, 0) };
static const fftfloat mdct_cos[FFT_TBL_LEN + 480] = { CT_REP64(MDCT_COS_SHORT, 0), CT_REP512(MDCT_COS_LONG, 0),
    CT_REP256(DRM_COS_MDCT, 0), CT_REP128(DRM_COS_MDCT, 256), CT_REP64(DRM_COS_MDCT, 384), CT_REP32(DRM_COS_MDCT, 448) };
static const fftfloat mdct_sin[FFT_TBL_LEN + 480] = { CT_REP64(MDCT_SIN_SHORT, 0), CT_REP512(MDCT_SIN_LONG, 0),
    CT_REP256(DRM_SIN_MDCT, 0), CT_REP128(DRM_SIN_MDCT, 256), CT_REP64(DRM_SIN_MDCT, 384), CT_REP32(DRM_SIN_MDCT, 448) };

static void build_filtbank_tables(void) {}

#else

static float window_long[2][BLOCK_LEN_LONG];
static float drm_window[960];
static float sin_window_short[BLOCK_LEN_SHORT];
static fftfloat mdct_cos[FFT_TBL_LEN + 480];
static fftfloat mdct_sin[FFT_TBL_LEN + 480];

/* Kaiser-Bessel-derived window, alpha 4, rising half, ISO/IEC 14496-3
 * 4.6.11.3.2: the cumulative Kaiser kernel, normalized, under a square root.
 * The kernel is evaluated once into w[] and accumulated in place; its last
 * point (v = 1) is I0(0) = 1. With v = 2i/n - 1, 1 - v^2 = 4i(n - i)/n^2. */
static void kbd_window(float *w, int n)
{
    const double c = 16.0 * M_PI_DOUBLE * M_PI_DOUBLE / ((double)n * n);
    double sum = 1.0, run = 0.0;
    int i;

    for (i = 0; i < n; i++) {
        double q = c * (i * (n - i));
        double term = 1.0, k = 1.0;
        int m;

        for (m = 1; term > k * 1e-17; m++) {
            term *= q / ((double)m * m);
            k += term;
        }
        w[i] = (float)k;
        sum += k;
    }
    for (i = 0; i < n; i++) {
        run += w[i];
        /* fabs: the quotient is never negative, which tells the compiler sqrt
         * needs no errno path (a libm call inside the loop, with its spills). */
        w[i] = (float)sqrt(fabs(run / sum));
    }
}

static void build_filtbank_tables(void)
{
    /* cos or sin of (i + eighths/8) * pi/2n. One loop for all takes less code
     * than one each. */
    static const struct { float *dst; short n; unsigned char eighths; bool cosine; } waves[] = {
        { window_long[SINE_WINDOW], BLOCK_LEN_LONG, 4, false },
        { drm_window, 960, 4, false },
        { mdct_cos + FFT_TBL_LEN, 480, 1, true },
        { mdct_sin + FFT_TBL_LEN, 480, 1, false },
        { sin_window_short, BLOCK_LEN_SHORT, 4, false },
        { mdct_cos + FFT_TBL_OFFSET(FFT_LOGM_SHORT), 1 << FFT_LOGM_SHORT, 1, true },
        { mdct_sin + FFT_TBL_OFFSET(FFT_LOGM_SHORT), 1 << FFT_LOGM_SHORT, 1, false },
        { mdct_cos + FFT_TBL_OFFSET(FFT_LOGM_LONG), 1 << FFT_LOGM_LONG, 1, true },
        { mdct_sin + FFT_TBL_OFFSET(FFT_LOGM_LONG), 1 << FFT_LOGM_LONG, 1, false }
    };
    int t, i;

    kbd_window(window_long[KBD_WINDOW], BLOCK_LEN_LONG);
    for (t = 0; t < (int)(sizeof(waves) / sizeof(waves[0])); t++)
        for (i = 0; i < waves[t].n; i++)
        {
            double theta = M_PI_DOUBLE / (2 * waves[t].n) * (i + waves[t].eighths / 8.0);
            waves[t].dst[i] = (float)(waves[t].cosine ? cos(theta) : sin(theta));
        }
}

#endif

#endif
