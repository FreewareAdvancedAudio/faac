# Constant lookup tables

FAAD uses checked-in `static const` dequantizer, Huffman, intensity-stereo,
IMDCT/window, FFT, SBR QMF and PS tables in every build. No generator runs in a
normal build. There is no table-selection option or extra compiler definition.
The public headers, exported APIs and decoder allocation layouts are unchanged.

```sh
meson setup build
meson compile -C build
meson test -C build --print-errorlogs
```

Existing feature options still apply: `decoder-dab`, `decoder-sbr`, `decoder-ps`
and `max-channels` (1 through 8). Direct builds keep using `FAAD_DISABLE_DAB`,
`FAAD_DISABLE_SBR`, `FAAD_DISABLE_PS` and `MAX_CHANNELS` as before. DAB windows
and DCT-IV rotations for 960/120 samples are guarded out when DAB is disabled.
The FFT stream conditionally includes its 32-point prefix; the 64/512-point
slices follow it, so their offsets match each configuration. The 60/480-point
prime-factor transforms need no other generated coefficients. Shared FFT
consumers (the encoder and FFT tests) also use const tables; `fft_init()` remains
a no-op for source compatibility.

SBR tables are included inside its existing feature guard. PS tables include
hybrid filters, fractional-delay rotations, both IID/ICC mixing matrices and
the two fixed band-remapping maps, inside the existing PS guard. PS is also
excluded by Meson for SBR-disabled and mono-only builds. SBR frequency tables
derived from stream headers, PS frame parameters, overlap and decoder history
remain mutable. There are no process-global decoder table initialization loops
or once-locks left. Per-decoder allocation and history initialization still run.

## Reproducible maintenance generation

```sh
python3 tools/faad3/regenerate_tables.py --check
python3 tools/faad3/regenerate_tables.py
```

`HOSTCC` selects a runnable host C compiler. The generator compiles only the
frozen runtime initializer snapshot in `tools/faad3/runtime_tables.h`, local
headers and `common/sbr_tables.c`. It neither links an installed FAAD library
nor retrieves sources from the network. The snapshot preserves the initializer
formulas and operation order from revision `51655ef` (FAAC 3.1.2).

Reproducibility uses a **pinned reference environment and output digest lock**,
not a claim that every libm rounds identically. `tools/faad3/reference.json`
records the reference compiler, architecture, glibc release and libm SHA-256,
and SHA-256 of every complete generated source file. The reference is x86-64
Linux, Clang 23.1.8, Ubuntu glibc 2.43-2ubuntu2.9, IEEE binary32/binary64,
round-to-nearest ties-to-even. Generation disables fast math, contraction and
compiler math builtins. Hex literals then preserve these canonical binary32
values, including signed zeros, in target builds.

Other compilers/hosts are usable if they produce the same bytes. All seven
output digests must match before **any** file is written. A different libm or
floating-point evaluation model may fail this check; use the pinned environment
to reproduce the reference. This approach intentionally does not provide
portable software transcendental functions. Updating the reference is an
explicit maintenance change: review initializer changes, regenerate in the
recorded environment, update the digest lock and repeat table/PCM comparisons.
Do not update digests merely to accept the local libm's rounding. The original
non-DAB tables retain their exact values; all new tables match that revision's
runtime generation in the reference environment. An old runtime build on a
different libm can differ numerically; the new target builds use the canonical
values regardless of target libm.

## Memory and initialization

These are shared **per-process** tables, not allocations made for every decoder.
On the measured ABI (4-byte float; 4-byte padded Huffman subtree descriptor),
the table payload is:

| Data | Bytes |
| --- | ---: |
| LC dequantizer, Huffman, stereo, 1024/128 IMDCT and FFT | 34,328 |
| Additional DAB windows/DCT-IV and FFT prefix | 13,200 |
| Fixed SBR QMF tables | 4,096 |
| Fixed PS tables, including band maps | 16,876 |
| All features | 68,500 |

Const qualification permits ROM/flash/read-only mapping instead of writable
static storage. Padding, constant folding, linker garbage collection and target
memory mapping affect actual results. For the measured x86-64 shared library
(release, LTO disabled, DAB/SBR/PS on, 8 channels), `.bss` decreases by 68,559
bytes, `.rodata` increases by 65,728 bytes and `.text` decreases by 18,960 bytes.
The unstripped file grows by 44,656 bytes. The compiler folds some SBR analysis
constants into instructions; removed generation-only descriptors also affect
these totals. These measurements use the original FAAC 3.1.2 baseline
`fdfc7da`; see [validation details](VALIDATION.md).

Decoder instance sizes and allocation counts are unchanged. The change removes
first-use computation and writes for these tables, including Huffman expansion,
transcendental evaluation, KBD accumulation and PS map construction. No startup
latency or throughput benchmark was performed. Cache/flash behavior depends on
the target; these memory results do not imply universal performance gains.
