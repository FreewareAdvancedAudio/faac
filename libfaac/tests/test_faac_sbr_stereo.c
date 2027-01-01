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

/* SBR crossover by bitrate. */
#include <stdio.h>
#include "faac.h"
#include "../frame.h"
#include "../sbr.h"
#include "../sbr_internal.h"
#include "test_faac_pcm.h"

static faac_encoder *open_stereo_cbr(enum faac_object_type obj, uint32_t bitrate)
{
    faac_params par;
    faac_encoder *enc = NULL;

    FT_REQUIRE(faac_params_init(&par, sizeof(par)) == FAAC_OK);
    par.sample_rate = 48000;
    par.channels = 2;
    par.object_type = obj;
    par.rate_control = FAAC_RC_CBR;
    par.bit_rate = bitrate;
    par.stream_format = FAAC_STREAM_RAW;
    par.input_format = FAAC_INPUT_16BIT;
    FT_REQUIRE(faac_encoder_open(&par, &enc) == FAAC_OK);
    return enc;
}

static void check_config(enum faac_object_type obj, uint32_t bitrate,
                         int want_start_freq)
{
    faac_encoder *enc = open_stereo_cbr(obj, bitrate);
    const SBRContext *ctx = ((faacEncStruct *)enc)->sbrContext;
    FT_REQUIRE(ctx != NULL);
    const SBRInfo *sbr = ctx->sbrInfo;
    FT_REQUIRE(sbr != NULL);
    FT_CHECK_INT(sbr->bs_start_freq, want_start_freq);
    FT_REQUIRE(faac_encoder_close(&enc) == FAAC_OK);
}

static void test_crossover(void)
{
    check_config(FAAC_OBJ_HE_AAC_V1, 32000,  SBR_START_FREQ_DEFAULT);
    check_config(FAAC_OBJ_HE_AAC_V1, 40000,  SBR_START_FREQ_RICH);
    check_config(FAAC_OBJ_HE_AAC_V1, 48000,  SBR_START_FREQ_RICH);
    check_config(FAAC_OBJ_HE_AAC_V1, 64000,  SBR_START_FREQ_RICH);
    check_config(FAAC_OBJ_HE_AAC_V1, 96000,  SBR_START_FREQ_RICH);
    check_config(FAAC_OBJ_HE_AAC_V1, 128000, SBR_START_FREQ_DEFAULT);
}

int main(void)
{
    test_crossover();
    return ft_failures ? 1 : 0;
}
