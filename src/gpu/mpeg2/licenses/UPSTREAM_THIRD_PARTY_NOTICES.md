# Third-party code and reference tools

## FFglitch / FFmpeg 0.10.2 source

Upstream: [FFglitch](https://ffglitch.org/) and
[ffglitch-core, ffedit-0.10](https://github.com/ramiropolla/ffglitch-core/tree/ffedit-0.10).

Official source archive:
[ffglitch-0.10.2.tar.xz](https://ffglitch.org/pub/src/ffglitch-0.10.2.tar.xz)

SHA-256:
`7aecbbd4ce1b042846e43038be8b4cab16616505279d5310d33d16aa425ba46e`

The complete corresponding upstream source archive is included at
`reference/upstream/ffglitch-0.10.2.tar.xz`. The source contains its own notices,
authors, and license texts. It is retained intact; three unrelated Android
symlinks are omitted only when the build helper extracts working files.

The codec compute shaders derive integer IDCT, forward quantization, inverse
quantization, EPZS motion selection, residual-suppression decisions and motion reconstruction
arithmetic from the LGPL portions of FFmpeg/FFglitch. Their headers preserve
the relevant notices. In particular,
`simple_idct_template.c` is credited to Michael Niedermayer and acknowledges
the earlier work of Aaron Holtzman. MPEG codec files retain the original
Fabrice Bellard and Michael Niedermayer notices. Full license text is in
`LICENSE` and `licenses/COPYING.LGPLv2.1`.

The new standalone host/core code and LGPL-derived codec shader ports are
supplied under LGPL-2.1-or-later. The original IJG transform notice and the
user-supplied ISO color-source provenance are separately retained below; this
project does not replace the terms of those original files.

The earlier native reference adapters `reference/import_oracle.c`,
`reference/encoder_oracle.c`, and `reference/iso_color/adapter.cpp` are
MIT-licensed. `reference/LICENSE-MIT` applies to that adapter glue, not to the
codec libraries or the borrowed ISO implementation called by an adapter.

The included import and encoder-math oracles link actual LGPL 2.1+ codec
subsets built with GPL, version3 and nonfree options disabled. The complete
corresponding codec source archive, adapter sources, build helpers,
configuration and evidence accompany them. `reference/source_manifest.json`,
`reference/encoder_source_manifest.json`, and the encoder build receipt in
`reference/evidence` record their source and binary provenance. The live C++
core does not link either oracle or any FFmpeg/FFglitch library.

### EPZS selection and observed native encoder

`shaders/epzs_motion.comp` derives the scalar MPEG-2 motion-selection behavior
from `libavcodec/motion_est.c` and `libavcodec/motion_est_template.c` in the
included FFglitch archive. The original motion-estimation source credits
Fabrice Bellard, copyright (c) 2000, 2001, and Michael Niedermayer, copyright
(c) 2002–2004; the EPZS/template implementation is credited to Michael
Niedermayer. The related MPEG motion-code penalty tables and encoding order
come from `libavcodec/mpeg12enc.c` and `libavcodec/mpegvideo_enc.c`, which
retain the same original authors' notices. These sources are LGPL-2.1-or-later.

The port changes the storage and execution interface to GLSL buffers and a
GPU invocation that preserves native raster ordering. It retains native
candidate ordering, penalties, cache behavior, half-pixel decisions, and
integer motion statistics. The shader carries its LGPL SPDX declaration and
source attribution; the complete original source and license notices remain
in the bundled archive. `docs/EPZS_ALGORITHM.md` identifies the corresponding
native routines.

The new `reference/epzs_oracle.c` driver is explicitly LGPL-2.1-or-later. This
is separate from the MIT licensing of the earlier adapter glue listed above.
The observation changes to native translation units retain their upstream
LGPL terms. The complete corresponding source, reproducible helper
`reference/build_epzs_oracle.py`, and data adapter
`reference/epzs_reference.py` accompany the observed and unmodified native
oracle executables in `reference/bin/linux-x86_64/`.

The observed oracle adds three calls that record existing native values in
separate copies of `motion_est.c` and `mpegvideo_enc.c`. It does not replace
the search or codec arithmetic. The unmodified oracle links the same driver
against the original static libraries. Their build uses the restricted
LGPL codec configuration described above, with GPL, version3, and nonfree
options disabled. These executables are independent validation tools and are
not linked into the live GPU host library.

The following files retain the new oracle's provenance and applicable notices:

- `reference/evidence/epzs_oracle_build/observation.patch`: complete native
  observation changes, applied only to separate working copies.
- `reference/evidence/epzs_oracle_build/receipt.json` and the accompanying
  compiler logs: source, patch, driver, and binary hashes and exact commands.
- `reference/evidence/epzs_native_proof/proof.json`: observed/unmodified/official
  native stream comparisons, with commands and original fixtures beside it.
- `reference/evidence/EPZS_NATIVE_NOTES.md`: build procedure, captured data,
  and the limits of the reference profile.
- `reference/upstream/ffglitch-0.10.2.tar.xz`, `LICENSE`,
  `licenses/COPYING.LGPLv2.1`, and `reference/licenses/COPYING.LGPLv2.1`:
  corresponding upstream source and retained license text.

## Independent JPEG Group integer forward transform

**This software is based in part on the work of the Independent JPEG Group.**

`shaders/forward_dct.comp` ports the integer transform in FFglitch's
`libavcodec/jfdctint_template.c`, copyright (C) 1991–1996 Thomas G. Lane. Its
complete original permission and no-warranty notice is retained unchanged in
`reference/licenses/IJG-notice.txt`. The original source is also present in
the complete FFglitch source archive.

The GLSL port changes the buffer interface and execution model and makes
native int16 narrowing explicit. The original arithmetic constants, scaling,
rounding and attribution are retained. The other codec components keep their
own FFmpeg/FFglitch notices; this acknowledgement is specific to the forward
transform and does not replace those notices.

## ISO DataMosh color conversion

The user supplied `ISODataMosh-1.52.31-Windows-x64.zip` as existing project
source. Two original files are copied **without changes** into
`reference/iso_color` solely for native validation:

| Original Source path | Retained copy | SHA-256 |
|---|---|---|
| `src/codec/ColorConversion.cpp` | `reference/iso_color/ColorConversion.cpp` | `6d419942bf7a3b00a6e7941457f97fea604bd39e89e30d14dabdae9ef1d81754` |
| `include/ColorConversion.hpp` | `reference/iso_color/ColorConversion.hpp` | `e383d2e6d85154327aba16b1ce18141c022c6b031f31fd93d446fe03838d5bdc` |

Their provenance is recorded in `reference/iso_color/provenance.json`. The
GPU color shaders implement the same fixed-point BT.709 limited-range
conversion and alpha behavior; the copied CPU files are not linked into the
live pipeline.

The original files contain no individual SPDX or license header, and the
supplied plugin's `Source/THIRD_PARTY_NOTICES.md` states that no additional
project-wide license is introduced. Accordingly, these unmodified copies
retain the original project's existing terms; this notice does **not** label
them MIT, LGPL, or public domain. The MIT declaration on the new test adapter
applies only to that adapter.

The earlier full ISO source audit is retained as historical evidence in
`evidence/v0.2.0/preservation.json`. It records comparison of 10,719 regular
source files with the supplied plugin ZIP and separately accounts for three
unmaterialized Android/RtMidi symlink entries. That full ISO archive/source
audit was not rerun during the v0.3.0 or v0.4.0 EPZS continuations.

The current `evidence/preservation.json` has a different, explicit scope: it
freshly checks the preserved Shader Lab v0.2.0 baseline against its recorded
snapshot and retains the hashes of the two ISO color-source copies above.
The continuation used the saved Shader Lab release as its starting point; no
ISO DataMosh checkout was edited and no plugin merge was performed. Historical
full-source preservation and current baseline preservation are reported
separately.

## Official FFglitch executables

The downloaded `ffedit` and `ffgac` executables are independent reference
programs. They are not redistributed inside this project archive. The fetch
helper retrieves their official archives and verifies these observed hashes:

| Archive | SHA-256 |
|---|---|
| FFglitch 0.10.2 Linux x86-64 | `28dd39eee7d5be6d6f6b3f126e25563118eb0b47dc174941509f64f90a09bd40` |
| FFglitch 0.10.2 Windows x86-64 | `e5190462eafe9c28428d39f8392a6be93dfd6ac2d59ce08848edec79acf965ca` |

Their upstream readme and licensing apply. The project's shader renderer does
not link those executables or translate their JavaScript engine.

## Native Windows compiler runtime

The supplied standalone Windows core DLL was cross-compiled with MinGW-w64
GCC 14-posix and statically links the compiler-runtime portions used by that
build. It is a host library for the shaders, not an FFGL plugin.

`native/licenses/GCC_RUNTIME_NOTICES.txt` retains the toolchain's notice
inventory and the full GCC Runtime Library Exception 3.1. The MinGW-w64,
winpthreads and associated notices are retained in
`native/licenses/MINGW_W64_NOTICES.txt`; the referenced GPL version 3 text is
provided in `native/licenses/GPL-3.txt`. The source locations and hashes of
these notice copies are recorded in `native/licenses/provenance.json`.

The retained build and PE inspection records identify the actual compiler,
flags, exports and imported system DLLs. The Windows system libraries are
imported from the host operating system and are not redistributed. The
corresponding C++ source, headers and build scripts are included so the core
can be rebuilt with a suitable compiler. The full component license texts
govern their respective terms.

For the current v0.4.0 DLL, `evidence/native_build_windows.json` and
`evidence/native_binary_windows.json` record the new cross-build and actual
PE export/import inspection. `evidence/native_toolchain_windows.json` and its
signature log preserve the official Debian repository signatures and package
hash checks from acquisition of the same local MinGW toolchain. The retained
GCC and MinGW notice copies matched those packages byte-for-byte; the toolchain
was reused for this build. These build/inspection records do not claim Windows or
Resolume execution.

## Runtime dependencies

NumPy and Pillow are installed separately and are not bundled. The Linux GL
bootstrap calls the installed EGL/OpenGL implementation; the Windows bootstrap
calls the operating system's WGL/OpenGL interfaces. Mesa llvmpipe was used for
the recorded shader execution. None of those implementations is redistributed
as part of this source project.

The optional comparison MP4 was encoded with the environment's FFmpeg/libx264.
It is an illustrative rendering of test results; exact parity is measured on
raw YUV samples, before RGB conversion and video compression.
