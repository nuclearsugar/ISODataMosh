# Third-party notices and source provenance

## Project licensing

The project is distributed under **GNU LGPL version 2.1 or, at your option, any later version**. The complete LGPL-2.1 text is in `LICENSE`.

The MPEG-4 reconstruction shaders adapt algorithms and constants from FFglitch/FFmpeg. Their source headers identify the upstream files and authors; the original corresponding source is included in the archive below. Original upstream notices must be retained when redistributing these components.

## FFglitch 0.10.2 / FFmpeg

- Project: https://ffglitch.org/
- Source: https://ffglitch.org/pub/src/ffglitch-0.10.2.tar.xz
- Repository: https://github.com/ramiropolla/ffglitch-core/tree/ffedit-0.10
- Included archive: `third_party/ffglitch-0.10.2.tar.xz`
- Source archive SHA-256: `7aecbbd4ce1b042846e43038be8b4cab16616505279d5310d33d16aa425ba46e`
- FFglitch copyright: Ramiro Polla and contributors.
- FFmpeg copyright: the FFmpeg developers; individual original files contain their author notices.

The native parser executables are built from the included source with the delivered hook, path-identity helper, runner and patches. GPL, version-3 and nonfree components are disabled in the minimal bridge configuration. Their original build commands, compiler versions, source hashes and final binary hashes are included in `reports/v0.1.0/build-*`. The delivered sources and build script allow rebuilding and modifying the executable and relinking its LGPL components.

The full source archive contains optional components under their own upstream terms; consult the original `LICENSE.md` and file headers. Presence in the source archive does not mean those optional components are compiled into the minimal parser bridge.

Key adapted files include `simple_idct_template.c`, `mpegvideo.c`, `mpegvideo_motion.c`, `hpeldsp.c`, `hpel_template.c` and related helpers. The independent test oracles retain selected original files and hashes under `tests/reference_mc/upstream/`.

## External reference executables

Official FFglitch 0.10.2 Linux `ffgac` and `ffedit` were used as independent reference tools. Their official distribution is GPL-enabled and includes optional dependencies. Those official executables are **not redistributed** in this project. They can be obtained directly from the [official download page](https://ffglitch.org/download/).

The downloaded Linux archive used during verification had SHA-256:

`28dd39eee7d5be6d6f6b3f126e25563118eb0b47dc174941509f64f90a09bd40`

Individual executable hashes are recorded in fixture metadata and verification reports.

## EPZS motion search and native encoder oracles

`live_epzs.comp` adapts the MPEG-4 motion-estimation algorithms in
`libavcodec/motion_est.c`, `motion_est_template.c`, `ituh263enc.c` and
`h263data.c`. Original motion-estimation copyright includes Michael
Niedermayer (2002–2004), under LGPL-2.1-or-later. The pinned complete original
source is included in `third_party/ffglitch-0.10.2.tar.xz`.

`tests/reference_epzs/` supplies source, exact instrumentation, original ISO
motion patches, rebuild tools, build manifests, and Linux/Windows observed
and unobserved native encoder helpers. Observation hooks copy decisions and
buffers without replacing the algorithm; independent byte-identical control
streams verify that instrumentation does not change encoding. GPL, version-3
and nonfree components are disabled in these minimal builds.

The ISO profile applies the unchanged user-supplied 1.52.30
`ffglitch-motion-search-bias.patch` and
`ffglitch-integer-motion-quality.patch`. The oracle exercises the original
all-inter selection branch through FFglitch's existing script interface; it
does not claim a compiled ISO plugin callback ABI or host execution.
Patch and inspected plugin-source hashes are recorded with the fixtures and
native build evidence. The plugin source and plugin binary are not modified.

The Windows oracle helpers are cross-built and PE-inspected; their reports
explicitly distinguish this from execution on Windows. Their source builder
allows recompilation and relinking against the included original source.

## Independent JPEG Group integer forward DCT

The live forward DCT shader `mp4shader/shaders/live_fdct.comp` translates
FFglitch's `ff_jpeg_fdct_islow_8`, originally the Independent JPEG Group's
integer DCT. Copyright (C) 1991-1996, Thomas G. Lane. The unchanged copyright,
no-warranty notice, permission terms and required acknowledgement are included
in `third_party/IJG-README.txt`. The original source and hashes are also retained
under `third_party/ffglitch_fdct/` and in the full FFglitch source archive.

This software is based in part on the work of the Independent JPEG Group.

Changes from the original are the GLSL compute-language translation, parallel
row/column scheduling within each block, SSBO input/output, and explicit signed
16-bit narrowing. The original integer constants, rounding and transform scale
are retained. These original IJG terms and notices continue to apply to the
derived forward DCT component.

## ISO DataMosh modifier validation snapshot

`tests/reference_live_modifiers/upstream/` contains unchanged copies of
`MoshDecoder.cpp`, `MoshDecoder.h` and `MoshControls.h` from the user-supplied
ISO DataMosh 1.52.30 source. These files provide an independent validation
oracle for the shader's coefficient modifiers. The source provenance and
SHA-256 values are recorded in the native and Windows build manifests.
No ISO DataMosh plugin source or plugin binary was modified by this project.
The test-only `AVCodecContext` declaration is an adapter for the two callback
members accessed by this source; it is not a compatible FFmpeg ABI and is never
used by the live pipeline.

## Native GPU host and Khronos headers

The standalone C++ GPU host uses unmodified official Khronos OpenGL headers.
Their sources and SHA-256 values are in `native_gpu/include/PROVENANCE.json`;
the MIT notices are retained in the headers and `native_gpu/licenses/KHRONOS-MIT.txt`.
The Windows host statically links GCC and C++ runtime components under their
runtime exception. The corresponding notices are in
`native_gpu/licenses/GCC_RUNTIME_NOTICES.txt`. Its build has no separately
required MinGW runtime DLL. Linux and Windows source/build manifests and all
host source are included under `native_gpu/`.

## Python runtime dependencies

The host uses NumPy, ModernGL, glcontext and Pillow. Pytest is used for verification. These packages are installed separately from their normal distributions and retain their respective licenses. Versions used or requested are recorded in `requirements.txt`, environment reports and the performance diagnostic. This project does not bundle a Python interpreter or graphics driver.

## Test imagery

The primary pattern corpus is generated by `mp4shader/patterns.py` using explicit integer formulas and fixed random seeds. The supplementary AC-prediction clip was generated with FFglitch's `testsrc2` filter. The displayed comparison images are actual rendered test results. They do not contain downloaded stock photography or generated illustrative approximations.

