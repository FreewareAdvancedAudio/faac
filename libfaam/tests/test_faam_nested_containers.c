/*
 * FAAM - Freeware Advanced Audio Muxer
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
 * The in-place editors walk moov's container boxes to shift chunk offsets. A crafted file that
 * nests containers without end must be refused, not recurse until the stack is gone; a nest as
 * deep as real files go must still be edited. The inputs are built here, so no fixtures are needed.
 */

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "faam.h"
#include "mem_io.h"
#include "../../tests/faam_test_helpers.h"

#define CHECK(c) do { if (!(c)) { \
    fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)

static void put_zeros(mem_file *f, size_t n)
{
    static const uint8_t zeros[128];
    CHECK(n <= sizeof(zeros));
    mem_put(f, zeros, n);
}

/* A trak holding a chain of `depth` nested mdia boxes stands in for the container tree. With
 * moov before mdat, growing moov has to shift chunk offsets. */
static void build(mem_file *f, unsigned depth, bool mdat_first, bool fragmented)
{
    memset(f, 0, sizeof(*f));
    size_t ftyp = mem_box_begin(f, "ftyp");
    mem_put(f, "M4A ", 4); mem_put32(f, 0); mem_put(f, "M4A isom", 8);
    mem_box_end(f, ftyp);
    if (mdat_first) {
        size_t mdat = mem_box_begin(f, "mdat");
        put_zeros(f, 64);
        mem_box_end(f, mdat);
    }
    size_t moov = mem_box_begin(f, "moov");
    size_t mvhd = mem_box_begin(f, "mvhd");
    mem_put32(f, 0); put_zeros(f, 8); mem_put32(f, 1000); mem_put32(f, 60000); put_zeros(f, 80);
    mem_box_end(f, mvhd);
    size_t trak = mem_box_begin(f, "trak");
    size_t tkhd = mem_box_begin(f, "tkhd");
    mem_put32(f, 0); put_zeros(f, 8); mem_put32(f, 1); put_zeros(f, 72);
    mem_box_end(f, tkhd);
    size_t nest[64];
    CHECK(depth <= 64);
    for (unsigned i = 0; i < depth; i++) nest[i] = mem_box_begin(f, "mdia");
    for (unsigned i = depth; i-- > 0;) mem_box_end(f, nest[i]);
    mem_box_end(f, trak);
    if (fragmented) mem_box_end(f, mem_box_begin(f, "mvex"));
    mem_box_end(f, moov);
    if (!mdat_first) {
        size_t mdat = mem_box_begin(f, "mdat");
        put_zeros(f, 64);
        mem_box_end(f, mdat);
    }
}

/* A refused edit must leave the file as it was. */
static faam_status edit(unsigned depth, bool chapters, bool mdat_first, bool fragmented)
{
    mem_file f;
    build(&f, depth, mdat_first, fragmented);
    uint8_t *before = (uint8_t *)malloc(f.len);
    size_t len = f.len;
    memcpy(before, f.buf, len);
    faam_io io = mem_file_io(&f);
    f.pos = 0;
    faam_status st;
    if (chapters) {
        faam_chapter ch[2] = { { .struct_size = sizeof(ch[0]), .start_ms = 0, .title = "One" },
                               { .struct_size = sizeof(ch[0]), .start_ms = 100, .title = "Two" } };
        st = faam_update_chapters_stream(&io, ch, 2, 0);
    } else {
        st = test_set_tags(&io, "A title long enough to make moov grow", "Artist", 0);
    }
    if (st != FAAM_OK) CHECK(f.len == len && !memcmp(f.buf, before, len));
    free(before);
    free(f.buf);
    return st;
}

int main(void)
{
    for (int c = 0; c <= TEST_HAVE_CHAPTERS; c++) for (int m = 0; m < 2; m++) {
        /* In real files stco sits four levels below trak. */
        CHECK(edit(0, c, m, 0) == FAAM_OK);
        CHECK(edit(4, c, m, 0) == FAAM_OK);
        CHECK(edit(7, c, m, 0) == FAAM_OK);
        /* A nest past the cap, down to one that would exhaust any stack, is refused. A tag edit
         * of a file with mdat first moves no chunk offsets and never walks the tree; chapters
         * always append behind moov, so they walk it in either layout. */
        faam_status deep = (c || !m) ? FAAM_ERR_BAD_CONTAINER : FAAM_OK;
        CHECK(edit(8, c, m, 0) == deep);
        CHECK(edit(64, c, m, 0) == deep);
    }
    /* A fragmented file takes its chapters as a chpl only: nothing is appended behind moov, so
     * no chunk table needs walking even when mdat comes first. A build without muxer-fragmented
     * has no such path and walks it like any other file. */
    faam_library_info info = { .struct_size = sizeof(info) };
    CHECK(faam_get_library_info(&info) == FAAM_OK);
    if (TEST_HAVE_CHAPTERS && (info.flags & FAAM_LIB_FRAGMENTED)) {
        CHECK(edit(8, 1, 1, 1) == FAAM_OK);
    }
    return 0;
}
