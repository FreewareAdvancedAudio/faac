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

#include "faad_internal.h"
#include "drm_aac.h"

static void decode_ics_info(BitReader *bs, ICSInfo *ics, bool drm)
{
    bits_skip(bs, 1);
    ics->window_sequence = bits_get(bs, 2);
    ics->window_shape = bits_get(bs, 1);

    if (ics->window_sequence == EIGHT_SHORT_SEQUENCE) {
        ics->max_sfb = bits_get(bs, 4);
        if (ics->max_sfb > 64) ics->max_sfb = 64;
        uint32_t scale_factor_grouping = bits_get(bs, 7);

        ics->num_window_groups = 1;
        ics->window_group_length[0] = 1;
        for (int i = 0; i < 7; i++) {
            if ((scale_factor_grouping >> (6 - i)) & 1) {
                ics->window_group_length[ics->num_window_groups - 1]++;
            } else {
                if (ics->num_window_groups < 8) {
                    ics->num_window_groups++;
                    ics->window_group_length[ics->num_window_groups - 1] = 1;
                }
            }
        }
        ics->num_windows = 8;
    } else {
        ics->max_sfb = bits_get(bs, 6);
        if (ics->max_sfb > 64) ics->max_sfb = 64;
        ics->num_window_groups = 1;
        ics->window_group_length[0] = 1;
        ics->num_windows = 1;

        if (!drm && bits_get(bs, 1)) {
            bits_skip(bs, 1);
        }
    }
}

static faad_status decode_section_data(BitReader *bs, ICSInfo *ics, bool drm)
{
    uint32_t sect_bits = (ics->window_sequence == EIGHT_SHORT_SEQUENCE) ? 3 : 5;
    for (int g = 0; g < ics->num_window_groups && g < 8; g++) {
        int k = 0;
        int i = 0;
        while (k < ics->max_sfb && i < MAX_SFB) {
            uint32_t cb = bits_get(bs, drm ? 5 : 4);
            if (cb == 12 || (drm && cb == 13)) {
                return FAAD_ERR_DECODE_FAILED; /* Codebook 12 is reserved in ISO/IEC 14496-3 */
            }
            uint32_t max_run = (1U << sect_bits) - 1;
            uint32_t run_field = drm && (cb == 11 || cb >= 16) ? 1 : bits_get(bs, sect_bits);
            uint32_t len = run_field;
            /* A run_field equal to max_run escapes: another one follows and adds on. */
            while (run_field == max_run) {
                run_field = bits_get(bs, sect_bits);
                len += run_field;
            }
            if (drm && (!len || len > (unsigned)(ics->max_sfb - k) || bs->overread))
                return FAAD_ERR_DECODE_FAILED;
            if (len == 0) len = 1;
            int end_sfb = k + len;
            if (end_sfb > ics->max_sfb) end_sfb = ics->max_sfb;
            if (end_sfb > MAX_SFB) end_sfb = MAX_SFB;
            for (; k < end_sfb; k++) ics->sfb_cb[g][k] = (uint8_t)cb;
            i++;
        }
    }
    return FAAD_OK;
}

faad_status decode_pce(BitReader *bs, struct faad_decoder *dec, bool keep_layout)
{
    uint32_t start = bits_get_consumed(bs);
    asc_bitreader br = { bs->buffer, bs->len * 8, start };
    AscPce pce;
    if (!parse_pce(&br, &pce))
        return FAAD_ERR_DECODE_FAILED;
    bits_skip(bs, br.pos - start);
    if (!faad_stream_fits(dec, pce.channels))
        return FAAD_ERR_UNSUPPORTED;
    if (!dec->asc.num_channels && !keep_layout) {
        dec->asc.pce = pce;
        faad_layout_update(dec); /* a layout with PCM in it is kept */
    }
    return FAAD_OK;
}

faad_status decode_dse(BitReader *bs)
{
    bits_skip(bs, 4); /* element_instance_tag */
    bool byte_align = bits_get(bs, 1);
    uint32_t count = bits_get(bs, 8);
    if (count == 255) count += bits_get(bs, 8);
    if (byte_align) bits_byte_align(bs);
    for (uint32_t i = 0; i < count; i++) bits_skip(bs, 8);
    return FAAD_OK;
}

static faad_status decode_tns_data(BitReader *bs, ICSInfo *ics, int max_order)
{
#ifdef FAAD_STATS
    if (ics->tns_data_present) {
        g_faadStats.tnsActiveFrames++;
    }
#endif
    if (ics->tns_data_present) {
        uint32_t n_filt_bits = (ics->window_sequence == EIGHT_SHORT_SEQUENCE) ? 1 : 2;
        int num_windows = (ics->window_sequence == EIGHT_SHORT_SEQUENCE) ? ics->num_windows : 1;
        for (int w = 0; w < num_windows && w < 8; w++) {
            ics->tns_n_filt[w] = bits_get(bs, n_filt_bits);
            if (ics->tns_n_filt[w]) {
                uint32_t coef_res = bits_get(bs, 1);
                ics->tns_coef_res[w] = coef_res;
                for (int f = 0; f < ics->tns_n_filt[w] && f < 4; f++) {
                    ics->tns_length[w][f] = bits_get(bs, (ics->window_sequence == EIGHT_SHORT_SEQUENCE) ? 4 : 6);
                    ics->tns_order[w][f] = bits_get(bs, (ics->window_sequence == EIGHT_SHORT_SEQUENCE) ? 3 : 5);
                    if (ics->tns_order[w][f]) {
                        ics->tns_direction[w][f] = bits_get(bs, 1);
                        uint32_t coef_compress = bits_get(bs, 1);
                        int bits_per_coef = (coef_res ? 4 : 3) - (int)coef_compress;
                        if (ics->tns_order[w][f] > max_order) return FAAD_ERR_DECODE_FAILED;
                        for (int c = 0; c < ics->tns_order[w][f]; c++) {
                            uint32_t val = bits_get(bs, bits_per_coef);
                            int32_t sval = (int32_t)val;
                            if (sval & (1 << (bits_per_coef - 1))) {
                                sval |= ~((1 << bits_per_coef) - 1);
                            }
                            ics->tns_coef[w][f][c] = (int8_t)sval;
                        }
                    }
                }
            }
        }
    }

    return FAAD_OK;
}

faad_status decode_ics(BitReader *bs, struct faad_decoder *dec, ICSInfo *ics, float *spec, bool common_window)
{
#ifdef FAAD_STATS
    g_faadStats.icsCount++;
#endif

    ics->frame_len_long = FRAME_IS_960(dec) ? 960 : 1024;
    ics->global_gain = bits_get(bs, 8);

    if (!common_window) {
        decode_ics_info(bs, ics, false);
    }

    /* Window/sfb layout is defined relative to the AAC core codec's own rate
     * (Fs/2 of the nominal rate when SBR is present), not the nominal
     * post-SBR rate reported to callers. */
    setup_sfb_offsets(ics, dec->core_sample_rate);
    if (ics->max_sfb > ics->num_sfbs) return FAAD_ERR_DECODE_FAILED; /* a corrupt or misparsed ics_info */

#ifdef FAAD_STATS
    if (ics->window_sequence == EIGHT_SHORT_SEQUENCE) {
        g_faadStats.shortBlockIcsCount++;
    }
#endif

#ifdef FAAD_STATS
    unsigned bits_mark = bits_get_consumed(bs);
#endif
    faad_status st = decode_section_data(bs, ics, false);
    if (st != FAAD_OK) return st;
#ifdef FAAD_STATS
    g_faadStats.frameSectBits += bits_get_consumed(bs) - bits_mark;
    bits_mark = bits_get_consumed(bs);
#endif

    decode_scale_factor_data(bs, ics, dec->core_sample_rate);
#ifdef FAAD_STATS
    g_faadStats.frameSfBits += bits_get_consumed(bs) - bits_mark;
    bits_mark = bits_get_consumed(bs);
#endif

    ics->pulse_data_present = bits_get(bs, 1);
    ics->pulse_count = 0;
    if (ics->pulse_data_present) {
        uint32_t number_pulse = bits_get(bs, 2);
        uint32_t pulse_start_sfb = bits_get(bs, 6);
        /* §4.6.4: pulses are for long windows only, and start inside the table */
        if (ics->window_sequence == EIGHT_SHORT_SEQUENCE || pulse_start_sfb >= ics->num_sfbs)
            return FAAD_ERR_DECODE_FAILED;
        uint32_t pos = ics->sfb_offsets[pulse_start_sfb];
        for (uint32_t i = 0; i <= number_pulse; i++) {
            pos += bits_get(bs, 5); /* pulse_offset */
            if (pos >= ics->frame_len_long) return FAAD_ERR_DECODE_FAILED;
            ics->pulse_pos[i] = (uint16_t)pos;
            ics->pulse_amp[i] = (uint8_t)bits_get(bs, 4);
        }
        ics->pulse_count = (uint8_t)(number_pulse + 1);
    }

    ics->tns_data_present = bits_get(bs, 1);
    st = decode_tns_data(bs, ics, 12);
    if (st != FAAD_OK) return st;

    ics->gain_control_present = bits_get(bs, 1);
    if (ics->gain_control_present) {
    }

#ifdef FAAD_STATS
    g_faadStats.frameAuxBits += bits_get_consumed(bs) - bits_mark;
    bits_mark = bits_get_consumed(bs);
#endif
    st = decode_spectral_data(bs, ics, spec);
#ifdef FAAD_STATS
    g_faadStats.frameSpecBits += bits_get_consumed(bs) - bits_mark;
#endif
    return st;
}

faad_status decode_cpe(BitReader *bs, struct faad_decoder *dec, CPEInfo *cpe, float (*spec)[FRAME_LEN_LONG])
{
    memset(cpe, 0, sizeof(*cpe));
    bits_skip(bs, 4);
    cpe->common_window = bits_get(bs, 1);

    if (cpe->common_window) {
        decode_ics_info(bs, &cpe->ics[0], false);
        cpe->ics[1] = cpe->ics[0];

        cpe->ms_mask_present = (MSMaskMode)bits_get(bs, 2);
        if (cpe->ms_mask_present == MS_MASK_EXPLICIT) {
            for (int g = 0; g < cpe->ics[0].num_window_groups && g < 8; g++) {
                for (int sfb = 0; sfb < cpe->ics[0].max_sfb && sfb < MAX_SFB; sfb++) {
                    cpe->ms_used[g][sfb] = bits_get(bs, 1);
                }
            }
        }
    }

    faad_status st = decode_ics(bs, dec, &cpe->ics[0], spec[0], cpe->common_window);
    if (st != FAAD_OK) return st;
    return decode_ics(bs, dec, &cpe->ics[1], spec[1], cpe->common_window);
}

faad_status decode_sce(BitReader *bs, struct faad_decoder *dec, ICSInfo *ics, float *spec)
{
    memset(ics, 0, sizeof(*ics));
    bits_skip(bs, 4);
    return decode_ics(bs, dec, ics, spec, false);
}

faad_status faad_drm_config(const uint8_t *data, uint32_t len, AudioSpecificConfig *asc)
{
    if (len != 2) return FAAD_ERR_INVALID_ARGUMENT;
#ifdef FAAD_DISABLE_DAB
    (void)data; (void)asc;
    return FAAD_ERR_UNSUPPORTED;
#else
    unsigned mode = (data[0] >> 3) & 3, rate = data[0] & 7;
    bool sbr = (data[0] & 0x20) != 0;
    /* ES 201 980, SDC type 9. Mode E allows 48 kHz only without SBR. */
    static const unsigned core_hz[8] = {0, 12000, 0, 24000, 0, 48000, 0, 0};
    if ((data[0] & 0xc0) || !core_hz[rate] || (sbr && rate == 5) ||
        mode == 3 || (mode == 1 && !sbr) || (data[1] & 0x38))
        return FAAD_ERR_UNSUPPORTED;
#ifdef FAAD_DISABLE_SBR
    if (sbr) return FAAD_ERR_UNSUPPORTED;
#endif
#ifdef FAAD_DISABLE_PS
    if (mode == 1) return FAAD_ERR_UNSUPPORTED;
#endif
    asc->frame_length_flag = true;
    asc->object_type = FAAD_OBJ_LC;
    asc->num_channels = mode == 2 ? 2 : 1;
    asc->sample_rate = core_hz[rate];
    asc->is_sbr = sbr;
    asc->is_ps = mode == 1;
    return FAAD_OK;
#endif
}

#ifndef FAAD_DISABLE_SBR
/* DRM writes the SBR check byte and payload backwards from the end of
 * the audio frame. Leave the gap between AAC and SBR out of the CRC. */
static faad_status drm_sbr(BitReader *bs, faad_decoder *dec)
{
    uint8_t buf[4096] = {0};
    unsigned bits = bs->len * 8 - bits_get_consumed(bs);
    if (bits <= 8 || bits > sizeof(buf)*8) return FAAD_ERR_DECODE_FAILED;
    for (unsigned i = 0; i < bits; ++i)
        buf[i/8] |= ((bs->buffer[bs->len-1-i/8] >> (i%8)) & 1) << (7-i%8);
    BitReader ext;
    bits_init(&ext, buf, (bits+7)/8);
    bits_skip(&ext, 8);
    return sbr_decode_extension(dec, &ext, 0, dec->core_channels == 2 ? ID_CPE : ID_SCE, false);
}
#endif

faad_status faad_drm_decode(BitReader *bs, faad_decoder *dec, bool *degraded)
{
    CPEInfo *cpe = &dec->scratch->cpe;
    unsigned length[2], longest[2];
    unsigned nch = dec->core_channels;
    if (!nch || nch > 2 || bs->len > 4096) return FAAD_ERR_DECODE_FAILED;
    memset(cpe, 0, sizeof(*cpe));
    unsigned crc = bits_get(bs, 8);
    if (bits_show(bs, 1)) return FAAD_ERR_DECODE_FAILED;
    ICSInfo *left = cpe->ics;
    decode_ics_info(bs, left, true);
    left->frame_len_long = 960;
    setup_sfb_offsets(left, dec->core_sample_rate);
    if (left->max_sfb > left->num_sfbs || left->max_sfb > MAX_SFB)
        return FAAD_ERR_DECODE_FAILED;
    if (nch == 2) {
        cpe->common_window = true;
        cpe->ics[1] = *left;
        cpe->ms_mask_present = (MSMaskMode)bits_get(bs, 2);
        if (cpe->ms_mask_present == MS_MASK_RESERVED) return FAAD_ERR_DECODE_FAILED;
        if (cpe->ms_mask_present == MS_MASK_EXPLICIT)
            for (unsigned g = 0; g < left->num_window_groups; ++g)
                for (unsigned b = 0; b < left->max_sfb; ++b)
                    cpe->ms_used[g][b] = bits_get(bs, 1);
    }
    /* Both channels' side information precedes both channels' TNS. */
    for (unsigned c = 0; c < nch; ++c) {
        ICSInfo *ics = &cpe->ics[c];
        ics->tns_data_present = bits_get(bs, 1);
        if (bits_get(bs, 1)) return FAAD_ERR_DECODE_FAILED; /* LTP */
        ics->global_gain = bits_get(bs, 8);
        if (decode_section_data(bs, ics, true) != FAAD_OK ||
            decode_scale_factor_data(bs, ics, dec->core_sample_rate) != FAAD_OK)
            return FAAD_ERR_DECODE_FAILED;
        length[c] = bits_get(bs, 14);
        longest[c] = bits_get(bs, 6);
    }
    for (unsigned c = 0; c < nch; ++c)
        if (decode_tns_data(bs, &cpe->ics[c], TNS_MAX_ORDER) != FAAD_OK) return FAAD_ERR_DECODE_FAILED;
    if (bs->overread || drm_crc8(bs->buffer+1, bits_get_consumed(bs)-8) != crc)
        return FAAD_ERR_DECODE_FAILED;
    for (unsigned c = 0; c < nch; ++c)
        if (faad_drm_spectrum(bs, &cpe->ics[c], dec->spec[c], length[c], longest[c], c == 1 ? degraded : NULL) != FAAD_OK)
            return FAAD_ERR_DECODE_FAILED;
#if MAX_CHANNELS >= 2
    if (nch == 2) {
        apply_ms_stereo(cpe, dec->spec[0], dec->spec[1]);
        apply_is_stereo(cpe, dec->spec[0], dec->spec[1]);
    }
#endif
    for (unsigned c = 0; c < nch; ++c) {
        dec->win_seq[c] = cpe->ics[c].window_sequence;
        dec->win_shape[c] = cpe->ics[c].window_shape;
        apply_tns(&cpe->ics[c], dec->spec[c]);
    }
#ifndef FAAD_DISABLE_SBR
    if (dec->asc.is_sbr) {
        faad_status status = drm_sbr(bs, dec);
        if (status == FAAD_ERR_NO_MEMORY) return status;
        if (status != FAAD_OK) {
            for (unsigned c = 0; c < nch; ++c) dec->sbr[c].have_frame = false;
            *degraded = true;
        }
    }
#else
    (void)degraded;
#endif
    return FAAD_OK;
}
