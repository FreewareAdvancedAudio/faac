# Static-table validation

## Verification on upstream master

The single static-table commit is based directly on upstream master
`5256f9440ae4c5117119bdd6ed2d58c91ed69679`. Rebasing applied cleanly and
preserved upstream's SBR smoothing, grid and downsampled-output changes.
The rebased native build passes **190/190** tests (shared and static libraries,
encoder PS enabled, LTO off). Canonical generation still passes `--check`.

A fresh runtime build of that upstream revision was compared using:

```sh
python3 tools/faad3/compare_baseline.py /path/to/upstream-5256f94 /tmp/upstream-runtime-build /tmp/rebased-const-build
```

All seven table groups match exactly. Nonzero 1024/960 window PCM matches for
19,840 float samples; LC, HE-AAC v1 and HE-AAC v2 each match for 48,000 float
samples. This compares the rebased implementation against current upstream,
rather than attributing intentional upstream decoder changes to the tables.

The remaining sections record the original release-baseline validation.
Their memory, sanitizer and cross-build measurements predate the rebase;
those configurations were not all rerun against `5256f94`.

## Original release-baseline validation

Baseline: `51655ef50678e441d2b4dc23f2bce0ee4899ae66` with its default runtime
initializers, on `fdfc7da` (FAAC 3.1.2). Work was confined to this repository.
No parent application or other submodule was changed. Only repository-generated
synthetic signals and hand-built AAC access units were used.

## Reproduce native comparison

With the baseline extracted into a separate source directory:

```sh
meson setup /tmp/faad-runtime /path/to/baseline -Dencoder-ps=true -Db_lto=false
meson setup /tmp/faad-const -Dencoder-ps=true -Db_lto=false
meson compile -C /tmp/faad-runtime
meson compile -C /tmp/faad-const
python3 tools/faad3/regenerate_tables.py --check
python3 tools/faad3/compare_baseline.py /path/to/baseline /tmp/faad-runtime /tmp/faad-const
meson test -C /tmp/faad-const --print-errorlogs
```

`compare_baseline.py` is an optional Linux/ELF maintenance tool, not a build
step. It compiles the original baseline source initializers directly, rather
than using the frozen maintenance snapshot for both sides. Its only library
inputs are the two explicitly supplied local builds. Use it on the recorded
reference environment when requiring byte-identical table generation.

Results on x86-64 Linux / Clang 23.1.8 / glibc 2.43:

* All seven complete generated table files match runtime initialization exactly,
  including Huffman entries, PS band maps, signed zero and DAB FFT layout.
  There are no numerical table differences to explain on this host.
* Non-DAB values in the initial patch are unchanged.
* 19,840 float PCM samples match exactly for nonzero synthetic mono LC frames:
  1024 and 960 samples, sine and KBD shapes (including shape changes), long,
  start, eight-short and stop sequences. The new `test_unit_faad_windows` also
  verifies frame sizes, nonzero output and absence of concealment.
* A half-second synthetic stereo signal at 48 kHz is encoded once per profile
  with the baseline encoder, then decoded by both libraries. AAC-LC, HE-AAC v1
  and HE-AAC v2 each produce 48,000 identical float PCM samples. No external
  recording was needed.
* All eight exported dynamic symbols and their symbol versions are identical.
  Public struct-layout, short-enum API, link and allocation checks pass. The
  per-decoder data structures and allocation paths were not changed.

This is not an exhaustive AAC conformance test. There was no authorized DAB
broadcast recording or 960-sample HE-AAC v1/v2 fixture available: DAB PCM parity
uses synthetic nonzero 960/120 LC transforms, while HE-AAC parity uses 1024
core samples. Existing synthetic SBR/PS unit, integration and fuzz-replay tests
also run.

## Builds and tests

The full native runtime baseline passes **186/186** tests. The corresponding
const build, including the new window test, passes **187/187** tests.
An initial failure in both trees came from the installed FFmpeg omitting its
AAC/ADTS demuxer. After the user rebuilt FFmpeg with `aac,wav` demuxers and
the native AAC encoder, both full suites passed, including optional metadata
encoding checks.

Representative configurations (all compile checked-in tables directly):

| Configuration | Validation |
| --- | --- |
| Full DAB/SBR/PS, 8 channels, encoder PS enabled, shared + static, LTO off | 187/187; allocation, ABI, integration and fuzz replay included |
| Encoder only, LC, 2 channels, decoder/frontends off, LTO on | 113 tests pass |
| Default options, including LTO on and encoder PS off | 69 decoder/FFT/ABI/link/symbol checks pass |
| DAB off, SBR off, PS off, 1 channel | 100 tests pass |
| DAB off, SBR on, PS off, 2 channels | 104 pass, 1 skipped; final decoder/FFT/ABI/link checks pass |
| DAB on, SBR off, PS requested on, 6 channels | PS correctly excluded; 99 tests pass; final focused checks pass |
| DAB on, SBR/PS on, 3 channels | 106 tests pass; final focused checks pass |

Feature guards were checked both in builds and in symbols: disabled DAB omits
the 1920/240 windows, 960/120 DCT coefficients and 240-byte FFT prefix; disabled
SBR/PS omit their table objects. The encoder uses the same const FFT source,
including encoder-only builds. No separate runtime FFT-table branch was retained for the encoder.

Sanitizers use `-Db_sanitize=address,undefined -Db_lto=false -Db_lundef=false`
and `ASAN_OPTIONS=detect_leaks=0`. The initial full run passes 183/185 tests
with no ASan/UBSan diagnostics; after the FFmpeg correction, the frontend and
new window test both pass on rerun, leaving **184/185** checks passing across
those runs. The sole remaining failure is the archive symbol-collision checker,
which flags the sanitizer-generated `___asan_globals_registered` symbol in each
archive. All sanitizer executable tests pass; the normal archive collision
check also passes. LeakSanitizer cannot run in the sandbox because its tracing
is restricted. Allocation-interception tests are intentionally excluded by the
existing build rules under sanitizers and pass in the normal build.

Cross builds use Clang with the available GNU sysroot and QEMU user emulation:
ARMv7 hard-float Cortex-A9/NEON and AArch64 Cortex-A76, DAB/SBR/PS and encoder
PS enabled, static + shared libraries, frontends disabled, LTO off. ARMv7
passes 148/148 tests, followed by 55/55 final decoder/FFT/ABI/link checks
including the added window test. AArch64 passes 149/149 tests including that
test. Additional DAB-disabled FFT executables pass on both architectures;
their twiddle objects contain 4,584 read-only bytes instead of 4,824. The FFT
unit test covers 32, 64, 512, 60 and 480 points against a direct DFT. Independently
compiled baseline runtime initializers under both emulators produce identical
binary32 values for all floating tables (zero changed entries, maximum ULP
change zero); Huffman entries and PS maps also match byte for byte. This does
not establish that every other libm will agree. MSVC, big-endian targets and
native ARM hardware were not available for this validation.

## Memory measurements

These measurements compare the same x86-64 release configuration, LTO off,
all decoder features, 8 channels, encoder PS on. Counts are bytes from ELF
section headers and unstripped file sizes; they are not physical flash/RAM
measurements on an embedded board.

| Item | Runtime | Const | Change |
| --- | ---: | ---: | ---: |
| `.bss` | 68,632 | 73 | -68,559 |
| `.data` | 8 | 8 | 0 |
| `.data.rel.ro` (read-only after relocation) | 1,280 | 1,184 | -96 |
| `.rodata` | 16,636 | 82,364 | +65,728 |
| `.text` | 162,396 | 143,436 | -18,960 |
| Unstripped shared-library file | 209,056 | 253,712 | +44,656 |

The declared table payload is 68,500 bytes with every feature, or 34,328 bytes
for LC without DAB/SBR/PS. Section deltas also include alignment, removal of
initializer-only descriptors, the decoder once-lock, and compiler folding of
some const SBR coefficients into instructions. All converted symbols that
remain as objects change from writable `b` to read-only `r` in `nm` output.

A separate LC-only mono build (DAB/SBR/PS off, LTO off) changes `.bss`
from 34,424 to 73 bytes, `.rodata` from 7,068 to 38,156 bytes, `.text`
from 55,832 to 49,592 bytes, and the unstripped file from 80,344 to 104,592
bytes.

These tables were shared per process before the change, so the saving is not
multiplied by decoder count. Decoder instance allocation sizes and counts are
unchanged. First-use table computation and synchronization are removed;
stream-dependent initialization and history clearing remain. No latency,
throughput, cache behavior or target-board power benchmark was performed.
