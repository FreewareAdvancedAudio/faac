/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include "config.h"
#include "faac.h"
#include "faad3.h"

static void check(unsigned rate, unsigned channels)
{
    faac_params p;
    assert(faac_params_init(&p, sizeof(p)) == FAAC_OK);
    p.stream_format = FAAC_STREAM_DRM;
    p.channels = channels;
    if (rate == 12000) p.rate_control = FAAC_RC_CBR;
    p.bit_rate = p.peak_bit_rate = 24000;
    faac_encoder *enc = NULL;
    p.sample_rate = 48000;
    assert(faac_encoder_open(&p, &enc) == FAAC_ERR_UNSUPPORTED);
    p.sample_rate = rate;
    assert(faac_encoder_open(&p, &enc) == FAAC_OK);
    faac_encoder_info info = { .struct_size = sizeof(info) };
    assert(faac_encoder_get_info(enc, &info) == FAAC_OK);
    assert(info.stream_format == FAAC_STREAM_DRM);
    assert(info.frame_samples == 960 && info.encoder_delay == 960);
    const uint8_t *sdc;
    uint32_t len;
    assert(faac_encoder_asc(enc, &sdc, &len) == FAAC_OK);
    assert(len == 2 && sdc[0] == (rate == 12000 ? 1 : 3) + 16 * (channels - 1) && !sdc[1]);

    faad_config cfg;
    faad_config_init(&cfg, sizeof(cfg));
    cfg.stream_format = FAAD_STREAM_DRM;
    cfg.output_format = FAAD_OUTPUT_16BIT;
    faad_decoder *dec = NULL;
    assert(faad_decoder_open(&cfg, sdc, len, &dec) == FAAD_OK);

    uint8_t *packet = malloc(info.max_output_bytes);
    assert(packet);
    int16_t input[1920], output[4096];
    double energy = 0, error = 0;
    unsigned frames = 0;
    /* Integer cycles per frame. The first output is MDCT priming. */
    for (unsigned f = 0; f < 32; ++f) {
        for (unsigned i = 0; i < 960; ++i)
            for (unsigned c = 0; c < channels; ++c)
                input[i*channels+c] = (int16_t)(10000 * sin((c ? 37 : 19) * 6.283185307179586 * i / 960));
        assert(faac_encoder_encode(enc, input, f < 20 ? 960*channels : 0,
                                   packet, info.max_output_bytes, &len) == FAAC_OK);
        if (!len) {
            if (f >= 20) break;
            continue;
        }
        assert(len <= 24000 * 960 / (rate * 8));
        uint32_t used, got, flags;
        assert(faad_decode_frame(dec, packet, len, &used, output, sizeof(output), &got, &flags) == FAAD_OK);
        assert(used == len && got == channels * 960 * sizeof(int16_t));
        assert(!(flags & (FAAD_FRAME_DEGRADED | FAAD_FRAME_CONCEALED)));
        if (frames++ > 1)
            for (unsigned i = 0; i < 960*channels; ++i) {
                double d = output[i] - input[i];
                error += d * d;
                energy += (double)input[i] * input[i];
            }
    }
    assert(frames == 21);
    assert(error < energy * 0.05);
    free(packet);
    faad_decoder_close(&dec);
    faac_encoder_close(&enc);
}

int main(void)
{
    for (unsigned channels = 1; channels <= 2 && channels <= MAX_CHANNELS; ++channels) {
        check(12000, channels);
        check(24000, channels);
    }
    return 0;
}
