/* SPDX-License-Identifier: LGPL-2.1-or-later
 * Dump the pinned decoder's initialized tables as exact C constants.
 * Compile on a host with tools/faad3/generator_config.h force-included. */
#include <stdio.h>
#include <float.h>
#include <fenv.h>
#include <string.h>
#include "runtime_tables.h"

static void float_array(const char *name, const char *dims, const float *values, size_t count)
{
    printf("static const float %s%s = {\n", name, dims);
    for (size_t i = 0; i < count; ++i) {
        printf("%s%af,%s", i % 4 ? " " : "    ", (double)values[i],
               i % 4 == 3 || i + 1 == count ? "\n" : "");
    }
    puts("};");
}

static void floats(const char *name, const float *values, size_t count)
{
    char dims[32];
    snprintf(dims, sizeof(dims), "[%zu]", count);
    float_array(name, dims, values, count);
}
#define FLOATS(name) floats(#name, name, sizeof(name) / sizeof(name[0]))
static const float *array_values(const float *values, const size_t *shape, int rank)
{
    putchar('{');
    for (size_t j = 0; j < shape[0]; ++j) {
        if (rank == 1) printf("%af, ", (double)*values++);
        else { values = array_values(values, shape + 1, rank - 1); puts(","); }
    }
    putchar('}');
    return values;
}

static void array(const char *name, const char *dims, const float *values)
{
    size_t shape[4];
    int rank = 0;
    for (const char *p = dims; *p; ++p)
        if (*p == '[') shape[rank++] = (size_t)strtoul(p + 1, NULL, 10);
    printf("static const float %s%s = ", name, dims);
    array_values(values, shape, rank);
    puts(";");
}
#define ARRAY(name, dims) array(#name, dims, (const float *)name)

static void band_map(const char *name, const PSBandMap *values, size_t count)
{
    printf("static const PSBandMap %s[%zu] = {\n", name, count);
    for (size_t j = 0; j < count; ++j)
        printf("    {%u, %u},\n", values[j].first, values[j].count);
    puts("};");
}

_Static_assert(FLT_RADIX == 2 && FLT_MANT_DIG == 24 && DBL_MANT_DIG == 53,
               "Reference generation requires IEEE-754 binary32/binary64");

int main(int argc, char **argv)
{
    if (argc != 2 || fegetround() != FE_TONEAREST) return 1;
    puts("/* SPDX-License-Identifier: LGPL-2.1-or-later\n"
         " * Generated from FAAD3 3.1.2 by tools/faad3/generate_tables.c.\n"
         " * Regenerate with tools/faad3/regenerate_tables.py. */");
    if (!strcmp(argv[1], "dequant")) {
        init_dequant_tables();
        FLOATS(pow_4_3_lut);
        FLOATS(sf_scale_lut);
    } else if (!strcmp(argv[1], "huffman")) {
        init_huffman_luts();
        puts("static const HuffEntry huff_lut[12][1 << HUFF_LUT_BITS] = {");
        for (size_t book = 0; book < 12; ++book) {
            puts("    {");
            for (size_t i = 0; i < (1u << HUFF_LUT_BITS); ++i)
                printf("%s%u,%s", i % 12 ? " " : "        ", huff_lut[book][i],
                       i % 12 == 11 || i + 1 == (1u << HUFF_LUT_BITS) ? "\n" : "");
            puts("    },");
        }
        puts("};\nstatic const HuffEntry huff_sub[HUFF_SUB_ENTRIES] = {");
        for (size_t i = 0; i < HUFF_SUB_ENTRIES; ++i)
            printf("%s%u,%s", i % 12 ? " " : "    ", huff_sub[i],
                   i % 12 == 11 || i + 1 == HUFF_SUB_ENTRIES ? "\n" : "");
        puts("};\nstatic const struct { uint16_t start; uint8_t depth; } huff_subtree[HUFF_SUBTREES] = {");
        for (size_t i = 0; i < HUFF_SUBTREES; ++i)
            printf("    {%u, %u},\n", huff_subtree[i].start, huff_subtree[i].depth);
        puts("};");
    } else if (!strcmp(argv[1], "stereo")) {
        init_is_tables();
        FLOATS(is_scale_lut);
    } else if (!strcmp(argv[1], "imdct")) {
        init_windows();
        FLOATS(kbd_window_2048);
        FLOATS(sine_window_2048);
        FLOATS(kbd_window_256);
        FLOATS(sine_window_256);
        FLOATS(dct4_cos_1024);
        FLOATS(dct4_sin_1024);
        FLOATS(dct4_cos_128);
        FLOATS(dct4_sin_128);
        puts("#ifndef FAAD_DISABLE_DAB");
        FLOATS(kbd_window_1920);
        FLOATS(sine_window_1920);
        FLOATS(kbd_window_240);
        FLOATS(sine_window_240);
        FLOATS(dct4_cos_960);
        FLOATS(dct4_sin_960);
        FLOATS(dct4_cos_120);
        FLOATS(dct4_sin_120);
        puts("#endif");
    } else if (!strcmp(argv[1], "fft")) {
        fft_init();
        puts("static const fftfloat twiddles[6 * (TW_5 + TW_SHORT + TW_LONG)] = {\n#ifndef FAAD_DISABLE_DAB");
        for (size_t j = 0; j < sizeof(twiddles) / sizeof(twiddles[0]); ++j) {
            if (j == 6 * TW_5) puts("#endif");
            printf("%s%af,%s", j % 4 ? " " : "    ", (double)twiddles[j],
                   j % 4 == 3 ? "\n" : "");
        }
        puts("};");
    } else if (!strcmp(argv[1], "sbr")) {
        init_qmf_twiddles();
        FLOATS(ana_pre_c); FLOATS(ana_pre_s);
        FLOATS(ana_post_c); FLOATS(ana_post_s);
        FLOATS(syn_rot_c); FLOATS(syn_rot_s);
        FLOATS(syn_a_c); FLOATS(syn_a_s);
        FLOATS(syn_b_c); FLOATS(syn_b_s);
        FLOATS(qmf_win);
    } else if (!strcmp(argv[1], "ps")) {
        init_ps_tables();
        ARRAY(ps_split8_g0, "[8][7][2]");
        ARRAY(ps_split12_g0, "[12][7][2]");
        ARRAY(ps_split8_g1, "[8][7][2]");
        ARRAY(ps_split4_g2, "[4][7][2]");
        ARRAY(ps_phi_fract, "[2][50][2]");
        ARRAY(ps_q_fract, "[2][50][3][2]");
        ARRAY(ps_HA, "[46][8][4]");
        ARRAY(ps_HB, "[46][8][4]");
        band_map("ps_map_34_20", ps_map_34_20, 20);
        band_map("ps_map_20_34", ps_map_20_34, 34);
    } else {
        return 1;
    }
    return ferror(stdout) ? 1 : 0;
}
