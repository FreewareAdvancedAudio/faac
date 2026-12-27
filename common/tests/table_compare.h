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

#ifndef TABLE_COMPARE_H
#define TABLE_COMPARE_H

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* One lookup table. Each library lists its tables twice, computed at run time
 * and as constant data, and the test compares the two lists. */
typedef struct {
    const char *name;
    const void *data;
    size_t size;
    float floor; /* allowed absolute error, or < 0 when every byte must match */
} TableRef;

#define TABLE_EXACT(t) { #t, t, sizeof(t), -1.0f }
#define TABLE_FLOAT(t) { #t, t, sizeof(t), 0.0f }
/* The zeros of sin and cos come out as tiny values that depend on the libm. */
#define TABLE_TRIG(t) { #t, t, sizeof(t), 1e-12f }

/* Room for libms whose powf() is a few units in the last place off, as on m68k. */
#define TABLE_REL_ERROR 5e-6f

/* A table written out as numbers has no formula to correct, so a mismatch
 * prints the values to paste. */
static inline void print_table(const float *v, size_t count)
{
    for (size_t i = 0; i < count; i++)
        fprintf(stderr, "%#.9gf,%c", v[i], i % 5 == 4 || i + 1 == count ? '\n' : ' ');
}

static inline int compare_tables(const TableRef *built, const TableRef *constant)
{
    int failed = 0;
    for (; built->name && constant->name; built++, constant++) {
        if (strcmp(built->name, constant->name) || built->size != constant->size) {
            fprintf(stderr, "%s and %s do not match\n", built->name, constant->name);
            return 1;
        }
        if (built->floor < 0.0f) {
            if (memcmp(built->data, constant->data, built->size)) {
                fprintf(stderr, "%s differs\n", built->name);
                failed = 1;
            }
            continue;
        }
        const float *a = built->data, *b = constant->data;
        for (size_t i = 0; i < built->size / sizeof(float); i++) {
            if (!(fabsf(a[i] - b[i]) <= TABLE_REL_ERROR * fabsf(a[i]) + built->floor)) {
                fprintf(stderr, "%s[%d]: %.9g built, %.9g constant; built table:\n", built->name, (int)i, a[i], b[i]);
                print_table(a, built->size / sizeof(float));
                failed = 1;
                break;
            }
        }
    }
    return failed || built->name || constant->name;
}

#endif
