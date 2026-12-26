#!/usr/bin/env python3
"""Compare all tables and synthetic PCM with a built runtime baseline.

Both build directories must enable encoder PS, DAB, decoder SBR/PS, and shared
libraries. Run from any directory; see libfaad/tables/VALIDATION.md.
"""
import argparse
import os
from pathlib import Path
import shlex
import subprocess
import tempfile
import sys


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline_source", type=Path)
    parser.add_argument("baseline_build", type=Path)
    parser.add_argument("build", type=Path)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[2]
    base, old, new = (p.resolve() for p in
                      (args.baseline_source, args.baseline_build, args.build))
    cc = shlex.split(os.environ.get("HOSTCC", "cc"))
    with tempfile.TemporaryDirectory(prefix="faad3-compare-") as tmp:
        tmp = Path(tmp)
        source = (root / "tools/faad3/generate_tables.c").read_text()
        files = ["libfaad/huffman.c", "libfaad/stereo.c", "libfaad/imdct.c",
                 "common/fft.c", "libfaad/sbr.c", "libfaad/ps.c"]
        source = source.replace('#include "runtime_tables.h"',
                                '\n'.join(f'#include "{base / p}"' for p in files))
        dump = tmp / "dump.c"
        dump.write_text(source)
        exe = tmp / "dump"
        subprocess.run(cc + ["-O2", "-std=c11", "-ffp-contract=off",
                             "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
                             "-include", str(root / "tools/faad3/generator_config.h")]
                       + ["-I" + str(base / p) for p in ["include", "common", "libfaad"]]
                       + [str(dump), str(base / "common/sbr_tables.c"), "-lm", "-o", str(exe)], check=True)
        for group in ["dequant", "huffman", "stereo", "imdct", "fft", "sbr", "ps"]:
            actual = subprocess.check_output([str(exe), group], env=dict(os.environ, LC_ALL="C"))
            expected = (root / f"libfaad/tables/faad3_{group}_tables.inc").read_bytes()
            if actual != expected:
                raise SystemExit(f"{group}: runtime baseline differs on this host")
            print(group, "tables identical")
        # This API test emits nonzero long/start/short/stop PCM for both lengths
        # and both shapes. Build the same test against each shared library.
        results = []
        for label, build in [("runtime", old), ("const", new)]:
            exe = tmp / label
            subprocess.run(cc + ["-O2", "-I" + str(root / "include"),
                str(root / "libfaad/tests/test_faad_windows.c"),
                "-L" + str(build / "libfaad"), "-Wl,-rpath," + str(build / "libfaad"),
                "-lfaad3", "-o", str(exe)], check=True)
            pcm = tmp / (label + ".pcm")
            subprocess.run([str(exe), str(pcm)], check=True)
            results.append(pcm.read_bytes())
        if results[0] != results[1]:
            raise SystemExit("1024/960 window PCM differs")
        print("1024/960 windows:", len(results[0]) // 4, "float samples identical")
        sys.path.insert(0, str(root / "tests"))
        from audio_fixtures import make_wav
        wav = tmp / "signal.wav"
        make_wav(str(wav), 2, rate=48000, secs=0.5)
        for profile in ["lc", "he-v1", "he-v2"]:
            encoded = tmp / (profile + ".m4a")
            subprocess.run([str(old / "frontend/faac"), "-v0", "--profile", profile,
                "-q", "70", "-o", str(encoded), str(wav)], check=True, stdout=subprocess.DEVNULL)
            results = []
            for label, build in [("runtime", old), ("const", new)]:
                pcm = tmp / (profile + label + ".pcm")
                subprocess.run([str(build / "frontend/faad"), "-q", "-f", "raw", "-b", "32f",
                    "-o", str(pcm), str(encoded)], check=True)
                results.append(pcm.read_bytes())
            if not results[0] or results[0] != results[1]:
                raise SystemExit(profile + " PCM differs or is empty")
            print(profile, len(results[0]) // 4, "float samples identical")


if __name__ == "__main__":
    main()
