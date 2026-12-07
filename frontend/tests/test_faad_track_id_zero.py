# FAAD - Freeware Advanced Audio Decoder
# Copyright (C) 2026 Nils Schimmelmann
#
# This library is free software; you can redistribute it and/or
# modify it under the terms of the GNU Lesser General Public
# License as published by the Free Software Foundation; either
# version 2.1 of the License, or (at your option) any later version.
#
# This library is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
# Lesser General Public License for more details.


"""faad skips an MP4 track with ID 0 and still decodes a valid track after it.

Usage: test_faad_track_id_zero.py <faac> <faad>

ID 0 is invalid in ISO BMFF, and the demuxer API reads it as "first audio
track", so it cannot name a track. The input is a faac file whose only trak is
cloned with ID 0 ahead of the original, which decodes as the original does.
"""

import math
import os
import struct
import subprocess
import sys
import tempfile
import wave

import harness

faac, faad = map(os.path.abspath, sys.argv[1:3])


def boxes(data):
    pos = 0
    while pos < len(data):
        size, kind = struct.unpack(">I4s", data[pos:pos + 8])
        yield pos, size, kind
        pos += size


def with_ids(data, ids):
    """Rebuild the moov with one copy of its only trak per entry of ids."""
    top = list(boxes(data))
    mdat = next(p for p, _, k in top if k == b"mdat")
    moov, moov_size, _ = next(b for b in top if b[2] == b"moov")
    # Chunk offsets stay valid only while moov follows mdat.
    assert moov > mdat, "moov precedes mdat"
    body = data[moov + 8:moov + moov_size]
    traks = [b for b in boxes(body) if b[2] == b"trak"]
    assert len(traks) == 1
    pos, size, _ = traks[0]
    trak = body[pos:pos + size]
    tkhd = trak.index(b"tkhd")
    # Version 0 keeps the ID after flags and the two timestamps, version 1 after
    # 64-bit ones.
    at = tkhd + 4 + 4 + (8 if trak[tkhd + 4] == 0 else 16)
    copies = b"".join(trak[:at] + struct.pack(">I", i) + trak[at + 4:] for i in ids)
    body = body[:pos] + copies + body[pos + size:]
    return data[:moov] + struct.pack(">I4s", 8 + len(body), b"moov") + body + data[moov + moov_size:]


def decode(path, out):
    result = subprocess.run([faad, "-o", out, path], capture_output=True, text=True)
    return result.returncode, (open(out, "rb").read() if os.path.exists(out) else None)


with tempfile.TemporaryDirectory() as tmp:
    source = os.path.join(tmp, "in.wav")
    m4a = os.path.join(tmp, "in.m4a")
    with wave.open(source, "wb") as wav:
        wav.setnchannels(1)
        wav.setsampwidth(2)
        wav.setframerate(44100)
        wav.writeframes(b"".join(
            struct.pack("<h", int(12000 * math.sin(2 * math.pi * 440 * i / 44100)))
            for i in range(22050)))
    subprocess.run([faac, "--object-type", "lc", "-b", "64", "-o", m4a, source],
                   check=True, capture_output=True)
    data = open(m4a, "rb").read()

    cases = {"single": [5], "zero_then_valid": [0, 5], "valid_then_zero": [5, 0]}
    results = {}
    for name, ids in cases.items():
        path = os.path.join(tmp, name + ".m4a")
        open(path, "wb").write(with_ids(data, ids))
        results[name] = decode(path, os.path.join(tmp, name + ".wav"))

    code, reference = results["single"]
    if code or not reference:
        raise SystemExit("faad failed on the single-track reference")
    for name in ("zero_then_valid", "valid_then_zero"):
        code, pcm = results[name]
        if code or pcm != reference:
            raise SystemExit(f"{name}: faad did not decode the valid track like the reference")

    open(os.path.join(tmp, "zeros.m4a"), "wb").write(with_ids(data, [0, 0]))
    code, _ = decode(os.path.join(tmp, "zeros.m4a"), os.path.join(tmp, "zeros.wav"))
    if code == 0:
        raise SystemExit("faad decoded a file whose only tracks have ID 0")
