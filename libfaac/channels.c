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

#include "channels.h"
#include "huff2.h"
#include "drm_aac.h"
#include "frame.h"
#include "sbr.h"
#include <string.h>
#include <stdio.h>

_Static_assert(TNS_MAX_FILTERS <= (1 << LEN_TNS_NFILTL) - 1,
               "TnsWindowData.tnsFilter[] holds more filters than numFilters can encode in LEN_TNS_NFILTL bits");
_Static_assert(TNS_MAX_ORDER <= (1 << LEN_TNS_ORDERL) - 1,
               "TnsFilterData order exceeds what LEN_TNS_ORDERL bits can encode");

/* Appends an element fed by the next one or two channels; returns the channel after them. */
static int AddElement(AACElement *elem, ElementID type, uint8_t tag, int ch)
{
    elem->type = type;
    elem->tag = tag;
    elem->channels[0] = ch++;
    elem->channels[1] = type == ID_CPE ? ch++ : -1;
    return ch;
}

/**
 * Maps input channels to AAC elements (SCE, CPE, LFE), per ISO/IEC 14496-3's
 * channel configuration table: one SCE up front unless exactly 2 channels
 * remain, then as many CPEs as fit two at a time, then a trailing odd
 * channel becomes an LFE (if enabled) or a final SCE.
 *
 * PCE layouts reuse that order: quad opens with a pair instead of an SCE, and
 * the 6.1 layouts are their 6.0 elements followed by an LFE. Which pairs are
 * back or side is only the PCE's to say. 5.1.2 is the one layout whose LFE is
 * not last: channel configuration 14 puts the top pair after it.
 */
int InitElements(AACElement * __restrict elements, int *numElements, int numChannels, bool useLfe, int layout)
{
#if MAX_CHANNELS < 6
    (void)useLfe;
#endif
#if MAX_CHANNELS < 4
    (void)layout;
#endif
    uint8_t sceTag = 0;
    uint8_t cpeTag = 0;

    int currentElem = 0;
    int currentCh = 0;
    int channelsRemaining = numChannels;
#if MAX_CHANNELS >= 6
    channelsRemaining -= useLfe;
#endif

    memset(elements, 0, sizeof(AACElement) * MAX_CHANNELS);

    // Initial SCE for Config 1, 3, 4, 5, 6, 7
    if (channelsRemaining != 2 && channelsRemaining > 0
#if MAX_CHANNELS >= 4
        && layout != LAYOUT_QUAD
#endif
        ) {
        currentCh = AddElement(&elements[currentElem++], ID_SCE, sceTag++, currentCh);
        channelsRemaining--;
    }

    // CPE groups
    for (; channelsRemaining > 1; channelsRemaining -= 2) {
#if MAX_CHANNELS >= 8
        if (layout == LAYOUT_5_1_2 && channelsRemaining == 2)
            currentCh = AddElement(&elements[currentElem++], ID_LFE, 0, currentCh);
#endif
        currentCh = AddElement(&elements[currentElem++], ID_CPE, cpeTag++, currentCh);
    }

    // Residual SCE
    if (channelsRemaining == 1)
        currentCh = AddElement(&elements[currentElem++], ID_SCE, sceTag++, currentCh);

#if MAX_CHANNELS >= 6
    if (useLfe && currentCh < numChannels)
        AddElement(&elements[currentElem++], ID_LFE, 0, currentCh);
#endif

    *numElements = currentElem;
    return 0;
}

static int WriteICSInfo(BitStream *bs, CoderInfo *coder)
{
    PutBit(bs, 0, LEN_ICS_RESERV);
    PutBit(bs, coder->block_type, LEN_WIN_SEQ);
    PutBit(bs, coder->window_shape, LEN_WIN_SH);
    int bits = LEN_ICS_RESERV + LEN_WIN_SEQ + LEN_WIN_SH;

    if (coder->block_type == ONLY_SHORT_WINDOW) {
        PutBit(bs, coder->sfbn, LEN_MAX_SFBS);

        int grouping_bits = 0;
        /* Construct the 7 scale factor window grouping bits directly from group lengths.
         * A bit is 1 if adjacent sub-windows belong to the same group, 0 if a new group starts. */
        for (int i = 0; i < coder->groups.n; i++) {
            int len = coder->groups.len[i];
            if (len > 1) {
                grouping_bits = (grouping_bits << (len - 1)) | ((1 << (len - 1)) - 1);
            }
            if (i < coder->groups.n - 1) {
                grouping_bits <<= 1;
            }
        }
        PutBit(bs, grouping_bits, MAX_SHORT_WINDOWS - 1);
        bits += LEN_MAX_SFBS + (MAX_SHORT_WINDOWS - 1);
    } else {
        PutBit(bs, coder->sfbn, LEN_MAX_SFBL);
        PutBit(bs, 0, LEN_PRED_PRES);
        bits += LEN_MAX_SFBL + LEN_PRED_PRES;
    }

    return bits;
}

static int WriteTns(BitStream *bs, TnsInfo *tns)
{
    int bits = 0;
    /* TNS is long-only (see tns.c): tnsDataPresent is never set for
     * ONLY_SHORT_WINDOW, so there's exactly one window's worth of TNS data
     * to write, always at the long-window field widths. */
    if (tns->tnsDataPresent) {
        TnsWindowData *win = &tns->windowData;

        PutBit(bs, win->numFilters, LEN_TNS_NFILTL);
        bits += LEN_TNS_NFILTL;

        if (win->numFilters > 0) {
            PutBit(bs, win->coefResolution - DEF_TNS_RES_OFFSET, LEN_TNS_COEFF_RES);
            bits += LEN_TNS_COEFF_RES;

            for (int f = 0; f < win->numFilters; f++) {
                TnsFilterData *flt = &win->tnsFilter[f];
                PutBit(bs, flt->length, LEN_TNS_LENGTHL);
                PutBit(bs, flt->order, LEN_TNS_ORDERL);
                bits += LEN_TNS_LENGTHL + LEN_TNS_ORDERL;

                if (flt->order > 0) {
                    PutBit(bs, flt->direction, LEN_TNS_DIRECTION);
                    PutBit(bs, flt->coefCompress, LEN_TNS_COMPRESS);
                    bits += LEN_TNS_DIRECTION + LEN_TNS_COMPRESS;

                    int res = win->coefResolution - flt->coefCompress;
                    for (int i = 1; i <= flt->order; i++) {
                        PutBit(bs, flt->index[i] & ((1 << res) - 1), res);
                        bits += res;
                    }
                }
            }
        }
    }

    return bits;
}

/* Each escape suffix is stored separately by the regular Huffman writer.
 * Join it to its pair before reordering, since the sign and escape bits
 * participate in the same HCR segment as the pair. */
typedef struct {
    uint64_t bits;
    uint8_t len, book;
} DrmCode;

typedef struct {
    DrmCode words[480];
    unsigned count, length, longest;
} DrmSpectrum;

static int DrmCollect(DrmSpectrum *sp, const CoderInfo *ci)
{
    int first[MAX_SCFAC_BANDS + 1], pos = 0;
    sp->count = sp->length = sp->longest = 0;
    for (int b = 0; b < ci->sfbn; ++b) {
        int book = ci->book[b];
        first[b] = pos;
        if (!book || book == HCB_INTENSITY || book == HCB_INTENSITY2) continue;
        if (book < 1 || book > HCB_ESC) return -1;
        int size = book < 5 ? 4 : 2;
        for (int line = ci->sfb_offset[b]; line < ci->sfb_offset[b+1]; line += size) {
            if (pos >= ci->datacnt) return -1;
            ++pos;
            while (pos < ci->datacnt && (ci->s[pos] & HUFF_CONTINUATION)) ++pos;
        }
    }
    if (pos != ci->datacnt) return -1;
    first[ci->sfbn] = pos;
    for (unsigned pass = 0; pass < sizeof(drm_order); ++pass) {
        for (int b = 0; b < ci->sfbn; ++b) {
            unsigned cb = ci->book[b];
            if (!drm_match(drm_order[pass], cb)) continue;
            for (int i = first[b]; i < first[b+1]; ) {
                uint64_t bits = 0;
                unsigned len = 0;
                do {
                    uint32_t piece = ci->s[i++];
                    unsigned n = (piece & ~HUFF_CONTINUATION) >> 24;
                    bits = (bits << n) | (piece & 0xffffff);
                    len += n;
                } while (i < first[b+1] && (ci->s[i] & HUFF_CONTINUATION));
                if (!len || len > drm_max_bits[cb] || sp->count >= 480) return -1;
                sp->words[sp->count++] = (DrmCode){bits, len, cb};
                sp->length += len;
                if (len > sp->longest) sp->longest = len;
            }
        }
    }
    return 0;
}

static int DrmPack(DrmSpectrum *sp, BitStream *bs)
{
    DrmSegment seg[480];
    unsigned ns = 0, pos = 0;
    if (!sp->count) return 0;
    if (bs->currentBit + sp->length > bs->size * 8) return -1;
    while (ns < sp->count) {
        unsigned width = drm_max_bits[sp->words[ns].book];
        if (width > sp->longest) width = sp->longest;
        if (pos + width > sp->length) break;
        seg[ns++] = (DrmSegment){pos, pos + width};
        pos += width;
    }
    if (!ns) return -1;
    seg[ns-1].hi = sp->length;

    /* Primary codewords start at the left of each segment. Subsequent
     * sets alternate ends and rotate unfinished words to the next segment. */
    for (unsigned first = 0, set = 0; first < sp->count; first += ns, ++set) {
        unsigned size = sp->count-first < ns ? sp->count-first : ns;
        unsigned pending = size;
        for (unsigned trial = 0; pending && trial < ns; ++trial) {
            for (unsigned i = 0; i < size; ++i) {
                DrmSegment *s = &seg[(i+trial)%ns];
                DrmCode *w = &sp->words[first+i];
                if (!w->len) continue;
                while (w->len && s->lo < s->hi) {
                    unsigned dst = bs->currentBit + ((set & 1) ? --s->hi : s->lo++);
                    bs->data[dst/8] |= ((w->bits >> --w->len) & 1) << (7-dst%8);
                }
                if (!w->len) --pending;
            }
        }
        if (pending) return -1;
    }
    bs->currentBit += sp->length;
    return 0;
}

static int WriteDrmFrame(CoderInfo *ci, AACElement *el, unsigned channels, BitStream *bs)
{
    DrmSpectrum sp[2];
    for (unsigned c = 0; c < channels; ++c)
        if (DrmCollect(&sp[c], &ci[c]) < 0) return -1;

    PutBit(bs, 0, 8); /* CRC */
    PutBit(bs, 0, 4); /* reserved, long window, sine */
    PutBit(bs, ci->sfbn, 6);
    if (channels == 2) {
        bool ms = el->common_window && MsMaskPresent(el, ci->sfbn);
        PutBit(bs, ms, 2);
        if (ms)
            for (int i = 0; i < ci->sfbn; ++i)
                PutBit(bs, !!(el->msInfo.flags[i] & BAND_MS), 1);
    }
    for (unsigned c = 0; c < channels; ++c) {
        PutBit(bs, ci[c].tnsInfo.tnsDataPresent, 1);
        PutBit(bs, 0, 1); /* LTP */
        PutBit(bs, ci[c].global_gain, 8);
        writebooks(&ci[c], bs, 1);
        writesf(&ci[c], bs);
        PutBit(bs, sp[c].length, 14);
        PutBit(bs, sp[c].longest, 6);
    }
    for (unsigned c = 0; c < channels; ++c)
        WriteTns(bs, &ci[c].tnsInfo);
    bs->data[0] = drm_crc8(bs->data + 1, bs->currentBit - 8);
    for (unsigned c = 0; c < channels; ++c)
        if (DrmPack(&sp[c], bs) < 0) return -1;
    return (int)bs->currentBit;
}

static int WriteICS(BitStream *bs, CoderInfo *coder, bool commonWindow)
{
    PutBit(bs, coder->global_gain, LEN_GLOB_GAIN);
    int bits = LEN_GLOB_GAIN;

    if (!commonWindow) bits += WriteICSInfo(bs, coder);

    bits += writebooks(coder, bs, 0);
    bits += writesf(coder, bs);

    PutBit(bs, 0, LEN_PULSE_PRES);
    bits += LEN_PULSE_PRES;

    TnsInfo *tns = &coder->tnsInfo;
    PutBit(bs, tns->tnsDataPresent, LEN_TNS_PRES);
    bits += LEN_TNS_PRES;

    bits += WriteTns(bs, tns);

    PutBit(bs, 0, LEN_GAIN_PRES);
    bits += LEN_GAIN_PRES;

    BitAccumulator acc = {0};
    AccumBegin(&acc, bs);
    for (int i = 0; i < coder->datacnt; i++) {
        int len = (coder->s[i] & ~HUFF_CONTINUATION) >> 24;
        if (len > 0) {
            AccumPutBits(&acc, coder->s[i] & 0xffffff, len);
            bits += len;
        }
    }
    AccumEnd(&acc);

    return bits;
}

int WriteElement(BitStream *bs, AACElement *elem, CoderInfo *coder)
{
    PutBit(bs, elem->type, LEN_SE_ID);
    PutBit(bs, elem->tag, LEN_TAG);
    int bits = LEN_SE_ID + LEN_TAG;

    switch (elem->type) {
        case ID_SCE:
#if MAX_CHANNELS >= 6
        case ID_LFE:
#endif
            bits += WriteICS(bs, &coder[elem->channels[0]], false);
            break;

        case ID_CPE:
            PutBit(bs, elem->common_window, LEN_COM_WIN);
            bits += LEN_COM_WIN;

            if (elem->common_window) {
                bits += WriteICSInfo(bs, &coder[elem->channels[0]]);
                /* The quantizer can revert M/S bands (e.g. to PNS) after the
                 * stereo decision, so signal the mask only if a band still uses it. */
                int n = coder[elem->channels[0]].groups.n * coder[elem->channels[0]].sfbn;
                const uint8_t *flags = elem->msInfo.flags;
                const CoderInfo *cl = &coder[elem->channels[0]], *cr = &coder[elem->channels[1]];
                bool msPresent = MsMaskPresent(elem, n);
                PutBit(bs, msPresent, LEN_MASK_PRES);
                bits += LEN_MASK_PRES;
                if (msPresent) {
                    for (int i = 0; i < n; i++) PutBit(bs, (flags[i] & BAND_MS) || SharedNoise(elem, cl, cr, i), LEN_MASK);
                    bits += n * LEN_MASK;
                }
            }
            bits += WriteICS(bs, &coder[elem->channels[0]], elem->common_window);
            bits += WriteICS(bs, &coder[elem->channels[1]], elem->common_window);
            break;
        default: break;
    }
    return bits;
}

#if MAX_CHANNELS >= 4
/* The in-band PCE: element id, body, byte alignment and an empty comment.
 * Eight channels list two back CPEs, the common rear-surround convention: the
 * first carries sides, the second rears. Configuration 7 would instead declare
 * 7.1 wide. 7.0 lists a side and a back CPE, as AudioToolbox does not open it
 * with two back CPEs. A 6.1 side pair is listed as back, as a 5.1 one is,
 * since that is the 6.1 decoders handle. The images list the pairs of each
 * layout, front first; only the sampling frequency index varies, so it is
 * patched into byte 1. Each row ends with the bit length of its body. */
int BuildPCE(uint8_t pce[PCE_ADTS_BYTES], int sampleRateIdx, int layout)
{
    static const uint8_t images[][PCE_ADTS_BYTES + 1] = {
#if MAX_CHANNELS >= 8
        { 0xa0, 0x81, 0x01, 0x20, 0x00, 0x21, 0x19, 0x00, 0x00, 58 },   /* 7.1, by count */
#endif
        { 0xa0, 0x80, 0x80, 0x80, 0x04, 0x22, 0x00, 0x00, 0x00, 44 },   /* quad */
#if MAX_CHANNELS >= 6
        { 0xa0, 0x81, 0x01, 0x00, 0x00, 0x21, 0x10, 0x80, 0x00, 54 },   /* hexagonal */
        { 0xa0, 0x81, 0x08, 0x80, 0x00, 0x21, 0x10, 0x80, 0x00, 54 },   /* 6.0: back centre, side pair */
#endif
#if MAX_CHANNELS >= 7
        { 0xa0, 0x81, 0x01, 0x20, 0x00, 0x21, 0x10, 0x80, 0x00, 58 },   /* 6.1 back */
        { 0xa0, 0x81, 0x01, 0x20, 0x00, 0x21, 0x10, 0x80, 0x00, 58 },   /* 6.1, side pair as back */
        { 0xa0, 0x81, 0x08, 0x80, 0x00, 0x21, 0x19, 0x00, 0x00, 54 },   /* 7.0: side and back pairs */
#endif
    };
#if MAX_CHANNELS >= 8
    /* Row 0 is eight channels; LAYOUT_QUAD is 2, so layout - 1 skips the WAV value. */
    const uint8_t *image = images[layout >= LAYOUT_QUAD ? layout - 1 : 0];
#else
    const uint8_t *image = images[layout - LAYOUT_QUAD];
#endif
    memcpy(pce, image, PCE_ADTS_BYTES);
    pce[1] |= (uint8_t)(sampleRateIdx << 3);
    return image[PCE_ADTS_BYTES];
}
#endif

static int WriteAACFillBits(BitStream *bs, int numBits)
{
    int left = numBits;
    while (left >= (LEN_SE_ID + 4)) {
        PutBit(bs, ID_FIL, LEN_SE_ID);
        left -= LEN_SE_ID;
        int bc = (left / 8 < 15) ? (left / 8) : 15;
        PutBit(bs, bc, 4);
        left -= 4;
        if (bc == 15) {
            int esc = (left / 8 - 14 < 255) ? (left / 8 - 14) : 255;
            PutBit(bs, esc, 8);
            left -= 8;
            bc = 14 + esc;
        }
        for (int i = 0; i < bc; i++) PutBit(bs, 0, 8);
        left -= bc * 8;
    }
    return left;
}

static int BuildFrame(struct faacEncStruct *hEncoder, CoderInfo *coder, AACElement *elems, int nElems, BitStream *bs)
{
    int bits = 0;
    if (hEncoder->config.outputFormat == 1) {
        /* Reserve the header; PatchADTSHeader fills it once the size is known. */
        bits = ADTS_HEADER_SIZE * 8;
        bs->currentBit += bits;
    }
#if MAX_CHANNELS >= 4
    /* The PCE must open the raw_data_block while the bitstream is still byte
     * aligned, or the memcpy below corrupts it. */
    if (hEncoder->config.outputFormat == 1 && hEncoder->pceBodyBits
        && ((hEncoder->frameNum - LOOKAHEAD_DEPTH - 1) & (PCE_REPEAT_FRAMES - 1)) == 0) {
        /* Shorter images are zero padded, and the frame still has to hold the
         * elements after the PCE, so copying the full width is harmless and
         * compiles to fixed moves. */
        if (bs->data)
            memcpy(bs->data + (bs->currentBit >> 3), hEncoder->pce, PCE_ADTS_BYTES);
        /* Element id, body, byte alignment and the empty comment. */
        int pceBits = ((LEN_SE_ID + hEncoder->pceBodyBits + 7) & ~7) + 8;
        bs->currentBit += (uint32_t)pceBits;
        bits += pceBits;
    }
#endif
    /* SBR follows each SCE/CPE in a fill element; rate control charges only
     * the core, so its total is kept aside. */
    int sbrBits = 0;
    for (int i = 0; i < nElems; i++) {
        bits += WriteElement(bs, &elems[i], coder);
        sbrBits += SbrContextGetBits(hEncoder->sbrContext, bs,
                                     &elems[i], (int)hEncoder->config.aacObjectType);
    }
#if FAAC_ENCODER_DRC
    /* After the audio: Ittiam's decoder loses sync when a frame starts with it. */
    if (hEncoder->drcInfo.enabled)
        bits += DrcGetBits(&hEncoder->drcInfo, bs);
#endif
    hEncoder->rc.sbrBits = sbrBits;
    bits += sbrBits;
    int f = (bits < (8 - LEN_SE_ID)) ? (8 - LEN_SE_ID - bits) : 0;
    f += 6;

    /* Stuff to the reservoir floor; only the end marker still follows. */
    hEncoder->rc.stuffedBits = 0;
    if (hEncoder->rc.resMinBits > 0) {
        int hdr = (hEncoder->config.outputFormat == 1) ? ADTS_HEADER_SIZE * 8 : 0;
        int need = hEncoder->rc.resMinBits - (bits - hdr + LEN_SE_ID);
        if (need > 0) {
            /* A fill element takes 7 bits and whole bytes, so up to 6 bits stay
             * unwritten; never land under the floor. */
            f = need + 6;
            hEncoder->rc.stuffedBits = need;
        }
    }
    bits += (f - WriteAACFillBits(bs, f));

    PutBit(bs, ID_END, LEN_SE_ID);
    bits += LEN_SE_ID;
    int pad = (8 - (bits & 7)) & 7;
    for (int i = 0; i < pad; i++) PutBit(bs, 0, 1);
    return bits + pad;
}

/* Fill the seven reserved ADTS bytes once the frame length is known.
 * The profile is LC, including for HE-AAC's core; SBR is in its fill elements.
 * buffer_fullness is the reservoir
 * after this frame in 32-bit words (ISO/IEC 13818-7 6.2.2); 0x7FF = none. */
static void PatchADTSHeader(struct faacEncStruct *hEncoder, BitStream *bs, int frameBytes)
{
    if (hEncoder->config.outputFormat == 1 && bs->data) {
        int fullness = 0x7FF;
        if (hEncoder->rc.resMean)
            fullness = RateControlReservoirAfter(&hEncoder->rc, (frameBytes - ADTS_HEADER_SIZE) * 8) >> 5;
        bs->data[0] = 0xFF;
        bs->data[1] = 0xF0 | (hEncoder->config.mpegVersion << 3) | 1;
        bs->data[2] = ((LOW - 1) << 6) | (hEncoder->sampleRateIdx << 2) | (CHANNEL_CONFIG(hEncoder) >> 2);
        bs->data[3] = ((CHANNEL_CONFIG(hEncoder) & 3) << 6) | (frameBytes >> 11);
        bs->data[4] = (frameBytes >> 3) & 0xFF;
        bs->data[5] = ((frameBytes & 7) << 5) | (fullness >> 6);
        bs->data[6] = (fullness & 0x3F) << 2;
    }
}

/* Core and SBR have independent CRCs. The extension grows backwards
 * from the last byte, leaving alignment and any CBR fill in the middle. */
static int WriteDrmPacket(faacEncStruct *h, CoderInfo *coder, AACElement *el, BitStream *bs)
{
    unsigned obj = h->config.aacObjectType;
    int bits = WriteDrmFrame(coder, el, CoreChannels(obj, h->numChannels), bs);
    if (bits < 0) return -1;
    uint8_t extension[2048];
    h->rc.sbrBits = 0;
    if (IsSBR(obj)) {
        BitStream payload;
        InitBitStream(&payload, extension + 1, sizeof(extension) - 1);
        int n = SbrContextGetBits(h->sbrContext, &payload, el, obj);
        if (n <= 0 || (unsigned)n != payload.currentBit) return -1;
        extension[0] = drm_crc8(extension + 1, n);
        h->rc.sbrBits = n + 8;
        bits += h->rc.sbrBits;
    }
    h->rc.stuffedBits = h->rc.resMinBits > bits ? h->rc.resMinBits - bits : 0;
    bits += h->rc.stuffedBits;
    unsigned bytes = (bits + 7) / 8;
    if (bytes > bs->size) return -1;
    for (int i = 0; i < h->rc.sbrBits; ++i)
        bs->data[bytes - 1 - i/8] |= ((extension[i/8] >> (7-i%8)) & 1) << (i%8);
    bs->currentBit = bytes * 8;
    return bits;
}

int WriteBitstream(struct faacEncStruct *hEncoder, CoderInfo *coder, AACElement *elems, int nElems, BitStream *bs)
{
    bs->currentBit = 0;
    int bits = hEncoder->drm ? WriteDrmPacket(hEncoder, coder, elems, bs)
                             : BuildFrame(hEncoder, coder, elems, nElems, bs);
    if (bits < 0) return -1;

    /* PutBit refuses to write past bs->size, so an oversized frame is cut
     * short, but its size is right for the caller to retry with. */
    hEncoder->usedBytes = (bits + 7) >> 3;

    PatchADTSHeader(hEncoder, bs, hEncoder->usedBytes);
    return bits;
}
