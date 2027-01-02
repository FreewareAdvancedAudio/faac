# <img src="frontend/faac.svg" alt="FAAC" width="48" height="48" align="top" /> Freeware Advanced Audio Coder

FAAC is an LGPL-licensed, dependency-free AAC encoder and decoder suite with a resampler and MP4 muxer. It targets high-throughput media pipelines and constrained devices where footprint, speed, and quality all matter.

## Key Features

- **Codecs:** MPEG-4 AAC-LC, HE-AAC v1 (SBR), HE-AAC v2 (PS), and xHE-AAC (USAC) encoding and decoding.
- **Formats:** 8 kHz to 96 kHz sample rates, mono up to 7.1 surround.
- **Rate control:** VBR, ABR, and CBR.
- **Embedded-ready:** No external dependencies; compile-time feature gating keeps binaries small.
- **Libraries:** `libfaac` (encoder), `libfaad` (decoder), `libfaar` (resampler), `libfaam` (MP4 muxer/demuxer).

## Digital Radio Mondiale (DRM) AAC

The library APIs operate on one audio frame at a time. The application handles
the DRM superframe, frame borders, text and unequal error protection. Each
codec packet starts with the frame's CRC byte followed by the AAC payload.

* For reception, check `FAAD_LIB_DRM`, set `FAAD_STREAM_DRM` in `faad_config`
  and pass the two audio parameter bytes of SDC entity type 9 to
  `faad_decoder_open`. The 960/120 transform requires `decoder-dab=true`.
  HE-AAC and HE-AAC v2 also require the corresponding SBR and PS features.
  Query the output format with `faad_decoder_get_info`. A bad core CRC
  fails decoding. A damaged SBR extension can yield core audio with
  `FAAD_FRAME_DEGRADED`.
* For transmission, check `FAAC_LIB_DRM` and set `FAAC_STREAM_DRM` in
  `faac_params`. Pass the PCM rate in `sample_rate` and choose `object_type`
  from the table below. `FAAC_OBJ_AUTO` retains LC for DRM. All profiles use
  a 960-sample core with long windows and no PNS.

| Encoder object type | Input channels | PCM rate (Hz) | Samples per channel per call | SDC core rate (Hz) |
| --- | --- | --- | --- | --- |
| `FAAC_OBJ_LC` | 1 or 2 | 12000, 24000 or 48000 | 960 | 12000, 24000 or 48000 |
| `FAAC_OBJ_HE_AAC_V1` | 1 or 2 | 24000 or 48000 | 1920 | 12000 or 24000 |
| `FAAC_OBJ_HE_AAC_V2` | 2 | 24000 or 48000 | 1920 | 12000 or 24000 |

Choose the core rate for the transmission mode. Modes A–D use 12 or
24 kHz. Mode E (DRM+) uses 24 or 48 kHz. A 48 kHz core requires AAC-LC
without SBR (SDC type 9 rate code `101`). At that rate, assemble ten
960-sample frames per 200 ms audio superframe. HE-AAC at 48 kHz PCM
still signals a 24 kHz core.

HE-AAC v1 requires `encoder-sbr` (on by default). For HE-AAC v2, also
enable `-Dencoder-ps=true`. Pass both interleaved channels for PS. The
encoder generates a mono core and stereo parameters. Check the return
value of `faac_encoder_open` and query `faac_encoder_get_info` for frame
length, priming delay and output buffer size.

`faac_encoder_asc` returns the two SDC type 9 audio bytes, including the
SBR and PS signalling. Set the service text flag when muxing. The frame
budget includes the leading core CRC and, for HE-AAC, the second CRC and
extension packed backwards from the end of the frame. When padding the last
frame of a superframe, call `faac_encoder_get_info` after encoding and move
the final `drm_sbr_bits` bits to the new end. The core and SBR can share a
byte. Insert zero bits between them, preserving both CRCs. Use
`peak_bit_rate` to budget the whole packet. At very low rates, leave
room for mandatory side information even on frames with no spectral data.
Below 40 bytes per frame at the target rate, DRM uses a single SBR envelope.
PS then uses intensity cues with grouped upper bands and omits the optional
phase and coherence parameters to leave more room for the audio core.

Run `meson test -C build test_unit_faad_drm test_integration_drm_roundtrip`
to check independent frame vectors and the enabled profiles at both rates.
The PS test requires both encoder and decoder PS support.

## Command-line Tools

- **`faac`**: Encodes WAV/PCM to AAC (ADTS or MP4/M4A) with automatic gapless metadata injection.
- **`faad`**: Decodes ADTS or MP4/M4A AAC to WAV/PCM, supporting downmixing and `stdin`/`stdout` piping.
- **`faar`**: Resamples WAV/PCM streams with adjustable quality tiers and optional PCM dithering.
- **`faam`**: Muxes, demuxes, and tags MP4/M4A/M4B containers in-place (including H.264/H.265 video tracks).

> **Important:** The use of this software may require the payment of patent royalties. You need to consider this issue before you start building derivative works. We are not warranting or indemnifying you in any way for patent royalties! **YOU ARE SOLELY RESPONSIBLE FOR YOUR OWN ACTIONS!**

## Usage

```sh
faac input.wav -o output.m4a          # encode PCM to AAC in MP4
faad output.m4a -o decoded.wav        # decode AAC to PCM
faad -i output.m4a                    # show stream information
faar -r 48000 in_96k.wav out_48k.wav  # resample to 48 kHz
faam -i output.aac -o output.m4a      # mux ADTS into MP4
faam tag output.m4a --title Song      # edit tags in place
```

## Build

Install Meson and Ninja, then build and install the suite:

```sh
meson setup build
meson compile -C build
meson test -C build --print-errorlogs
meson install -C build
```

How the tests are organised, and how to run them on other architectures, is in
[tests/README.md](tests/README.md).

### Build options

| Option | Default | Description |
|--------|---------|-------------|
| `const-tables` | false | Store the lookup tables of `libfaac` and `libfaad` as constant data instead of computing them at the first open: about 20 to 60 KB less static RAM per library for about as much more flash |
| `decoder` | true | Build `libfaad` and the `faad` frontend |
| `decoder-dab` | true | Digital Audio Broadcasting (960/120 frame length) support in `libfaad` |
| `decoder-downmix` | true | Downmixing in `libfaad` (`--downmix`), also of streams with more channels than `max-channels` |
| `decoder-drc` | true | Dynamic range control for AAC in `libfaad` |
| `decoder-ps` | true | Parametric Stereo (HE-AAC v2) support in `libfaad`; needs `decoder-sbr` |
| `decoder-sbr` | true | Spectral Band Replication (HE-AAC v1) support in `libfaad` |
| `decoder-unidrc` | true | Dynamic range control (MPEG-D DRC) for xHE-AAC in `libfaad`; needs `decoder-usac` |
| `decoder-usac` | true | xHE-AAC (USAC) support in `libfaad` |
| `encoder` | true | Build `libfaac` and the `faac` frontend |
| `encoder-drc` | true | Dynamic range control metadata for AAC in `libfaac` (`--drc`) |
| `encoder-ps` | false | Enable HE-AAC v2 Parametric Stereo encoding; needs `encoder-sbr` |
| `encoder-sbr` | true | Spectral Band Replication (HE-AAC v1) support in `libfaac`; false builds an encoder without HE-AAC |
| `encoder-unidrc` | true | Dynamic range control metadata for xHE-AAC in `libfaac` (`--drc`); needs `encoder-usac` |
| `encoder-usac` | false | Enable xHE-AAC (USAC) encoding |
| `frontend` | true | Build the command-line tools |
| `frontend-static` | false | Link the frontend executables to the static libraries |
| `max-channels` | 8 | Maximum number of channels (1-8). A lower limit saves RAM; `libfaad` can still mix wider streams down to it, see `decoder-downmix` |
| `muxer` | true | Build the `faam` command-line tool (`libfaam` is always built) |
| `muxer-chapters` | true | `libfaam`: writing, updating and reading chapters |
| `muxer-fragmented` | true | `libfaam`: fragmented MP4 recording and demuxing |
| `muxer-video` | true | `libfaam`: H.264/H.265 video tracks |
| `resampler` | true | Build the `faar` command-line tool (`libfaar` is always built) |
| `resampler-float` | false | Use the float-only resampler engine for FPU-less targets; the default mixed build uses double at High quality |
| `sbr-decimation` | 1 | Encoder Spectral Band Replication analysis density (1 = full quality, up to 8 = faster) |
| `stats` | false | End-of-stream diagnostics on stderr (instrumentation only) |
| `test-timeout-multiplier` | 0 | Scale every test time limit; 0 picks 1 on fast little-endian CPUs and 10 on other, emulated or GNU/Hurd targets |

## Library APIs

Applications can link the component libraries directly. Their public C APIs,
build instructions, and usage details are documented here:

- [FAAC encoder API](docs/libfaac.md)
- [FAAD decoder API](docs/libfaad.md)
- [FAAR resampler API](docs/libfaar.md)
- [FAAM MP4 muxer and demuxer API](docs/libfaam.md)

## Copyrights

FAAC, FAAD, FAAR and FAAM are free software, licensed under the GNU Lesser General Public License (LGPL), version 2.1 or later:

```
FAAC - Freeware Advanced Audio Coder
Copyright (C) 1999-2001, Menno Bakker
Copyright (C) 2002-2017, Krzysztof Nikiel
Copyright (C) 2004, Dan Villiom P. Christiansen
Copyright (C) 2005-2026, Fabian Greffrath
Copyright (C) 2026, Nils Schimmelmann

This library is free software; you can redistribute it and/or
modify it under the terms of the GNU Lesser General Public
License as published by the Free Software Foundation; either
version 2.1 of the License, or (at your option) any later version.

This library is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
Lesser General Public License for more details.
```
