/*
 * FAAC - Freeware Advanced Audio Coder
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 */

#include <stdint.h>
#include <string.h>

#include "asc_codec.h"

int main(void)
{
    uint8_t out[16];

    /* A plain LC config fits and is unchanged. */
    AscBuildInfo plain = {0};
    plain.object_type = 2;
    plain.sr_idx = 4;
    plain.channels = 2;
    if (asc_codec_build(&plain, out, sizeof(out)) != 2)
        return 1;

    /* SBR+PS needs more than 2 bytes: documented "0 if out_cap too small",
       never a length larger than the caller's buffer. */
    AscBuildInfo sbr_ps = plain;
    sbr_ps.sbr_present = true;
    sbr_ps.sbr_sr_idx = 1;
    sbr_ps.ps_signaled = true;
    sbr_ps.ps_present = true;
    if (asc_codec_build(&sbr_ps, out, 2) != 0)
        return 2;
    if (asc_codec_build(&sbr_ps, out, sizeof(out)) == 0)
        return 3;

    /* A PCE whose comment alone exceeds the buffer must also fail cleanly.
       Build the PCE body the way asc_parse_pce would report it: front CPE,
       byte-aligned, then a 200-byte comment. */
    uint8_t src[512] = {0};
    asc_bitwriter bw = {src, sizeof(src) * 8, 0};
    asc_bw_put(&bw, 0, 4);   /* element tag */
    asc_bw_put(&bw, 1, 2);   /* profile */
    asc_bw_put(&bw, 4, 4);   /* sampling frequency index */
    asc_bw_put(&bw, 1, 4);   /* front elements */
    asc_bw_put(&bw, 0, 4);   /* side elements */
    asc_bw_put(&bw, 0, 4);   /* back elements */
    asc_bw_put(&bw, 0, 2);   /* LFE elements */
    asc_bw_put(&bw, 0, 3);   /* assoc data elements */
    asc_bw_put(&bw, 0, 4);   /* valid CC elements */
    asc_bw_put(&bw, 0, 1);   /* mono mixdown absent */
    asc_bw_put(&bw, 0, 1);   /* stereo mixdown absent */
    asc_bw_put(&bw, 0, 1);   /* matrix mixdown absent */
    asc_bw_put(&bw, 1, 1);   /* front element is CPE */
    asc_bw_put(&bw, 0, 4);   /* front CPE tag */
    while (bw.pos & 7)
        asc_bw_put(&bw, 0, 1);
    asc_bw_put(&bw, 200, 8); /* comment length */
    for (int i = 0; i < 200; i++)
        asc_bw_put(&bw, 0x41, 8);

    asc_bitreader br = {src, sizeof(src) * 8, 0};
    AscPce pce;
    if (asc_parse_pce(&br, &pce) == 0 || pce.comment_bytes != 200)
        return 4;

    AscBuildInfo with_pce = {0};
    with_pce.object_type = 2;
    with_pce.sr_idx = 4;
    with_pce.channels = 0;
    with_pce.pce = &pce;
    with_pce.pce_src = src;
    if (asc_codec_build(&with_pce, out, sizeof(out)) != 0)
        return 5;

    /* From 7 on, the configuration is not the channel count. */
    static const uint8_t channels[16] = { 0, 1, 2, 3, 4, 5, 6, 8, 0, 0, 0, 7, 8, 0, 8, 0 };
    for (int config = 1; config < 16; config++) {
        const uint8_t asc[2] = { 0x11, (uint8_t)(0x80 | config << 3) }; /* LC, 48 kHz */
        AscInfo info;
        asc_codec_parse(asc, sizeof(asc), &info);
        if (info.channel_config != config || info.num_channels != channels[config])
            return 6;
    }

    return 0;
}
