#!/usr/bin/env python3
"""Regenerate canonical tables using the frozen runtime initializer (maintenance only)."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shlex
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="compare without modifying files")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[2]
    lock = json.loads((root / "tools/faad3/reference.json").read_text())
    results = {}
    with tempfile.TemporaryDirectory(prefix="faad3-tables-") as temp:
        exe = Path(temp) / "generate_tables"
        command = shlex.split(os.environ.get("HOSTCC", "cc"))
        command += ["-O2", "-std=c11", "-fno-fast-math", "-ffp-contract=off",
                    "-fno-builtin", "-include", str(root / "tools/faad3/generator_config.h")]
        command += ["-I" + str(root / path) for path in ["include", "common", "libfaad"]]
        command += [str(root / "tools/faad3/generate_tables.c"), str(root / "common/sbr_tables.c"), "-lm", "-o", str(exe)]
        subprocess.run(command, check=True)
        for group, expected in lock["sha256"].items():
            result = subprocess.check_output([str(exe), group], env=dict(os.environ, LC_ALL="C"))
            if hashlib.sha256(result).hexdigest() != expected:
                raise SystemExit(f"{group}: host initializer differs from the canonical reference; "
                                 "no files written. See libfaad/tables/README.md for the pinned environment.")
            results[group] = result
    # Check every digest before writing anything: a different libm cannot silently
    # replace the canonical constants, even on a host with the same version string.
    for group, result in results.items():
        path = root / "libfaad/tables" / f"faad3_{group}_tables.inc"
        if args.check:
            if path.read_bytes() != result:
                raise SystemExit(f"{path}: checked-in source differs from canonical generation")
        else:
            path.write_bytes(result)
    print("FAAD3 tables match canonical generation (all seven groups)")


if __name__ == "__main__":
    main()
