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

#ifndef K_WEIGHTING_H
#define K_WEIGHTING_H

#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* The K-weighting of ITU-R BS.1770-4 at any sample rate: a high shelf, then a
 * high-pass at 38 Hz. State variable filters keep their accuracy in float,
 * where biquads lose it so far below the sample rate. */
typedef struct {
    float keep, cross, rise;    /* how the input and the states make the next states */
    float in, state;            /* and the output */
} KWeightingStage;

typedef struct {
    KWeightingStage shelf, highpass;
} KWeighting;

typedef struct {
    float s1, s2, h1, h2;
} KWeightingState;

/* Returns the scale of the outputs. */
static inline float k_weighting_stage(KWeightingStage *f, float g, float damping)
{
    float a = 1.0f / (1.0f + g * (g + damping));
    f->keep = 2.0f * a - 1.0f;
    f->cross = 2.0f * g * a;
    f->rise = g * f->cross;
    return a;
}

static inline void k_weighting_design(float rate, KWeighting *k)
{
    const float pi = (float)M_PI;
    /* The gain of the shelf above and at its corner, and what the high-pass
     * passes in the table of the standard */
    const float high = 1.5848647f, corner = 1.2589141f, pass = 1.0049949f;

    float g = tanf(pi * 1681.97445f / rate), damping = 1.0f / 0.70717524f;
    float a = k_weighting_stage(&k->shelf, g, damping);
    k->shelf.in = a * (high + g * (damping * corner + g));
    k->shelf.state = a * (damping * (corner - high) + g * (1.0f - high));

    g = tanf(pi * 38.1354709f / rate);
    damping = 1.0f / 0.50032704f;
    a = k_weighting_stage(&k->highpass, g, damping);
    k->highpass.in = pass * a;
    k->highpass.state = -pass * a * (damping + g);
}

static inline float k_weighting_filter(const KWeighting *k, KWeightingState *s, float x)
{
    const KWeightingStage *f = &k->shelf;
    float in = x - s->s2, s1 = s->s1, next = f->cross * s1 + f->rise * x;
    x = s->s2 + f->in * in + f->state * s1;
    s->s1 = f->keep * s1 + f->cross * in;
    /* Not from in, which would hold up the next sample. */
    s->s2 += next - f->rise * s->s2;

    f = &k->highpass;
    in = x - s->h2;
    s1 = s->h1;
    next = f->cross * s1 + f->rise * x;
    s->h1 = f->keep * s1 + f->cross * in;
    s->h2 += next - f->rise * s->h2;
    return f->in * in + f->state * s1;
}

#endif
