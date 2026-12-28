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

static void check(unsigned rate, unsigned rate_code, unsigned channels)
{
    faac_params p;
    assert(faac_params_init(&p, sizeof(p)) == FAAC_OK);
    p.stream_format = FAAC_STREAM_DRM;
    p.channels = channels;
    if (rate == 12000) p.rate_control = FAAC_RC_CBR;
    const unsigned bitrate = rate == 48000 ? 48000 : 24000;
    p.bit_rate = p.peak_bit_rate = bitrate;
    faac_encoder *enc = NULL;
    p.sample_rate = 44100;
    assert(faac_encoder_open(&p, &enc) == FAAC_ERR_UNSUPPORTED);
    p.sample_rate = rate;
    assert(faac_encoder_open(&p, &enc) == FAAC_OK);
    faac_encoder_info info = { .struct_size = sizeof(info) };
    assert(faac_encoder_get_info(enc, &info) == FAAC_OK);
    assert(info.stream_format == FAAC_STREAM_DRM);
    assert(info.object_type == FAAC_OBJ_LC);
    assert(info.frame_samples == 960 && info.encoder_delay == 960);
    assert(info.drm_sbr_bits == 0);
    const uint8_t *sdc;
    uint32_t len;
    assert(faac_encoder_asc(enc, &sdc, &len) == FAAC_OK);
    assert(len == 2 && sdc[0] == rate_code + 16 * (channels - 1) && !sdc[1]);

    faad_config cfg;
    faad_config_init(&cfg, sizeof(cfg));
    cfg.stream_format = FAAD_STREAM_DRM;
    cfg.output_format = FAAD_OUTPUT_16BIT;
    faad_decoder *dec = NULL;
    assert(faad_decoder_open(&cfg, sdc, len, &dec) == FAAD_OK);
    faad_stream_info si = { .struct_size = sizeof(si) };
    assert(faad_decoder_get_info(dec, &si) == FAAD_OK);
    assert(si.channels == channels && si.sample_rate == rate && si.frame_samples == 960);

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
        assert(len <= bitrate * 960 / (rate * 8));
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

/* Use different tones to check PS channel assignment. Compare each
 * decoded channel against the source at the advertised total delay.
 * A half-hop lost or repeated on alternate frames breaks this check. */
#if FAAC_ENCODER_SBR && !defined(FAAD_DISABLE_SBR)
static void check_he(unsigned core, unsigned channels, int ps, unsigned bitrate)
{
    faac_params p;
    assert(faac_params_init(&p, sizeof(p)) == FAAC_OK);
    p.stream_format = FAAC_STREAM_DRM;
    p.object_type = ps ? FAAC_OBJ_HE_AAC_V2 : FAAC_OBJ_HE_AAC_V1;
    p.channels = channels;
    p.bit_rate = p.peak_bit_rate = bitrate;
    p.rate_control = core == 12000 ? FAAC_RC_CBR : FAAC_RC_ABR;
    faac_encoder *enc = NULL;
    p.sample_rate = 12000;
    assert(faac_encoder_open(&p, &enc) == FAAC_ERR_UNSUPPORTED);
    p.sample_rate = 2 * core;
    assert(faac_encoder_open(&p, &enc) == FAAC_OK);
    faac_encoder_info info = { .struct_size = sizeof(info) };
    assert(faac_encoder_get_info(enc, &info) == FAAC_OK);
    assert(info.object_type == p.object_type && info.frame_samples == 1920);
    const uint8_t *sdc;
    uint32_t len;
    assert(faac_encoder_asc(enc, &sdc, &len) == FAAC_OK);
    unsigned mode = ps ? 1 : channels == 2 ? 2 : 0;
    assert(len == 2 && sdc[0] == 32 + 8 * mode + (core == 12000 ? 1 : 3) && !sdc[1]);

    faad_config cfg;
    faad_config_init(&cfg, sizeof(cfg));
    cfg.stream_format = FAAD_STREAM_DRM;
    cfg.output_format = FAAD_OUTPUT_16BIT;
    faad_decoder *dec = NULL;
    assert(faad_decoder_open(&cfg, sdc, len, &dec) == FAAD_OK);
    faad_stream_info si = { .struct_size = sizeof(si) };
    assert(faad_decoder_get_info(dec, &si) == FAAD_OK);
    assert(si.channels == channels && si.sample_rate == 2 * core && si.frame_samples == 1920);

    uint8_t *packet = malloc(info.max_output_bytes);
    assert(packet);
    int16_t input[3840], output[4096];
    double power[2] = {0}, dot[2] = {0}, reference[2] = {0};
    unsigned frames = 0;
    unsigned delay = info.encoder_delay + si.decoder_delay;
    enum { full = 38, tail = 731 };
    for (unsigned f = 0; f < full + 10; ++f) {
        unsigned n = f < full ? 1920 : f == full ? tail : 0;
        for (unsigned i = 0; i < n; ++i)
            for (unsigned c = 0; c < channels; ++c) {
                double phase = (f * 1920 + i) * 6.283185307179586 / p.sample_rate;
                input[i*channels+c] = (int16_t)(10000 * sin((c ? 790 : 430) * phase));
            }
        assert(faac_encoder_encode(enc, input, n*channels, packet, info.max_output_bytes, &len) == FAAC_OK);
        if (!len) {
            if (!n) break;
            continue;
        }
        assert(len <= bitrate * 960 / (core * 8));
        assert(faac_encoder_get_info(enc, &info) == FAAC_OK);
        assert(info.drm_sbr_bits > 8 && info.drm_sbr_bits <= (len - 1) * 8);
        uint32_t used, got, flags;
        assert(faad_decode_frame(dec, packet, len, &used, output, sizeof(output), &got, &flags) == FAAD_OK);
        assert(used == len && got == channels * 1920 * sizeof(int16_t));
        assert(!(flags & (FAAD_FRAME_DEGRADED | FAAD_FRAME_CONCEALED)));
        assert(flags & FAAD_FRAME_SBR);
        if (ps && frames > 2) assert(flags & FAAD_FRAME_PS);
        if (frames >= 5 && frames < full) {
            for (unsigned i = 0; i < 1920; ++i)
                for (unsigned c = 0; c < channels; ++c) {
                    double phase = (frames * 1920 + i - delay) * 6.283185307179586 / p.sample_rate;
                    double target = sin((c ? 790 : 430) * phase);
                    double decoded = output[i*channels+c];
                    power[c] += decoded * decoded;
                    dot[c] += decoded * target;
                    reference[c] += target * target;
                }
        }
        ++frames;
    }
    assert(frames * 1920 >= full * 1920 + tail + delay && frames <= full + 4);
    for (unsigned c = 0; c < channels; ++c)
        assert(dot[c] > 0.85 * sqrt(reference[c] * power[c]));
    free(packet);
    faad_decoder_close(&dec);
    faac_encoder_close(&enc);
}
#endif

int main(void)
{
    for (unsigned channels = 1; channels <= 2 && channels <= MAX_CHANNELS; ++channels) {
        check(12000, 1, channels);
        check(24000, 3, channels);
        check(48000, 5, channels);
#if FAAC_ENCODER_SBR && !defined(FAAD_DISABLE_SBR)
        check_he(12000, channels, 0, 16000);
        check_he(24000, channels, 0, 24000);
#endif
    }
#if FAAC_ENCODER_PS && !defined(FAAD_DISABLE_PS) && !defined(FAAD_DISABLE_SBR)
    check_he(12000, 2, 1, 12000);
    check_he(24000, 2, 1, 24000);
    /* Only 24 bytes including both CRCs and the periodic SBR/PS header. */
    check_he(24000, 2, 1, 4800);
#endif
    return 0;
}
