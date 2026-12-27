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

/* Every table of the constant-data build must equal the one libfaad computes
 * at the first open, whichever of the two this build uses. */
#undef FAAC_CONST_TABLES
#include "faad_table_list.h"

/* The builder skips a subtree number, so compare what an entry leads to. */
static int compare_huffman(const ConstTables *constant)
{
    int failed = 0;
    for (int book = 0; book < 12; book++) {
        for (int i = 0; i < 1 << HUFF_LUT_BITS; i++) {
            HuffEntry a = huff_lut[book][i], b = constant->huff_lut[book][i];
            bool same = a == b;
            if (!(a & 15) && !(b & 15)) {
                const HuffSubtree *s = &huff_subtree[a >> 4], *t = &constant->huff_subtree[b >> 4];
                same = s->start == t->start && s->depth == t->depth;
            }
            if (!same) {
                fprintf(stderr, "huff_lut[%d][%d] differs\n", book, i);
                failed = 1;
            }
        }
    }
    return failed;
}

int main(void)
{
    ConstTables constant = const_tables();
    build_tables();
    int failed = compare_tables(table_list, constant.tables);
    return compare_huffman(&constant) || failed;
}
