# Third-party licenses and acknowledgments

ISO DataMosh uses modified FFglitch and FFmpeg libraries under the GNU
Lesser General Public License, version 2.1 or later. See [LICENSE](LICENSE)
for the license covering ISO DataMosh.

This software is based in part on the work of the Independent JPEG Group.

Section 01 identifies the components used in the plugin and its build tools.
Relative paths refer to the matching source archive. Upstream notices may
also describe tools or optional components from the original projects.
Shared license texts appear once in this document. The GCC Runtime section
includes the GCC Runtime Library Exception and GPL version 3.

## Contents

- [01 · Credits and sources](#section-01)
- [02 · FFglitch and FFmpeg](#section-02)
- [03 · MPEG-4 - ISO MPEG4 Shader Lab](#section-03)
- [04 · MPEG-2 - FFglitch Shader Lab](#section-04)
- [05 · FFglitch Scripts](#section-05)
- [06 · FFGL SDK](#section-06)
- [07 · GLEW](#section-07)
- [08 · Khronos](#section-08)
- [09 · Independent JPEG Group](#section-09)
- [10 · QuickJS](#section-10)
- [11 · zlib](#section-11)
- [12 · MinGW-w64](#section-12)
- [13 · GCC Runtime](#section-13)
- [14 · glslang](#section-14)
- [15 · SPIRV-Tools](#section-15)
- [16 · SPIRV-Cross](#section-16)
- [17 · GNU Lesser General Public License 2.1](#section-17)
- [18 · Apache License 2.0](#section-18)
- [19 · Source records and checksums](#section-19)

<a name="section-01"></a>

## 01 · Credits and sources

### How the components are used

| Role | Components |
| --- | --- |
| CPU processing | [FFglitch and FFmpeg](#section-02), [QuickJS](#section-10), [zlib](#section-11) |
| Host interface and graphics | [FFGL SDK](#section-06), [GLEW](#section-07), [Khronos headers](#section-08) |
| GPU processing | [MPEG-4](#section-03), [MPEG-2](#section-04), [Independent JPEG Group](#section-09) |
| Mod algorithms | [FFglitch Scripts and dd_GlitchAssist](#section-05) |
| Windows runtime | [MinGW-w64 and winpthreads](#section-12), [GCC runtime](#section-13) |
| Offline Metal shader generation | [glslang](#section-14), [SPIRV-Tools](#section-15), [SPIRV-Cross](#section-16) |

### Shared GPU transform credits

Both shader ports below adapt FFglitch and FFmpeg routines under [LGPL-2.1-or-later](#section-17).

- [Forward DCT](shaders/common/fdct_sse2.comp) adapts the SSE2 implementation in `libavcodec/x86/fdct.c`. GCC port copyright (c) 2001 Fabrice Bellard. Cleanup and optimizations copyright (c) 2002–2004 Michael Niedermayer. SSE2 optimization copyright (c) 2004 Denes Balatoni.
- [Inverse DCT](shaders/common/idct_simd.comp) adapts `simple_idct10.asm` and `simple_idct10_template.asm`. Copyright (c) 2001 Michael Niedermayer, (c) 2011 Ronald S. Bultje and (c) 2015 Christophe Gisquet.

### License scope

The original ISO DataMosh code is licensed under [LGPL-2.1-or-later](LICENSE). Third-party code retains its own licenses and copyright notices. The sections below include the principal license texts. This inventory describes the plugin build. Individual components and optional upstream sources can have different terms.

### Host interface and graphics

- [Resolume FFGL](https://github.com/resolume/ffgl) at revision `5b6e07840277df9ec35a228b9eb067636316350f` provides the FFGL 2.2 host interface. The [SDK library](third_party/ffgl/source/lib) has two local changes. [FFGLUtilities.cpp](third_party/ffgl/source/lib/ffglex/FFGLUtilities.cpp) uses lowercase `windows.h` for case-sensitive builds. [FFGLPluginManager.h](third_party/ffgl/source/lib/ffgl/FFGLPluginManager.h) makes four parameter element and event methods virtual. Use the bundled SDK headers and implementation together. See the [SDK modification record](third_party/ffgl/PROVENANCE.json) and [BSD 3-Clause notice](#section-06).
- [GLEW 2.2.0](https://github.com/nigels-com/glew) supplies the Windows OpenGL loader. The [source and headers](third_party/glew) retain the [GLEW, Mesa, and Khronos notices](#section-07). The MPEG-4 backend also includes [Khronos headers](src/gpu/mpeg4/include/PROVENANCE.json) with [MIT notices](src/gpu/mpeg4/licenses/KHRONOS-MIT.txt).
- The GPU codec implementations originate in ISO MPEG4 Shader Lab 0.3.0 and FFglitch Shader Lab 0.4.0. Their LGPL-2.1-or-later codec code and shader adaptations identify the original FFmpeg authors and files. See the retained [MPEG-4 notices](src/gpu/mpeg4/licenses) and [MPEG-2 notices](src/gpu/mpeg2/licenses). References to standalone tools or archives in those upstream notices describe the original projects.
- The scalar forward transform derives from the Independent JPEG Group. **This software is based in part on the work of the Independent JPEG Group.** See the [IJG notice](src/gpu/mpeg2/licenses/IJG-notice.txt) and [IJG README](src/gpu/mpeg4/licenses/IJG-README.txt).

The [Metal registry](src/gpu/metal) is generated offline from the shader sources. Tool notices cover [glslang](#section-14), [SPIRV-Tools](#section-15), and [SPIRV-Cross](#section-16), including the [MIT notice for generated helper code](#section-16) and [Apache 2.0 text](#section-18). The macOS build uses system frameworks including Metal, IOSurface, Foundation, and OpenGL. Apple SDKs and shader compiler binaries are external tools.

### FFglitch, FFmpeg, and QuickJS

The [vendored source](third_party/ffglitch) is a build subset of [FFglitch 0.10.2](https://ffglitch.org/pub/src/ffglitch-0.10.2.tar.xz) by Ramiro Polla and contributors, based on FFmpeg. Its [source record](third_party/ffglitch.lock.json) lists the upstream archive hash and the [local patches](patches). The source already includes the changes. Do not reapply the patches.

The CPU engine links static `libavcodec` and `libavutil` for MPEG-4 Part 2 and MPEG-2. The build disables GPL, version-3, nonfree, network, and automatic external library selection. This configuration reports LGPL version 2.1 or later. See the [upstream licensing overview](third_party/ffglitch/LICENSE.md) and [LGPL 2.1 text](#section-17). The [JSON implementation](third_party/ffglitch/libavutil/json.c) and [header](third_party/ffglitch/libavutil/json.h) retain Ramiro Polla’s MIT permission notice. FFglitch’s embedded [QuickJS](third_party/ffglitch/libavutil/quickjs) retains the [QuickJS MIT license](#section-10).

The repository includes the source, headers, build scripts, and generated inputs needed to rebuild and relink the plugin with modified libraries. FFglitch reads some upstream Makefiles under `tests`, `tools`, and `doc` during normal library builds. The subset supports the plugin configuration in [the build instructions](README.md#build-from-source).

#### Local changes in 1.54.61

The dated notices in the FFglitch and FFGL files record the **2026-12-22** integration of the existing changes into this source release. Earlier development dates are unavailable. The 11 patches in the [FFglitch source record](third_party/ffglitch.lock.json) reproduce the changes to 18 files before the notices were added.

| FFglitch directory | Changes |
| --- | --- |
| [libavcodec](third_party/ffglitch/libavcodec) | Private callbacks, motion estimation, coefficient reconstruction, MPEG-2 edge handling, intra block counts, bitstream reuse and JSON ownership |
| [libavutil](third_party/ffglitch/libavutil) | JSON memory alignment, reuse and allocation tracking |
| [libavfilter](third_party/ffglitch/libavfilter/pixelsort.cpp) | Pixel sorting comparisons and allocation error handling. Both plugin builds disable this filter library. |

For the GPU ports, the [MPEG-2](shaders/mpeg2) and [MPEG-4](shaders/mpeg4) shader sources retain the relevant upstream credits. The plugin adapts the codec pipelines for real-time motion editing and reconstruction. The [Metal generator](src/gpu/metal/generate_shaders.py) produces the embedded registry from shader sources.

### Mod scripts

The DD GlitchAssist collection comes from Daz Disley’s dd_GlitchAssist and Ramiro Polla’s [ffglitch-scripts](https://github.com/ramiropolla/ffglitch-scripts) at commit `3ae36ef943a7fdaedd130cd884b13ae59af1dde4`. The [port’s README](third_party/ffglitch-scripts/free-for-all/dd-glitch-assist-scriptsv10/Readme.md) credits the original collection. The included [Unlicense](third_party/ffglitch-scripts/LICENSE) comes from the ffglitch-scripts repository.

The [source inventory](third_party/ffglitch-scripts.lock.json) records hashes for the included files. The [generator](scripts/embed_scripts.py) uses the original catalog order for stable IDs and embeds the 52 active legacy effects. The [adapter manifest](src/scripts/catalog_manifest.json) records the transformations. The legacy GPU ports adapt the same algorithms. The native Mods and bounded elementary math helpers were developed for the plugin.

### zlib and runtime libraries

- The [zlib 1.4 library](third_party/zlib) by Jean-loup Gailly and Mark Adler is built statically. See its [permission notice](#section-11) and [archive provenance](third_party/zlib/PROVENANCE.json). The Windows dependency script copies `libzs.a` to `libz.a` for FFglitch’s linker probe.
- The Windows build uses the MinGW-w64 POSIX toolchain and statically links compiler runtime components. See the [MinGW-w64 and winpthreads notices](#section-12), [GCC runtime notices and exception](#section-13), and [GPL 3 text](#section-13). Operating system libraries are provided by the host.



[Back to contents](#contents)

<a name="section-02"></a>

## 02 · FFglitch and FFmpeg

The `ffedit` tool and codec hooks discussed in the upstream notices belong to [FFglitch](https://github.com/ramiropolla/ffglitch-core). [Edesem/FFedit](https://github.com/Edesem/FFedit), mentioned in the project README, is a separate GPL-3.0 project. The dependency inventory for 1.54.61 identifies FFglitch 0.10.2. It does not establish that code from the separate project was incorporated.

~~~~~~~~text
The full LGPL 2.1 text appears in section 17.

FFGLITCH_FFMPEG_LICENSE.md

# License

Most files in FFmpeg are under the GNU Lesser General Public License version 2.1
or later (LGPL v2.1+). Read the file `COPYING.LGPLv2.1` for details. Some other
files have MIT/X11/BSD-style licenses. In combination the LGPL v2.1+ applies to
FFmpeg.

Some optional parts of FFmpeg are licensed under the GNU General Public License
version 2 or later (GPL v2+). See the file `COPYING.GPLv2` for details. None of
these parts are used by default, you have to explicitly pass `--enable-gpl` to
configure to activate them. In this case, FFmpeg's license changes to GPL v2+.

Specifically, the GPL parts of FFmpeg are:

- libpostproc
- optional x86 optimization in the files
    - `libavcodec/x86/flac_dsp_gpl.asm`
    - `libavcodec/x86/idct_mmx.c`
    - `libavfilter/x86/vf_removegrain.asm`
- the following building and testing tools
    - `compat/solaris/make_sunver.pl`
    - `doc/t2h.pm`
    - `doc/texi2pod.pl`
    - `libswresample/tests/swresample.c`
    - `tests/checkasm/*`
    - `tests/tiny_ssim.c`
- the following filters in libavfilter:
    - `signature_lookup.c`
    - `vf_blackframe.c`
    - `vf_boxblur.c`
    - `vf_colormatrix.c`
    - `vf_cover_rect.c`
    - `vf_cropdetect.c`
    - `vf_delogo.c`
    - `vf_eq.c`
    - `vf_find_rect.c`
    - `vf_fspp.c`
    - `vf_histeq.c`
    - `vf_hqdn3d.c`
    - `vf_kerndeint.c`
    - `vf_lensfun.c` (GPL version 3 or later)
    - `vf_mcdeint.c`
    - `vf_mpdecimate.c`
    - `vf_nnedi.c`
    - `vf_owdenoise.c`
    - `vf_perspective.c`
    - `vf_phase.c`
    - `vf_pp.c`
    - `vf_pp7.c`
    - `vf_pullup.c`
    - `vf_repeatfields.c`
    - `vf_sab.c`
    - `vf_signature.c`
    - `vf_smartblur.c`
    - `vf_spp.c`
    - `vf_stereo3d.c`
    - `vf_super2xsai.c`
    - `vf_tinterlace.c`
    - `vf_uspp.c`
    - `vf_vaguedenoiser.c`
    - `vsrc_mptestsrc.c`

Should you, for whatever reason, prefer to use version 3 of the (L)GPL, then
the configure parameter `--enable-version3` will activate this licensing option
for you. Read the file `COPYING.LGPLv3` or, if you have enabled GPL parts,
`COPYING.GPLv3` to learn the exact legal terms that apply in this case.

There are a handful of files under other licensing terms, namely:

* The files `libavcodec/jfdctfst.c`, `libavcodec/jfdctint_template.c` and
  `libavcodec/jrevdct.c` are taken from libjpeg, see the top of the files for
  licensing details. Specifically note that you must credit the IJG in the
  documentation accompanying your program if you only distribute executables.
  You must also indicate any changes including additions and deletions to
  those three files in the documentation.
* `tests/reference.pnm` is under the expat license.


## External libraries

FFmpeg can be combined with a number of external libraries, which sometimes
affect the licensing of binaries resulting from the combination.

### Compatible libraries

The following libraries are under GPL version 2:
- avisynth
- frei0r
- libcdio
- libdavs2
- librubberband
- libvidstab
- libx264
- libx265
- libxavs
- libxavs2
- libxvid

When combining them with FFmpeg, FFmpeg needs to be licensed as GPL as well by
passing `--enable-gpl` to configure.

The following libraries are under LGPL version 3:
- gmp
- libaribb24
- liblensfun

When combining them with FFmpeg, use the configure option `--enable-version3` to
upgrade FFmpeg to the LGPL v3.

The VMAF, mbedTLS, RK MPI, OpenCORE and VisualOn libraries are under the Apache License
2.0. That license is incompatible with the LGPL v2.1 and the GPL v2, but not with
version 3 of those licenses. So to combine these libraries with FFmpeg, the
license version needs to be upgraded by passing `--enable-version3` to configure.

The smbclient library is under the GPL v3, to combine it with FFmpeg,
the options `--enable-gpl` and `--enable-version3` have to be passed to
configure to upgrade FFmpeg to the GPL v3.

### Incompatible libraries

There are certain libraries you can combine with FFmpeg whose licenses are not
compatible with the GPL and/or the LGPL. If you wish to enable these
libraries, even in circumstances that their license may be incompatible, pass
`--enable-nonfree` to configure. This will cause the resulting binary to be
unredistributable.

The Fraunhofer FDK AAC and OpenSSL libraries are under licenses which are
incompatible with the GPLv2 and v3. To the best of our knowledge, they are
compatible with the LGPL.


JSON-MIT.txt

/*
 * Crappy JSON library
 *
 * Copyright (c) 2018-2024 Ramiro Polla
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
 * DEALINGS IN THE SOFTWARE.
 */



~~~~~~~~

[Back to contents](#contents)

<a name="section-03"></a>

## 03 · MPEG-4 - ISO MPEG4 Shader Lab

**Historical upstream notice.** The original paths, test assets, reference tools and licensing statements below describe the Shader Lab project at the time of that release. See [the current inventory](#section-01) for ISO DataMosh and [section 17](#section-17) for the LGPL text.

~~~~~~~~text
The full LGPL 2.1 text appears in section 17.

UPSTREAM-THIRD-PARTY-NOTICES.md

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




~~~~~~~~

[Back to contents](#contents)

<a name="section-04"></a>

## 04 · MPEG-2 - FFglitch Shader Lab

**Historical upstream notice.** The original paths, test assets, reference tools and licensing statements below describe the Shader Lab project at the time of that release. See [the current inventory](#section-01) for ISO DataMosh and [section 17](#section-17) for the LGPL text.

~~~~~~~~text
The full LGPL 2.1 text appears in section 17.

UPSTREAM_THIRD_PARTY_NOTICES.md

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



~~~~~~~~

[Back to contents](#contents)

<a name="section-05"></a>

## 05 · FFglitch Scripts

Daz Disley created [dd_GlitchAssist](https://dazdisley.co.uk/dd_GlitchAssist/). The [FFglitch port](third_party/ffglitch-scripts/free-for-all/dd-glitch-assist-scriptsv10/Readme.md) credits that collection. The Unlicense below comes from Ramiro Polla’s [ffglitch-scripts repository](https://github.com/ramiropolla/ffglitch-scripts). This attribution makes no separate licensing claim about the original dd_GlitchAssist distribution.

~~~~~~~~text
FFGLITCH_SCRIPTS_UNLICENSE.txt

This is free and unencumbered software released into the public domain.

Anyone is free to copy, modify, publish, use, compile, sell, or
distribute this software, either in source code form or as a compiled
binary, for any purpose, commercial or non-commercial, and by any
means.

In jurisdictions that recognize copyright laws, the author or authors
of this software dedicate any and all copyright interest in the
software to the public domain. We make this dedication for the benefit
of the public at large and to the detriment of our heirs and
successors. We intend this dedication to be an overt act of
relinquishment in perpetuity of all present and future rights to this
software under copyright law.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
IN NO EVENT SHALL THE AUTHORS BE LIABLE FOR ANY CLAIM, DAMAGES OR
OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
OTHER DEALINGS IN THE SOFTWARE.

For more information, please refer to <https://unlicense.org>



~~~~~~~~

[Back to contents](#contents)

<a name="section-06"></a>

## 06 · FFGL SDK

~~~~~~~~text
FFGL_BSD_3_CLAUSE.txt

Copyright 2023 FreeFrame

Redistribution and use in source and binary forms, with or without modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the following disclaimer in the documentation and/or other materials provided with the distribution.
3. Neither the name of the copyright holder nor the names of its contributors may be used to endorse or promote products derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS “AS IS” AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.



~~~~~~~~

[Back to contents](#contents)

<a name="section-07"></a>

## 07 · GLEW

~~~~~~~~text
GLEW_NOTICES.txt

The OpenGL Extension Wrangler Library
Copyright (C) 2002-2007, Milan Ikits <milan ikits[]ieee org>
Copyright (C) 2002-2007, Marcelo E. Magallon <mmagallo[]debian org>
Copyright (C) 2002, Lev Povalahev
All rights reserved.

Redistribution and use in source and binary forms, with or without 
modification, are permitted provided that the following conditions are met:

* Redistributions of source code must retain the above copyright notice, 
  this list of conditions and the following disclaimer.
* Redistributions in binary form must reproduce the above copyright notice, 
  this list of conditions and the following disclaimer in the documentation 
  and/or other materials provided with the distribution.
* The name of the author may be used to endorse or promote products 
  derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" 
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE 
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE 
LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR 
CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF 
SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
THE POSSIBILITY OF SUCH DAMAGE.


Mesa 3-D graphics library
Version:  7.0

Copyright (C) 1999-2007  Brian Paul   All Rights Reserved.

Permission is hereby granted, free of charge, to any person obtaining a
copy of this software and associated documentation files (the "Software"),
to deal in the Software without restriction, including without limitation
the rights to use, copy, modify, merge, publish, distribute, sublicense,
and/or sell copies of the Software, and to permit persons to whom the
Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included
in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
BRIAN PAUL BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN
AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.


Copyright (c) 2007 The Khronos Group Inc.

Permission is hereby granted, free of charge, to any person obtaining a
copy of this software and/or associated documentation files (the
"Materials"), to deal in the Materials without restriction, including
without limitation the rights to use, copy, modify, merge, publish,
distribute, sublicense, and/or sell copies of the Materials, and to
permit persons to whom the Materials are furnished to do so, subject to
the following conditions:

The above copyright notice and this permission notice shall be included
in all copies or substantial portions of the Materials.

THE MATERIALS ARE PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
MATERIALS OR THE USE OR OTHER DEALINGS IN THE MATERIALS.



~~~~~~~~

[Back to contents](#contents)

<a name="section-08"></a>

## 08 · Khronos

~~~~~~~~text
KHRONOS-MIT.txt

Copyright 2013-2020 The Khronos Group Inc. (glcorearb.h)
Copyright 2008-2018 The Khronos Group Inc. (khrplatform.h)

Permission is hereby granted, free of charge, to any person obtaining a
copy of this software and/or associated documentation files (the
"Materials"), to deal in the Materials without restriction, including
without limitation the rights to use, copy, modify, merge, publish,
distribute, sublicense, and/or sell copies of the Materials, and to
permit persons to whom the Materials are furnished to do so, subject to
the following conditions:

The above copyright notice and this permission notice shall be included
in all copies or substantial portions of the Materials.

THE MATERIALS ARE PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
MATERIALS OR THE USE OR OTHER DEALINGS IN THE MATERIALS.



~~~~~~~~

[Back to contents](#contents)

<a name="section-09"></a>

## 09 · Independent JPEG Group

The [MPEG-2](shaders/mpeg2/forward_dct.comp) and [MPEG-4](shaders/mpeg4/live_fdct.comp) forward transforms adapt Thomas G. Lane’s integer DCT for GPU execution. The MPEG-2 port adds a GLSL buffer interface, explicit 16-bit narrowing and processing of one block per invocation.

~~~~~~~~text
IJG-README.txt

/*
 * This file is part of the Independent JPEG Group's software.
 *
 * The authors make NO WARRANTY or representation, either express or implied,
 * with respect to this software, its quality, accuracy, merchantability, or
 * fitness for a particular purpose.  This software is provided "AS IS", and
 * you, its user, assume the entire risk as to its quality and accuracy.
 *
 * This software is copyright (C) 1991-1996, Thomas G. Lane.
 * All Rights Reserved except as specified below.
 *
 * Permission is hereby granted to use, copy, modify, and distribute this
 * software (or portions thereof) for any purpose, without fee, subject to
 * these conditions:
 * (1) If any part of the source code for this software is distributed, then
 * this README file must be included, with this copyright and no-warranty
 * notice unaltered; and any additions, deletions, or changes to the original
 * files must be clearly indicated in accompanying documentation.
 * (2) If only executable code is distributed, then the accompanying
 * documentation must state that "this software is based in part on the work
 * of the Independent JPEG Group".
 * (3) Permission for use of this software is granted only if the user accepts
 * full responsibility for any undesirable consequences; the authors accept
 * NO LIABILITY for damages of any kind.
 *
 * These conditions apply to any software derived from or based on the IJG
 * code, not just to the unmodified library.  If you use our work, you ought
 * to acknowledge us.
 *
 * Permission is NOT granted for the use of any IJG author's name or company
 * name in advertising or publicity relating to this software or products
 * derived from it.  This software may be referred to only as "the Independent
 * JPEG Group's software".
 *
 * We specifically permit and encourage the use of this software as the basis
 * of commercial products, provided that all warranty or liability claims are
 * assumed by the product vendor.
 *
 */


IJG-notice.txt

/*
 * This file is part of the Independent JPEG Group's software.
 *
 * The authors make NO WARRANTY or representation, either express or implied,
 * with respect to this software, its quality, accuracy, merchantability, or
 * fitness for a particular purpose.  This software is provided "AS IS", and
 * you, its user, assume the entire risk as to its quality and accuracy.
 *
 * This software is copyright (C) 1991-1996, Thomas G. Lane.
 * All Rights Reserved except as specified below.
 *
 * Permission is hereby granted to use, copy, modify, and distribute this
 * software (or portions thereof) for any purpose, without fee, subject to
 * these conditions:
 * (1) If any part of the source code for this software is distributed, then
 * this README file must be included, with this copyright and no-warranty
 * notice unaltered; and any additions, deletions, or changes to the original
 * files must be clearly indicated in accompanying documentation.
 * (2) If only executable code is distributed, then the accompanying
 * documentation must state that "this software is based in part on the work
 * of the Independent JPEG Group".
 * (3) Permission for use of this software is granted only if the user accepts
 * full responsibility for any undesirable consequences; the authors accept
 * NO LIABILITY for damages of any kind.
 *
 * These conditions apply to any software derived from or based on the IJG
 * code, not just to the unmodified library.  If you use our work, you ought
 * to acknowledge us.
 *
 * Permission is NOT granted for the use of any IJG author's name or company
 * name in advertising or publicity relating to this software or products
 * derived from it.  This software may be referred to only as "the Independent
 * JPEG Group's software".
 *
 * We specifically permit and encourage the use of this software as the basis
 * of commercial products, provided that all warranty or liability claims are
 * assumed by the product vendor.
 *
 * This file contains a slow-but-accurate integer implementation of the
 * forward DCT (Discrete Cosine Transform).
 *
 * A 2-D DCT can be done by 1-D DCT on each row followed by 1-D DCT
 * on each column.  Direct algorithms are also available, but they are
 * much more complex and seem not to be any faster when reduced to code.
 *
 * This implementation is based on an algorithm described in
 *   C. Loeffler, A. Ligtenberg and G. Moschytz, "Practical Fast 1-D DCT
 *   Algorithms with 11 Multiplications", Proc. Int'l. Conf. on Acoustics,
 *   Speech, and Signal Processing 1989 (ICASSP '89), pp. 988-991.
 * The primary algorithm described there uses 11 multiplies and 29 adds.
 * We use their alternate method with 12 multiplies and 32 adds.
 * The advantage of this method is that no data path contains more than one
 * multiplication; this allows a very simple and accurate implementation in
 * scaled fixed-point arithmetic, with a minimal number of shifts.
 */



~~~~~~~~

[Back to contents](#contents)

<a name="section-10"></a>

## 10 · QuickJS

~~~~~~~~text
QUICKJS_MIT.txt

QuickJS Javascript Engine
 
Copyright (c) 2017-2021 Fabrice Bellard
Copyright (c) 2017-2021 Charlie Gordon

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.



~~~~~~~~

[Back to contents](#contents)

<a name="section-11"></a>

## 11 · zlib

~~~~~~~~text
ZLIB_LICENSE.txt

Copyright notice:

 (C) 1995-2026 Jean-loup Gailly and Mark Adler

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.

  Jean-loup Gailly        Mark Adler
  jloup@gzip.org          madler@alumni.caltech.edu



~~~~~~~~

[Back to contents](#contents)

<a name="section-12"></a>

## 12 · MinGW-w64

The notices below match the copyright files in Debian’s `mingw-w64-common` and `mingw-w64-x86-64-dev` packages, version 12.0.0-5. They include winpthreads and describe the broader package contents.

~~~~~~~~text
MINGW_W64_NOTICES.txt

Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: mingw-w64
Source: http://mingw-w64.sourceforge.net/

Files: *
Copyright: 2009-2016 the mingw-w64 project
License: ZPL-2.1
 Redistribution and use in source and binary forms, with or without
 modification, are permitted provided that the following conditions
 are met:
 .
    1. Redistributions in source code must retain the accompanying
       copyright notice, this list of conditions, and the following
       disclaimer.
    2. Redistributions in binary form must reproduce the accompanying
       copyright notice, this list of conditions, and the following
       disclaimer in the documentation and/or other materials provided
       with the distribution.
    3. Names of the copyright holders must not be used to endorse or
       promote products derived from this software without prior
       written permission from the copyright holders.
    4. The right to distribute this software or to use it for any
       purpose does not give you the right to use Servicemarks (sm) or
       Trademarks (tm) of the copyright holders.  Use of them is
       covered by separate agreement with the copyright holders.
    5. If any files are modified, you must cause the modified files to
       carry prominent notices stating that you changed the files and
       the date of any change.
 .
 Disclaimer
 .
 THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS ``AS IS'' AND ANY
 EXPRESSED OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDERS BE
 LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR
 BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
 WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE
 OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE,
 EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

Files: mingw-w64-crt/cfguard/*
       mingw-w64-crt/crt/*
       mingw-w64-crt/include/*
       mingw-w64-crt/intrincs/cpuid.c
       mingw-w64-crt/intrincs/in*.c
       mingw-w64-crt/intrincs/out*.c
       mingw-w64-crt/intrincs/rdtsc.c
       mingw-w64-crt/intrincs/readcr*.c
       mingw-w64-crt/intrincs/readmsr.c
       mingw-w64-crt/intrincs/writecr*.c
       mingw-w64-crt/intrincs/writemsr.c
       mingw-w64-crt/lib32/crtdll.def.in
       mingw-w64-crt/libsrc/agt*.c
       mingw-w64-crt/libsrc/cdo*.c
       mingw-w64-crt/libsrc/dxva-uuid.c
       mingw-w64-crt/libsrc/emostore_i.c
       mingw-w64-crt/libsrc/iisext_i.c
       mingw-w64-crt/libsrc/mtsadmin_i.c
       mingw-w64-crt/libsrc/mtxadmin_i.c
       mingw-w64-crt/libsrc/scard*.c
       mingw-w64-crt/libsrc/scrnsave.c
       mingw-w64-crt/libsrc/tsuserex_i.c
       mingw-w64-crt/math/cbrt*.c
       mingw-w64-crt/math/copysign*
       mingw-w64-crt/math/cosh*.c
       mingw-w64-crt/math/erfl.c
       mingw-w64-crt/math/expf.c
       mingw-w64-crt/math/fabs*.c
       mingw-w64-crt/math/fdim*.c
       mingw-w64-crt/math/fm*
       mingw-w64-crt/math/fp*.c
       mingw-w64-crt/math/i*
       mingw-w64-crt/math/ldexp*.c
       mingw-w64-crt/math/lgamma*.c
       mingw-w64-crt/math/llr*
       mingw-w64-crt/math/log10f.c
       mingw-w64-crt/math/logf.c
       mingw-w64-crt/math/lr*.c
       mingw-w64-crt/math/m*
       mingw-w64-crt/math/n*
       mingw-w64-crt/math/powf.c
       mingw-w64-crt/math/r*
       mingw-w64-crt/math/signbit*.c
       mingw-w64-crt/math/sinh*
       mingw-w64-crt/math/t*
       mingw-w64-crt/math/x86/acosf.c
       mingw-w64-crt/math/x86/acosl.c
       mingw-w64-crt/math/x86/asin*.c
       mingw-w64-crt/math/x86/atan*.c
       mingw-w64-crt/math/x86/ceil*.S
       mingw-w64-crt/math/x86/_chgsignl.S
       mingw-w64-crt/math/x86/cosf.c
       mingw-w64-crt/math/x86/cosl_internal.S
       mingw-w64-crt/math/x86/cossin.c
       mingw-w64-crt/math/x86/exp2*.S
       mingw-w64-crt/math/x86/fastmath.h
       mingw-w64-crt/math/x86/floor*.S
       mingw-w64-crt/math/x86/log*.S
       mingw-w64-crt/math/x86/logb*.c
       mingw-w64-crt/math/x86/scalbn*.S
       mingw-w64-crt/math/x86/sinf.c
       mingw-w64-crt/math/x86/sinl_internal.S
       mingw-w64-crt/misc/*
       mingw-w64-crt/profile/mcountFunc.S
       mingw-w64-crt/stdio/atoll.c
       mingw-w64-crt/stdio/_Exit.c
       mingw-w64-crt/stdio/fopen64.c
       mingw-w64-crt/stdio/fseeko64.c
       mingw-w64-crt/stdio/ftello64.c
       mingw-w64-crt/stdio/lltoa.c
       mingw-w64-crt/stdio/lltow.c
       mingw-w64-crt/stdio/lseek64.c
       mingw-w64-crt/stdio/mingw_fprintfw.c
       mingw-w64-crt/stdio/mingw_pformatw.c
       mingw-w64-crt/stdio/mingw_printfw.c
       mingw-w64-crt/stdio/mingw_snprintfw.c
       mingw-w64-crt/stdio/mingw_sprintfw.c
       mingw-w64-crt/stdio/mingw_vfprintfw.c
       mingw-w64-crt/stdio/mingw_vprintfw.c
       mingw-w64-crt/stdio/mingw_vsnprintfw.c
       mingw-w64-crt/stdio/mingw_vsprintfw.c
       mingw-w64-crt/stdio/snprintf.c
       mingw-w64-crt/stdio/snwprintf.c
       mingw-w64-crt/stdio/strtof.c
       mingw-w64-crt/stdio/ulltoa.c
       mingw-w64-crt/stdio/ulltow.c
       mingw-w64-crt/stdio/v*scanf*
       mingw-w64-crt/stdio/vs*printf*
       mingw-w64-crt/stdio/wtoll.c
       mingw-w64-crt/testcases/tstmainc.c
       mingw-w64-crt/testcases/tstmaincpp.cpp
       mingw-w64-crt/testcases/tstmain_sys_xxx.c
       mingw-w64-crt/testcases/tstwassert.c
       mingw-w64-crt/testcases/tstwassert_win.c
       mingw-w64-crt/testcases/tstwinmain.c
       mingw-w64-headers/crt/*
       mingw-w64-headers/ddk/include/d3dnthal.h
       mingw-w64-headers/ddk/include/ddk/afilter.h
       mingw-w64-headers/ddk/include/ddk/atm.h
       mingw-w64-headers/ddk/include/ddk/d4drvif.h
       mingw-w64-headers/ddk/include/ddkernel.h
       mingw-w64-headers/ddk/include/ddk/hidclass.h
       mingw-w64-headers/ddk/include/ddk/ide.h
       mingw-w64-headers/ddk/include/ddk/ioaccess.h
       mingw-w64-headers/ddk/include/ddk/kbdmou.h
       mingw-w64-headers/ddk/include/ddk/mcd.h
       mingw-w64-headers/ddk/include/ddk/miniport.h
       mingw-w64-headers/ddk/include/ddk/minitape.h
       mingw-w64-headers/ddk/include/ddk/ndis*.h
       mingw-w64-headers/ddk/include/ddk/ntagp.h
       mingw-w64-headers/ddk/include/ddk/ntddk.h
       mingw-w64-headers/ddk/include/ddk/ntddpcm.h
       mingw-w64-headers/ddk/include/ddk/ntddsnd.h
       mingw-w64-headers/ddk/include/ddk/ntifs.h
       mingw-w64-headers/ddk/include/ddk/ntpoapi.h
       mingw-w64-headers/ddk/include/ddk/ntstrsafe.h
       mingw-w64-headers/ddk/include/ddk/parallel.h
       mingw-w64-headers/ddk/include/ddk/pfhook.h
       mingw-w64-headers/ddk/include/ddk/poclass.h
       mingw-w64-headers/ddk/include/ddk/portcls.h
       mingw-w64-headers/ddk/include/ddk/punknown.h
       mingw-w64-headers/ddk/include/ddk/scsi*.h
       mingw-w64-headers/ddk/include/ddk/smbus.h
       mingw-w64-headers/ddk/include/ddk/srb.h
       mingw-w64-headers/ddk/include/ddk/stdunk.h
       mingw-w64-headers/ddk/include/ddk/storport.h
       mingw-w64-headers/ddk/include/ddk/tdikrnl.h
       mingw-w64-headers/ddk/include/ddk/tdistat.h
       mingw-w64-headers/ddk/include/ddk/upssvc.h
       mingw-w64-headers/ddk/include/ddk/usbscan.h
       mingw-w64-headers/ddk/include/ddk/video*.h
       mingw-w64-headers/ddk/include/ddk/wdm*.h
       mingw-w64-headers/ddk/include/ddk/ws2san.h
       mingw-w64-headers/ddk/include/ddk/xfilter.h
       mingw-w64-headers/ddk/include/ddrawint.h
       mingw-w64-headers/ddk/include/dmemmgr.h
       mingw-w64-headers/ddk/include/dvp.h
       mingw-w64-headers/include/*
Copyright: public-domain
License: public-domain

Files: mingw-w64-crt/gdtoa/*
       mingw-w64-crt/stdio/mingw_pformat.c
Copyright: 1997-2001 Lucent Technologies
License: Lucent
 Permission to use, copy, modify, and distribute this software and
 its documentation for any purpose and without fee is hereby
 granted, provided that the above copyright notice appear in all
 copies and that both that the copyright notice and this
 permission notice and warranty disclaimer appear in supporting
 documentation, and that the name of Lucent or any of its entities
 not be used in advertising or publicity pertaining to
 distribution of the software without specific, written prior
 permission.
 .
 LUCENT DISCLAIMS ALL WARRANTIES WITH REGARD TO THIS SOFTWARE,
 INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS.
 IN NO EVENT SHALL LUCENT OR ANY OF ITS ENTITIES BE LIABLE FOR ANY
 SPECIAL, INDIRECT OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER
 IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION,
 ARISING OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF
 THIS SOFTWARE.

Files: mingw-w64-crt/gdtoa/qnan.c
       mingw-w64-crt/gdtoa/strtodnrp.c
Copyright: 2004, 2005 David M. Gay
           1998, 2000 Lucent Technologies
License: David-Gay
 Permission to use, copy, modify, and distribute this software and its
 documentation for any purpose and without fee is hereby granted,
 provided that the above copyright notice appear in all copies and
 that both that the copyright notice and this permission notice and
 warranty disclaimer appear in supporting documentation, and that the
 name of the author or any of his current or former employers not be
 used in advertising or publicity pertaining to distribution of the
 software without specific, written prior permission.
 .
 THE AUTHOR DISCLAIMS ALL WARRANTIES WITH REGARD TO THIS SOFTWARE,
 INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS.  IN
 NO EVENT SHALL THE AUTHOR OR ANY OF HIS CURRENT OR FORMER EMPLOYERS
 BE LIABLE FOR ANY SPECIAL, INDIRECT OR CONSEQUENTIAL DAMAGES OR ANY
 DAMAGES WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS,
 WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS
 ACTION, ARISING OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE
 OF THIS SOFTWARE.

Files: mingw-w64-crt/math/s_erf.c
       mingw-w64-crt/math/sf_erf.c
       mingw-w64-crt/math/softmath/bsd_private.h
       mingw-w64-crt/math/softmath/bsd_privatef.h
       mingw-w64-crt/math/softmath/e_fmod.c
       mingw-w64-crt/math/softmath/e_fmodf.c
       mingw-w64-crt/math/softmath/e_pow.c
       mingw-w64-crt/math/softmath/e_powf.c
       mingw-w64-crt/math/softmath/e_remainder.c
       mingw-w64-crt/math/softmath/e_remainderf.c
       mingw-w64-crt/math/softmath/softmath_private.h
Copyright: 1993 Sun Microsystems, Inc.
License: Permissive-Sun
 Permission to use, copy, modify, and distribute this software is
 freely granted, provided that this notice is preserved.

Files: mingw-w64-crt/misc/dirname.c
       mingw-w64-crt/stdio/mingw_fprintf.c
       mingw-w64-crt/stdio/mingw_pformat.*
       mingw-w64-crt/stdio/mingw_printf.c
       mingw-w64-crt/stdio/mingw_snprintf.c
       mingw-w64-crt/stdio/mingw_sprintf.c
       mingw-w64-crt/stdio/mingw_vfprintf.c
       mingw-w64-crt/stdio/mingw_vprintf.c
       mingw-w64-crt/stdio/mingw_vsnprintf.c
       mingw-w64-crt/stdio/mingw_vsprintf.c
Copyright: Keith Marshall
License: Keith-Marshall
 This is free software.  You may redistribute and/or modify it as you
 see fit, without restriction of copyright.
 .
 This software is provided "as is", in the hope that it may be useful,
 but WITHOUT WARRANTY OF ANY KIND, not even any implied warranty of
 MERCHANTABILITY, nor of FITNESS FOR ANY PARTICULAR PURPOSE.  At no
 time will the author accept any form of liability for any damages,
 however caused, resulting from the use of this software.

Files: mingw-w64-crt/misc/getopt.c
Copyright: 2000 The NetBSD Foundation, Inc.
           2002 Todd C. Miller <Todd.Miller@courtesan.com>
License: BSD-2-clause-NetBSD and ISC

Files: mingw-w64-crt/profile/gcrt0.c
       mingw-w64-crt/profile/profil.*
Copyright: 1998-2002 Red Hat, Inc.
License: Cygwin
 This program is free software; you can redistribute it and/or modify
 it under the terms of the GNU General Public License (GPL) as
 published by the Free Software Foundation; either version 2 of the
 License, or (at your option) any later version.
 .
 This program is distributed in the hope that it will be useful, but
 WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 General Public License for more details.
 .
 You should have received a copy of the GNU General Public License
 along with this program; if not, write to the Free Software
 Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301,
 USA.
 .
                         *** NOTE ***
 .
 In accordance with section 10 of the GPL, Red Hat permits programs
 whose sources are distributed under a license that complies with the
 Open Source definition to be linked with libcygwin.a without
 libcygwin.a itself causing the resulting program to be covered by the
 GNU GPL.
 .
 This means that you can port an Open Source(tm) application to
 cygwin, and distribute that executable as if it didn't include a copy
 of libcygwin.a linked into it.  Note that this does not apply to the
 cygwin DLL itself.  If you distribute a (possibly modified) version
 of the DLL you must adhere to the terms of the GPL, i.e. you must
 provide sources for the cygwin DLL.
 .
 See http://www.opensource.org/docs/definition_plain.html for the
 precise Open Source Definition referenced above.
 .
 Red Hat sells a special Cygwin License for customers who are unable
 to provide their application in open source code form.  For more
 information, please see:
 http://www.redhat.com/software/tools/cygwin/, or call 866-2REDHAT
 ext.  3007

Files: mingw-w64-crt/profile/gmon.*
       mingw-w64-crt/profile/mcount.c
Copyright: 1983, 1992, 1993 The Regents of the University of California
License: BSD-3-clause

Files: mingw-w64-crt/stdio/strtok_r.c
Copyright: 1988, 1993 The Regents of the University of California
           1998 Softweyr LLC
License: BSD-3-clause

Files: mingw-w64-headers/crt/profile.h
Copyright: 1992, 1993 The Regents of the University of California
License: BSD-3-clause

Files: mingw-w64-headers/crt/stdarg.h
Copyright: 1989, 1997, 1998, 1999, 2000 Free Software Foundation, Inc.
License: GPL-2+

Files: mingw-w64-headers/ddk/include/ddk/csq.h
Copyright: 2004 Vizzini (vizzini@plasmic.com)
License: public-domain-Vizzini
 THIS SOFTWARE IS NOT COPYRIGHTED
 .
 This source code is offered for use in the public domain. You may
 use, modify or distribute it freely.
 .
 This code is distributed in the hope that it will be useful but
 WITHOUT ANY WARRANTY. ALL WARRANTIES, EXPRESS OR IMPLIED ARE HEREBY
 DISCLAIMED. This includes but is not limited to warranties of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

Files: mingw-w64-headers/ddk/include/ddk/d3dhal.h
       mingw-w64-headers/ddk/include/ddrawi.h
       mingw-w64-headers/include/d3dhal.h
       mingw-w64-headers/include/d3dvec.inl
       mingw-w64-headers/include/ddrawi.h
       mingw-w64-headers/include/dsdriver.h
Copyright: 2000, 2001 Ove Kaaven
License: LGPL-2.1+

Files: mingw-w64-headers/include/amaudio.h
Copyright: 2010 Maarten Lankhorst for CodeWeavers
License: LGPL-2.1+

Files: mingw-w64-headers/include/amstream.idl
       mingw-w64-headers/include/austream.idl
       mingw-w64-headers/include/d3dx9effect.h
       mingw-w64-headers/include/d3dx9shape.h
       mingw-w64-headers/include/ddstream.idl
       mingw-w64-headers/include/dxfile.h
       mingw-w64-headers/include/evcode.h
       mingw-w64-headers/include/mmstream.idl
Copyright: 2004, 2010 Christian Costa
License: LGPL-2.1+

Files: mingw-w64-headers/include/amvideo.idl
       mingw-w64-headers/include/ax*.idl
       mingw-w64-headers/include/dyngraph.idl
Copyright: 2002, 2003 Robert Shearman
License: LGPL-2.1+

Files: mingw-w64-headers/include/audevcod.h
       mingw-w64-headers/include/dmo.h
       mingw-w64-headers/include/dmoreg.h
       mingw-w64-headers/include/dmort.h
       mingw-w64-headers/include/dshow.h
       mingw-w64-headers/include/mediaerr.h
       mingw-w64-headers/include/vfwmsgs.h
Copyright: 2002 Alexandre Julliard
License: LGPL-2.1+

Files: mingw-w64-headers/include/ctxtcall.idl
Copyright: 2008 Louis Lenders
License: LGPL-2.1+

Files: mingw-w64-headers/include/d3d10_1.idl
       mingw-w64-headers/include/d3d11_1.idl
       mingw-w64-headers/include/d3d11sdklayers.idl
       mingw-w64-headers/include/dxgi1_2.idl
       mingw-w64-headers/include/objectarray.idl
       mingw-w64-headers/include/optary.idl
       mingw-w64-headers/include/uiautomation*
       mingw-w64-headers/include/urlhist.idl
       mingw-w64-headers/include/wpcapi.idl
Copyright: 2006, 2010-2014 Jacek Caban for CodeWeavers
License: LGPL-2.1+

Files: mingw-w64-headers/include/d3d10_1shader.h
Copyright: 2010 Rico Schüller
License: LGPL-2.1+

Files: mingw-w64-headers/include/d3d10effect.idl
       mingw-w64-headers/include/d3d10misc.h
       mingw-w64-headers/include/d3d10shader.idl
Copyright: 2008, 2009 Henri Verbeet for CodeWeavers
License: LGPL-2.1+

Files: mingw-w64-headers/include/d3d10.idl
Copyright: 2007 Andras Kovacs
License: LGPL-2.1+

Files: mingw-w64-headers/include/d3d10sdklayers.idl
       mingw-w64-headers/include/drmexternals.idl
       mingw-w64-headers/include/mftransform.idl
       mingw-w64-headers/include/wmdrmsdk.idl
Copyright: 2016, 2017 Alistair Leslie-Hughes
License: LGPL-2.1+

Files: mingw-w64-headers/include/d3d11.idl
Copyright: 2010 Rico Schüller
	   2013 Austin English
License: LGPL-2.1+

Files: mingw-w64-headers/include/d3d11_?.idl
       mingw-w64-headers/include/dxgi1_?.idl
       mingw-w64-headers/include/dxgicommon.idl
Copyright: 2017 Ihsan Akmal
License: LGPL-2.1+

Files: mingw-w64-headers/include/d3d11shader.h
       mingw-w64-headers/include/d3dcommon.idl
       mingw-w64-headers/include/d3dcompiler.h
Copyright: 2010 Matteo Bruni for CodeWeavers
License: LGPL-2.1+

Files: mingw-w64-headers/include/d3d12video.idl
       mingw-w64-headers/include/windows.graphics.imaging.idl
       mingw-w64-headers/include/windows.media.capture.idl
       mingw-w64-headers/include/windows.media.effects.idl
       mingw-w64-headers/include/windows.media.faceanalysis.idl
       mingw-w64-headers/include/windows.media.render.idl
       mingw-w64-headers/include/windows.ui.xaml.hosting.desktopwindowxamlsource.idl
       mingw-w64-headers/include/xamlom.idl
Copyright: 2023-2024 Biswapriyo Nath
License: LGPL-2.1+

Files: mingw-w64-headers/include/d3d8.h
       mingw-w64-headers/include/d3d8caps.h
       mingw-w64-headers/include/d3d8types.h
Copyright: 2002-2003 Jason Edmeades
License: LGPL-2.1+

Files: mingw-w64-headers/include/d3d9caps.h
       mingw-w64-headers/include/d3d9.h
Copyright: 2002-2003 Jason Edmeades
	   	     Raphael Junqueria
License: LGPL-2.1+

Files: mingw-w64-headers/include/d3d9types.h
Copyright: 2002-2003 Jason Edmeades
	   2002-2003 Raphael Junqueria
	   2005 Oliver Steiber
License: LGPL-2.1+

Files: mingw-w64-headers/include/d3d.h
       mingw-w64-headers/include/ddraw.h
       mingw-w64-headers/include/dinput.h
       mingw-w64-headers/include/dplay.h
       mingw-w64-headers/include/dsound.h
Copyright: the Wine project
License: LGPL-2.1+

Files: mingw-w64-headers/include/d3drmdef.h
Copyright: 2007, 2010 Vijay Kiran Kamuju
	   2007 David Adam
	   2010 Christian Costa
License: LGPL-2.1+

Files: mingw-w64-headers/include/d3drm.h
Copyright: 2005 Peter Berg Larsen
	   2010 Christian Costa
License: LGPL-2.1+

Files: mingw-w64-headers/include/d3drmobj.h
Copyright: 2008 Vijay Kiran Kamuju
	   2010 Christian Costa
License: LGPL-2.1+

Files: mingw-w64-headers/include/d3dtypes.h
       mingw-w64-headers/include/d3dcaps.h
Copyright: 1999, 2000 Peter Hunnisett
License: LGPL-2.1+

Files: mingw-w64-headers/include/dpaddr.h
       mingw-w64-headers/include/dplay8.h
       mingw-w64-headers/include/dplobby8.h
       mingw-w64-headers/include/dxdiag.h
Copyright: 2002-2005 Raphael Junqueira
License: LGPL-2.1+

Files: mingw-w64-headers/include/d3dx9.h
Copyright: 2007 David Adam
License: LGPL-2.1+

Files: mingw-w64-headers/include/d3dx9math.*
       mingw-w64-headers/include/d3dx9mesh.h
Copyright: 2007 David Adam
	   2007 Tony Wasserka
License: LGPL-2.1+

Files: mingw-w64-headers/include/d3dx9shader.h
Copyright: 2008 Luis Busquets
License: LGPL-2.1+

Files: mingw-w64-headers/include/d3dx9anim.h
       mingw-w64-headers/include/d3dx9xof.h
Copyright: 2011 Dylan Smith
License: LGPL-2.1+

Files: mingw-w64-headers/include/d3dx9core.h
       mingw-w64-headers/include/d3dx9tex.h
Copyright: 2007, 2008 Tony Wasserka
License: LGPL-2.1+

Files: mingw-w64-headers/include/dls1.h
       mingw-w64-headers/include/dls2.h
       mingw-w64-headers/include/dmdls.h
       mingw-w64-headers/include/dmerror.h
       mingw-w64-headers/include/dmplugin.h
       mingw-w64-headers/include/dmusbuff.h
       mingw-w64-headers/include/dmusicc.h
       mingw-w64-headers/include/dmusicf.h
       mingw-w64-headers/include/dmusici.h
       mingw-w64-headers/include/dmusics.h
Copyright: 2003-2004 Rok Mandeljc
License: LGPL-2.1+

Files: mingw-w64-headers/include/dmodshow.idl
       mingw-w64-headers/include/medparam.idl
       mingw-w64-headers/include/qnetwork.idl
Copyright: 2007 Shane King
License: LGPL-2+

Files: mingw-w64-headers/include/dplobby.h
Copyright: 1999 Francois Gouget
           1999 Peter Hunnisett
License: LGPL-2.1+

Files: mingw-w64-headers/include/dpnathlp.h
       mingw-w64-headers/include/dvdmedia.h
       mingw-w64-headers/include/vmr9.idl
Copyright: 2006, 2008 Maarten Lankhorst
License: LGPL-2.1+

Files: mingw-w64-headers/include/dsconf.h
       mingw-w64-headers/include/dxerr8.h
       mingw-w64-headers/include/dxerr9.h
Copyright: 2003, 2004 Robert Reif
License: LGPL-2.1+

Files: mingw-w64-headers/include/dxcapi.h
Copyright: Microsoft Corporation
Comment: license copied from https://github.com/microsoft/DirectXShaderCompiler/blob/main/LICENSE.TXT
License: NCSA-LLVM

Files: mingw-w64-headers/include/dxgiformat.idl
Copyright: 2016 Józef Kucia for CodeWeavers
License: LGPL-2.1+

Files: mingw-w64-headers/include/dxgitype.idl
       mingw-w64-headers/include/dxgi.idl
Copyright: 2007 Andras Kovacs
License: LGPL-2.1+

Files: mingw-w64-headers/include/errors.h
Copyright: 2006 Hans Leideker
License: LGPL-2.1+

Files: mingw-w64-headers/include/mediaobj.idl
Copyright: 2002 Alexandre Julliard
	   2004 Vincent Béron
License: LGPL-2.1+

Files: mingw-w64-headers/include/msxml.idl
Copyright: 2005 Mike McCormack
           2005 Vijay Kiran Kamuju
License: LGPL-2.1+

Files: mingw-w64-headers/include/msxml2.idl
       mingw-w64-headers/include/msxml6.idl
Copyright: 2005 Vijay Kiran Kamuju
           2008 Alistair Leslie-Hughes
           2010 Nikolay Sivov for CodeWeavers
License: LGPL-2.1+

Files: mingw-w64-headers/include/msxml2did.h
Copyright: 2005 Vijay Kiran Kamuju
           2008 Alistair Leslie-Hughes
License: LGPL-2.1+

Files: mingw-w64-headers/include/msxml6did.h
Copyright: 2010 Nikolay Sivov for CodeWeavers
License: LGPL-2.1+

Files: mingw-w64-headers/include/qedit.idl
Copyright: 2008 Google (Lei Zhang)
License: LGPL-2.1+

Files: mingw-w64-headers/include/xinput.h
Copyright: 2008 Andrew Fenn
License: LGPL-2.1+

Files: mingw-w64-headers/include/GL/*
Copyright: 2013-2014 The Khronos Group Inc.
License: expat

Files: mingw-w64-headers/include/audioclient.idl
       mingw-w64-headers/include/audiopolicy.idl
       mingw-w64-headers/include/devicetopology.idl
       mingw-w64-headers/include/endpointvolume.idl
       mingw-w64-headers/include/mmdeviceapi.idl
       mingw-w64-headers/include/propkeydef.h
       mingw-w64-headers/include/propsys.idl
       mingw-w64-headers/include/structuredquerycondition.idl
Copyright: 2009 Maarten Lankhorst
License: LGPL-2.1+

Files: mingw-w64-headers/include/corerror.h
Copyright: 2008 James Hawkins
           2014 Kai Tietz
License: LGPL-2.1+

Files: mingw-w64-headers/include/ctfutb.idl
Copyright: 2010 Justin Chevrier
License: LGPL-2.1+

Files: mingw-w64-headers/include/downloadmgr.idl
Copyright: 2005 Jacek Caban
License: LGPL-2.1+

Files: mingw-w64-headers/include/fusion.idl
Copyright: 2008 James Hawkins
License: LGPL-2.1+

Files: mingw-w64-headers/include/icftypes.idl
       mingw-w64-headers/include/netfw.idl
Copyright: 2007 Jeff Latimer
License: LGPL-2.1+

Files: mingw-w64-headers/include/knownfolders.h
       mingw-w64-headers/include/windows.applicationmodel.idl
       mingw-w64-headers/include/windows.storage.idl
Copyright: 2010, 2023 Hans Leidekker for CodeWeavers
License: LGPL-2.1+

Files: mingw-w64-headers/include/mfmediaengine.idl
       mingw-w64-headers/include/windows.storage.streams.idl
Copyright: 2019, 2021 Jactry Zeng for CodeWeavers
License: LGPL-2.1+

Files: mingw-w64-headers/include/mscat.h
       mingw-w64-headers/include/rpcsal.h
       mingw-w64-headers/include/winhttp.h
       mingw-w64-headers/include/winineti.h
Copyright: 2004, 2007, 2011 Francois Gouget
License: LGPL-2.1+

Files: mingw-w64-headers/include/mscoree.idl
Copyright: 2007 Francois Gouget
           2008 Alistair Leslie-Hughes
License: LGPL-2.1+

Files: mingw-w64-headers/include/msctf.idl
Copyright: 2008 Aric Stewart, CodeWeavers
License: LGPL-2.1+

Files: mingw-w64-headers/include/propkey.h
Copyright: 2010 Maarten Lankhorst for CodeWeavers
License: LGPL-2.1+

Files: mingw-w64-headers/include/propvarutil.h
Copyright: 2008 James Hawkins for CodeWeavers
License: LGPL-2.1+

Files: mingw-w64-headers/include/t2embapi.h
Copyright: 2009 Andrew Nguyen
License: LGPL-2.1+

Files: mingw-w64-headers/include/taskschd.idl
       mingw-w64-headers/tlb/oleacc.dll.idl
Copyright: 2013 Dmitry Timoshkov
License: LGPL-2.1+

Files: mingw-w64-headers/include/textstor.idl
Copyright: 2009 Aric Stewart, CodeWeavers
License: LGPL-2.1+

Files: mingw-w64-headers/include/wincodec.idl
Copyright: 2009 Vincent Povirk for CodeWeavers
License: LGPL-2.1+

Files: mingw-w64-headers/include/winddiui.h
Copyright: 2007 Marcel Partap
License: LGPL-2.1+

Files: mingw-w64-headers/include/windows.applicationmodel.core.idl
       mingw-w64-headers/include/windows.devices.haptics.idl
       mingw-w64-headers/include/windows.devices.power.idl
       mingw-w64-headers/include/windows.foundation.numerics.idl
       mingw-w64-headers/include/windows.gaming.input.custom.idl
       mingw-w64-headers/include/windows.gaming.input.forcefeedback.idl
       mingw-w64-headers/include/windows.gaming.input.idl
       mingw-w64-headers/include/windows.globalization.idl
       mingw-w64-headers/include/windows.management.deployment.idl
       mingw-w64-headers/include/windows.system.idl
       mingw-w64-headers/include/windows.system.power.idl
       mingw-w64-headers/include/windows.system.profile.idl
       mingw-w64-headers/include/windows.system.userprofile.idl
Copyright: 2021-2023 Rémi Bernon for CodeWeavers
License: LGPL-2.1+

Files: mingw-w64-headers/include/windows.devices.bluetooth.idl
       mingw-w64-headers/include/windows.devices.radio.idl
       mingw-w64-headers/include/windows.devices.usb.idl
       mingw-w64-headers/include/windows.graphics.capture.idl
       mingw-w64-headers/include/windows.graphics.capture.interop.idl
       mingw-w64-headers/include/windows.graphics.directx.direct3d11.idl
       mingw-w64-headers/include/windows.graphics.directx.idl
       mingw-w64-headers/include/windows.graphics.effects.idl
       mingw-w64-headers/include/windows.graphics.holographic.idl
       mingw-w64-headers/include/windows.media.closedcaptioning.idl
       mingw-w64-headers/include/windows.networking.connectivity.idl
       mingw-w64-headers/include/windows.networking.idl
       mingw-w64-headers/include/windows.perception.spatial.idl
       mingw-w64-headers/include/windows.perception.spatial.surfaces.idl
       mingw-w64-headers/include/windows.security.authentication.onlineid.idl
       mingw-w64-headers/include/windows.security.credentials.idl
       mingw-w64-headers/include/windows.security.credentials.ui.idl
       mingw-w64-headers/include/windows.security.isolation.idl
       mingw-w64-headers/include/windows.storage.fileproperties.idl
       mingw-w64-headers/include/windows.storage.search.idl
       mingw-w64-headers/include/windows.system.profile.systemmanufacturers.idl
       mingw-w64-headers/include/windows.ui.composition.idl
       mingw-w64-headers/include/windows.ui.composition.interop.idl
       mingw-w64-headers/include/windows.ui.core.idl
       mingw-w64-headers/include/windows.ui.idl
       mingw-w64-headers/include/windows.ui.viewmanagement.idl
Copyright: 2022-2024 Mohamad Al-Jaf
License: LGPL-2.1+

Files: mingw-w64-headers/include/windows.devices.enumeration.idl
Copyright: 2021 Gijs Vermeulen
License: LGPL-2.1+

Files: mingw-w64-headers/include/windows.devices.geolocation.idl
Copyright: 2023 Fabian Maurer
License: LGPL-2.1+

Files: mingw-w64-headers/include/windows.foundation.metadata.idl
Copyright: 2022 Zhiyi Zhang for CodeWeavers
License: LGPL-2.1+

Files: mingw-w64-headers/include/windows.gaming.ui.idl
       mingw-w64-headers/include/windows.security.exchangeactivesyncprovisioning.idl
Copyright: 2021-2022 Paul Gofman for CodeWeavers
License: LGPL-2.1+

Files: mingw-w64-headers/include/windows.media.devices.idl
Copyright: 2020 Rémi Bernon for CodeWeavers
           2021 Andrew Eikum for CodeWeavers
License: LGPL-2.1+

Files: mingw-w64-headers/include/windows.media.speechrecognition.idl
Copyright: 2022 Bernhard Kölbl
License: LGPL-2.1+

Files: mingw-w64-headers/include/windows.security.cryptography.idl
       mingw-w64-headers/include/windows.system.threading.idl
Copyright: 2022 Nikolay Sivov for CodeWeavers
License: LGPL-2.1+

Files: mingw-w64-headers/include/wmsbuffer.idl
       mingw-w64-headers/include/wmsdkidl.idl
Copyright: 2012 André Hentschel
License: LGPL-2.1+

Files: mingw-w64-headers/include/xmldom.idl
Copyright: 2005 Mike McCormack
License: LGPL-2.1+

Files: mingw-w64-headers/include/xmldso.idl
Copyright: 2005 Vijay Kiran Kamuju
License: LGPL-2.1+

Files: mingw-w64-headers/include/xmllite.idl
Copyright: 2010 Nikolay Sivov
License: LGPL-2.1+

Files: mingw-w64-headers/testcases/test_windowsnumerics.cpp
Copyright: 2022 Alvin Wong
License: expat

Files: mingw-w64-headers/tlb/stdole2.idl
Copyright: 2003 Robert Shearman
           2005 Huw Davies
License: LGPL-2.1+

Files: mingw-w64-libraries/libmangle/*
Copyright: 2009, 2010 mingw-w64 project
License: expat

Files: mingw-w64-libraries/pseh/*
Copyright: 2004/2005, 2008, 2009, 2010 KJK::Hyperion
License: expat

Files: mingw-w64-libraries/winpthreads/*
Copyright: 2011-2016 mingw-w64 project
License: expat

Files: mingw-w64-libraries/winpthreads/build-aux/windres-rc
Copyright: Microsoft Corporation
License: expat

Files: mingw-w64-libraries/winpthreads/include/pthread.h
       mingw-w64-libraries/winpthreads/include/pthread_compat.h
Copyright: 2010 Lockless Inc.
License: BSD-3-clause-Lockless
 Redistribution and use in source and binary forms, with or without
 modification, are permitted provided that the following conditions
 are met:
 .
  * Redistributions of source code must retain the above copyright
    notice, this list of conditions and the following disclaimer.
  * Redistributions in binary form must reproduce the above copyright
    notice, this list of conditions and the following disclaimer in
    the documentation and/or other materials provided with the
    distribution.
  * Neither the name of Lockless Inc. nor the names of its
    contributors may be used to endorse or promote products derived
    from this software without specific prior written permission.
 .
 THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 "AS IS" AN ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
 INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
 BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS
 OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED
 AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY
 WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 POSSIBILITY OF SUCH DAMAGE.

Files: mingw-w64-libraries/winpthreads/src/clock.c
       mingw-w64-libraries/winpthreads/src/nanosleep.c
Copyright: public-domain
License: public-domain

Files: mingw-w64-libraries/winpthreads/src/libgcc/dll_math.c
Copyright: 1992, 1993 The Regents of the University of California
License: BSD-3-clause

Files: mingw-w64-libraries/winpthreads/tests_pthread/*
Copyright: 1998 John E. Bossom
	   1999, 2005 Pthreads-win32 contributors
License: LGPL-2+

Files: mingw-w64-libraries/winstorecompat/*
Copyright: 2013-2016, 2018, 2022 mingw-w64 project
License: expat

Files: mingw-w64-tools/gendef/*
Copyright: 2009-2016 mingw-w64 project
License: GPL-3+

Files: mingw-w64-tools/genidl/*
Copyright: 2009-2016 mingw-w64 project
License: GPL-3+

Files: mingw-w64-tools/genpeimg/*
Copyright: 2009-2016 mingw-w64 project
License: GPL-3+

Files: mingw-w64-tools/widl/*
Copyright: 1996, 2000, 2002, 2010, 2017 Alexandre Julliard
           1998-2000 Bertho A. Stultiens
           1999 Corel Corporation
           1999 Patrick Stridvall
           1999 Rein Klazes
           2001-2003 Jon Griffiths
           2002, 2004 Ove Kaaven
           2004 Alastair Bridgewater
           2004 Mike McCormack
           2004, 2005 Huw Davies
           2005-2006 Eric Kohl
           2005-2008 Robert Shearman
           2006 Jacek Caban for CodeWeavers
           2015, 2016 Dmitry Timoshkov
           2023 Mohamad Al-Jaf
           2023 Vitaly Lipatov
           The Wine project
License: LGPL-2.1+

Files: mingw-w64-tools/widl/src/port/getopt*.c
Copyright: 1987-2002 Free Software Foundation, Inc.
License: LGPL-2.1+

Files: mingw-w64-tools/widl/src/port/port.c
Copyright: 1991, 1992, 1996, 1998 Free Software Foundation, Inc.
License: LGPL-2+

Files: debian/*
Copyright: 2009, 2010 Robert Millan
           2010-2020, 2022-2025 Stephen Kitt <skitt@debian.org>
           2022 Konstantin Demin
           2023 John Scott <jscott@posteo.net>
License: GPL-2+

Files: debian/pkg-config-crosswrapper
Copyright: 2004, 2005 Tollef Fog Heen <tfheen@err.no>
License: GPL-2+

Files: debian/*widl.1
Copyright: 1993-2013 The Wine project authors
License: LGPL-2.1+


License: BSD-3-clause
 Redistribution and use in source and binary forms, with or without
 modification, are permitted provided that the following conditions
 are met:
 1. Redistributions of source code must retain the above copyright
    notice, this list of conditions and the following disclaimer.
 2. Redistributions in binary form must reproduce the above copyright
    notice, this list of conditions and the following disclaimer in
    the documentation and/or other materials provided with the
    distribution.
 4. Neither the name of the University nor the names of its
    contributors may be used to endorse or promote products derived
    from this software without specific prior written permission.
 .
 THIS SOFTWARE IS PROVIDED BY THE REGENTS AND CONTRIBUTORS ``AS IS''
 AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A
 PARTICULAR PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE REGENTS OR
 CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

License: LGPL-2+
 On Debian systems the full text of the GNU Library General Public
 License Version 2 can be found in the
 `/usr/share/common-licenses/LGPL-2' file.

License: LGPL-2.1+
 On Debian systems the full text of the GNU Lesser General Public
 License Version 2.1 can be found in the
 `/usr/share/common-licenses/LGPL-2.1' file.

License: GPL-2+
 On Debian systems the full text of the GNU General Public
 License Version 2 can be found in the
 `/usr/share/common-licenses/GPL-2' file.

License: GPL-3+
 On Debian systems the full text of the GNU General Public
 License Version 3 can be found in the
 `/usr/share/common-licenses/GPL-3' file.

License: expat
 Permission is hereby granted, free of charge, to any person obtaining
 a copy of this software and associated documentation files (the
 "Software"), to deal in the Software without restriction, including
 without limitation the rights to use, copy, modify, merge, publish,
 distribute, sublicense, and/or sell copies of the Software, and to
 permit persons to whom the Software is furnished to do so, subject to
 the following conditions:
 .
 The above copyright notice and this permission notice shall be
 included in all copies or substantial portions of the Software.
 .
 THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS
 BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN
 ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
 CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 SOFTWARE.

License: BSD-2-clause-NetBSD
 Redistribution and use in source and binary forms, with or without
 modification, are permitted provided that the following conditions
 are met:
 1. Redistributions of source code must retain the above copyright
    notice, this list of conditions and the following disclaimer.
 2. Redistributions in binary form must reproduce the above copyright
    notice, this list of conditions and the following disclaimer in
    the documentation and/or other materials provided with the
    distribution.
 .
 THIS SOFTWARE IS PROVIDED BY THE NETBSD FOUNDATION, INC. AND
 CONTRIBUTORS ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES,
 INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
 MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 IN NO EVENT SHALL THE FOUNDATION OR CONTRIBUTORS BE LIABLE FOR ANY
 DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE
 GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER
 IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR
 OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN
 IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

License: ISC
 Permission to use, copy, modify, and distribute this software for any
 purpose with or without fee is hereby granted, provided that the
 above copyright notice and this permission notice appear in all
 copies.
 .
 THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL
 WARRANTIES WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED
 WARRANTIES OF MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE
 AUTHOR BE LIABLE FOR ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL
 DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR
 PROFITS, WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER
 TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION WITH THE USE OR
 PERFORMANCE OF THIS SOFTWARE.

License: public-domain
 This file has no copyright assigned and is placed in the Public
 Domain.

License: NCSA-LLVM
 Permission is hereby granted, free of charge, to any person obtaining a copy of
 this software and associated documentation files (the "Software"), to deal with
 the Software without restriction, including without limitation the rights to
 use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
 of the Software, and to permit persons to whom the Software is furnished to do
 so, subject to the following conditions:
 .
    * Redistributions of source code must retain the above copyright notice,
      this list of conditions and the following disclaimers.
 .
    * Redistributions in binary form must reproduce the above copyright notice,
      this list of conditions and the following disclaimers in the
      documentation and/or other materials provided with the distribution.
 .
    * Neither the names of the LLVM Team, University of Illinois at
      Urbana-Champaign, nor the names of its contributors may be used to
      endorse or promote products derived from this Software without specific
      prior written permission.
 .
 THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNES S
 FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL THE
 CONTRIBUTORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS WITH THE
 SOFTWARE.



~~~~~~~~

[Back to contents](#contents)

<a name="section-13"></a>

## 13 · GCC Runtime

The Windows x64 build uses GCC 14 with MinGW-w64 POSIX threads. The notice below matches Debian’s `gcc-mingw-w64-x86-64-posix-runtime` package, version `14.2.0-19+27+b1`, which shares its copyright file with `gcc-mingw-w64-base`. References to GCC 9 identify the source of Debian’s historical copyright text. The compiler used for this build was GCC 14.

The following material includes the GCC Runtime Library Exception 3.1 and GNU GPL version 3. The exception applies to qualifying runtime components. See [section 17](#section-17) for ISO DataMosh’s own license.

~~~~~~~~text
GCC_RUNTIME_NOTICES.txt

This work was packaged for Debian by:

    Stephen Kitt <skitt@debian.org> on Tue, 07 Sep 2010 15:57:34 +0200

It is based on the gcc-9-source package maintained by the Debian GCC
Maintainers <debian-gcc@lists.debian.org>.

The following is reproduced from the copyright file in gcc-9-source:

This is the Debian GNU/Linux prepackaged version of the GNU compiler
collection, containing Ada, C, C++, D, Fortran 95, Go, Objective-C,
Objective-C++, and Modula-2 compilers, documentation, and support
libraries.  In addition, Debian provides the gm2 compiler, either in
the same source package, or built from a separate same source package.
Packaging is done by the Debian GCC Maintainers
<debian-gcc@lists.debian.org>, with sources obtained from:

  ftp://gcc.gnu.org/pub/gcc/releases/  (for full releases)
  svn://gcc.gnu.org/svn/gcc/           (for prereleases)
  ftp://sourceware.org/pub/newlib/     (for newlib)
  git://git.savannah.gnu.org/gm2.git   (for Modula-2)

The current gcc-9 source package is taken from the SVN gcc-9-branch.

Changes: See changelog.Debian.gz

Debian splits the GNU Compiler Collection into packages for each language,
library, and documentation as follows:

Language       Compiler package  Library package    Documentation
---------------------------------------------------------------------------
Ada            gnat-9          libgnat-9          gnat-9-doc
BRIG           gccbrig-9       libhsail-rt0
C              gcc-9                              gcc-9-doc
C++            g++-9           libstdc++6         libstdc++6-9-doc
D              gdc-9
Fortran 95     gfortran-9      libgfortran3       gfortran-9-doc
Go             gccgo-9         libgo0
Objective C    gobjc-9         libobjc2
Objective C++  gobjc++-9
Modula-2       gm2-9           libgm2

For some language run-time libraries, Debian provides source files,
development files, debugging symbols and libraries containing position-
independent code in separate packages:

Language  Sources      Development   Debugging            Position-Independent
------------------------------------------------------------------------------
C++                                  libstdc++6-9-dbg  libstdc++6-9-pic
D         libphobos-9-dev

Additional packages include:

All languages:
libgcc1, libgcc2, libgcc4       GCC intrinsics (platform-dependent)
gcc-9-base                    Base files common to all compilers
gcc-9-soft-float              Software floating point (ARM only)
gcc-9-source                  The sources with patches

Ada:
libgnatvsn-dev, libgnatvsn9   GNAT version library

C:
cpp-9, cpp-9-doc            GNU C Preprocessor
libssp0-dev, libssp0            GCC stack smashing protection library
libquadmath0                    Math routines for the __float128 type
fixincludes                     Fix non-ANSI header files

C, C++ and Fortran 95:
libgomp1-dev, libgomp1		GCC OpenMP (GOMP) support library
libitm1-dev, libitm1		GNU Transactional Memory Library

Biarch support: On some 64-bit platforms which can also run 32-bit code,
Debian provides additional packages containing 32-bit versions of some
libraries.  These packages have names beginning with 'lib32' instead of
'lib', for example lib32stdc++6.  Similarly, on some 32-bit platforms which
can also run 64-bit code, Debian provides additional packages with names
beginning with 'lib64' instead of 'lib'.  These packages contain 64-bit
versions of the libraries.  (At this time, not all platforms and not all
libraries support biarch.)  The license terms for these lib32 or lib64
packages are identical to the ones for the lib packages.


COPYRIGHT STATEMENTS AND LICENSING TERMS


GCC is Copyright (C) 1986, 1987, 1988, 1989, 1990, 1991, 1992, 1993, 1994,
1995, 1996, 1997, 1998, 1999, 2000, 2001, 2002, 2003, 2004, 2005, 2006, 2007,
2008, 2009, 2010, 2011, 2012, 2013, 2014, 2015, 2016, 2017, 2018, 2019
Free Software Foundation, Inc.

GCC is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License as published by the Free
Software Foundation; either version 3, or (at your option) any later
version.

GCC is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or
FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
for more details.

Files that have exception clauses are licensed under the terms of the
GNU General Public License; either version 3, or (at your option) any
later version.

On Debian GNU/Linux systems, the complete text of the GNU General
Public License is in `/usr/share/common-licenses/GPL', version 3 of this
license in `/usr/share/common-licenses/GPL-3'.

The following runtime libraries are licensed under the terms of the
GNU General Public License (v3 or later) with version 3.1 of the GCC
Runtime Library Exception (included in this file):

 - libgcc (libgcc/, gcc/libgcc2.[ch], gcc/unwind*, gcc/gthr*,
   gcc/coretypes.h, gcc/crtstuff.c, gcc/defaults.h, gcc/dwarf2.h,
   gcc/emults.c, gcc/gbl-ctors.h, gcc/gcov-io.h, gcc/libgcov.c,
   gcc/tsystem.h, gcc/typeclass.h).
 - libatomic
 - libdecnumber
 - libgomp
 - libitm
 - libssp
 - libstdc++-v3
 - libobjc
 - libgfortran
 - The libgnat-9 Ada support library and libgnatvsn library.
 - Various config files in gcc/config/ used in runtime libraries.
 - libvtv

The libbacktrace library is licensed under the following terms:

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are
met:

    (1) Redistributions of source code must retain the above copyright
    notice, this list of conditions and the following disclaimer. 

    (2) Redistributions in binary form must reproduce the above copyright
    notice, this list of conditions and the following disclaimer in
    the documentation and/or other materials provided with the
    distribution.  
    
    (3) The name of the author may not be used to
    endorse or promote products derived from this software without
    specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT,
INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT,
STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING
IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
POSSIBILITY OF SUCH DAMAGE.


The libsanitizer libraries (libasan, liblsan, libtsan, libubsan) are
licensed under the following terms:

Copyright (c) 2009-2014 by the LLVM contributors.

All rights reserved.

Developed by:

    LLVM Team

    University of Illinois at Urbana-Champaign

    http://llvm.org

Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal with
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so, subject to the following conditions:

    * Redistributions of source code must retain the above copyright notice,
      this list of conditions and the following disclaimers.

    * Redistributions in binary form must reproduce the above copyright notice,
      this list of conditions and the following disclaimers in the
      documentation and/or other materials provided with the distribution.

    * Neither the names of the LLVM Team, University of Illinois at
      Urbana-Champaign, nor the names of its contributors may be used to
      endorse or promote products derived from this Software without specific
      prior written permission.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS
FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL THE
CONTRIBUTORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS WITH THE
SOFTWARE.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.


The libffi library is licensed under the following terms:

    libffi - Copyright (c) 1996-2003  Red Hat, Inc.

    Permission is hereby granted, free of charge, to any person obtaining
    a copy of this software and associated documentation files (the
    ``Software''), to deal in the Software without restriction, including
    without limitation the rights to use, copy, modify, merge, publish,
    distribute, sublicense, and/or sell copies of the Software, and to
    permit persons to whom the Software is furnished to do so, subject to
    the following conditions:

    The above copyright notice and this permission notice shall be included
    in all copies or substantial portions of the Software.

    THE SOFTWARE IS PROVIDED ``AS IS'', WITHOUT WARRANTY OF ANY KIND, EXPRESS
    OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
    MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
    IN NO EVENT SHALL CYGNUS SOLUTIONS BE LIABLE FOR ANY CLAIM, DAMAGES OR
    OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
    ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
    OTHER DEALINGS IN THE SOFTWARE.


The documentation is licensed under the GNU Free Documentation License (v1.2).
On Debian GNU/Linux systems, the complete text of this license is in
`/usr/share/common-licenses/GFDL-1.2'.


GCC RUNTIME LIBRARY EXCEPTION

Version 3.1, 31 March 2009

Copyright (C) 2009 Free Software Foundation, Inc. <http://fsf.org/>

Everyone is permitted to copy and distribute verbatim copies of this
license document, but changing it is not allowed.

This GCC Runtime Library Exception ("Exception") is an additional
permission under section 7 of the GNU General Public License, version
3 ("GPLv3"). It applies to a given file (the "Runtime Library") that
bears a notice placed by the copyright holder of the file stating that
the file is governed by GPLv3 along with this Exception.

When you use GCC to compile a program, GCC may combine portions of
certain GCC header files and runtime libraries with the compiled
program. The purpose of this Exception is to allow compilation of
non-GPL (including proprietary) programs to use, in this way, the
header files and runtime libraries covered by this Exception.

0. Definitions.

A file is an "Independent Module" if it either requires the Runtime
Library for execution after a Compilation Process, or makes use of an
interface provided by the Runtime Library, but is not otherwise based
on the Runtime Library.

"GCC" means a version of the GNU Compiler Collection, with or without
modifications, governed by version 3 (or a specified later version) of
the GNU General Public License (GPL) with the option of using any
subsequent versions published by the FSF.

"GPL-compatible Software" is software whose conditions of propagation,
modification and use would permit combination with GCC in accord with
the license of GCC.

"Target Code" refers to output from any compiler for a real or virtual
target processor architecture, in executable form or suitable for
input to an assembler, loader, linker and/or execution
phase. Notwithstanding that, Target Code does not include data in any
format that is used as a compiler intermediate representation, or used
for producing a compiler intermediate representation.

The "Compilation Process" transforms code entirely represented in
non-intermediate languages designed for human-written code, and/or in
Java Virtual Machine byte code, into Target Code. Thus, for example,
use of source code generators and preprocessors need not be considered
part of the Compilation Process, since the Compilation Process can be
understood as starting with the output of the generators or
preprocessors.

A Compilation Process is "Eligible" if it is done using GCC, alone or
with other GPL-compatible software, or if it is done without using any
work based on GCC. For example, using non-GPL-compatible Software to
optimize any GCC intermediate representations would not qualify as an
Eligible Compilation Process.

1. Grant of Additional Permission.

You have permission to propagate a work of Target Code formed by
combining the Runtime Library with Independent Modules, even if such
propagation would otherwise violate the terms of GPLv3, provided that
all Target Code was generated by Eligible Compilation Processes. You
may then convey such a combination under terms of your choice,
consistent with the licensing of the Independent Modules.

2. No Weakening of GCC Copyleft.

The availability of this Exception does not imply any general
presumption that third-party software is unaffected by the copyleft
requirements of the license of GCC.


libquadmath/*.[hc]:

   Copyright (C) 2010 Free Software Foundation, Inc.
   Written by Francois-Xavier Coudert  <fxcoudert@gcc.gnu.org>
   Written by Tobias Burnus  <burnus@net-b.de>

This file is part of the libiberty library.
Libiberty is free software; you can redistribute it and/or
modify it under the terms of the GNU Library General Public
License as published by the Free Software Foundation; either
version 2 of the License, or (at your option) any later version.

Libiberty is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
Library General Public License for more details.

libquadmath/math:

atanq.c, expm1q.c, j0q.c, j1q.c, log1pq.c, logq.c:
    Copyright 2001 by Stephen L. Moshier <moshier@na-net.ornl.gov> 

    This library is free software; you can redistribute it and/or
    modify it under the terms of the GNU Lesser General Public
    License as published by the Free Software Foundation; either
    version 2.1 of the License, or (at your option) any later version.

    This library is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
    Lesser General Public License for more details.

coshq.c, erfq.c, jnq.c, lgammaq.c, powq.c, roundq.c:
   Changes for 128-bit __float128 are
   Copyright (C) 2001 Stephen L. Moshier <moshier@na-net.ornl.gov>
   and are incorporated herein by permission of the author.  The author 
   reserves the right to distribute this material elsewhere under different
   copying permissions.  These modifications are distributed here under 
   the following terms:

    This library is free software; you can redistribute it and/or
    modify it under the terms of the GNU Lesser General Public
    License as published by the Free Software Foundation; either
    version 2.1 of the License, or (at your option) any later version.

    This library is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
    Lesser General Public License for more details.

ldexpq.c:
   * Conversion to long double by Ulrich Drepper,
   * Cygnus Support, drepper@cygnus.com.

cosq_kernel.c, expq.c, sincos_table.c, sincosq.c, sincosq_kernel.c,
sinq_kernel.c, truncq.c:
   Copyright (C) 1997, 1999 Free Software Foundation, Inc.

   The GNU C Library is free software; you can redistribute it and/or
   modify it under the terms of the GNU Lesser General Public
   License as published by the Free Software Foundation; either
   version 2.1 of the License, or (at your option) any later version.

   The GNU C Library is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
   Lesser General Public License for more details.

isinfq.c:
 * Written by J.T. Conklin <jtc@netbsd.org>.
 * Change for long double by Jakub Jelinek <jj@ultra.linux.cz>
 * Public domain.

llroundq.c, lroundq.c, tgammaq.c:
   Copyright (C) 1997, 1999, 2002, 2004 Free Software Foundation, Inc.
   This file is part of the GNU C Library.
   Contributed by Ulrich Drepper <drepper@cygnus.com>, 1997 and
                  Jakub Jelinek <jj@ultra.linux.cz>, 1999.

   The GNU C Library is free software; you can redistribute it and/or
   modify it under the terms of the GNU Lesser General Public
   License as published by the Free Software Foundation; either
   version 2.1 of the License, or (at your option) any later version.

   The GNU C Library is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
   Lesser General Public License for more details.

log10q.c:
   Cephes Math Library Release 2.2:  January, 1991
   Copyright 1984, 1991 by Stephen L. Moshier
   Adapted for glibc November, 2001

    This library is free software; you can redistribute it and/or
    modify it under the terms of the GNU Lesser General Public
    License as published by the Free Software Foundation; either
    version 2.1 of the License, or (at your option) any later version.

    This library is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
    Lesser General Public License for more details.

remaining files:

 * Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
 *
 * Developed at SunPro, a Sun Microsystems, Inc. business.
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.


gcc/go/gofrontend, libgo:

Copyright (c) 2009 The Go Authors. All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are
met:

   * Redistributions of source code must retain the above copyright
notice, this list of conditions and the following disclaimer.
   * Redistributions in binary form must reproduce the above
copyright notice, this list of conditions and the following disclaimer
in the documentation and/or other materials provided with the
distribution.
   * Neither the name of Google Inc. nor the names of its
contributors may be used to endorse or promote products derived from
this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
"AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.


D:
gdc-9                         GNU D Compiler
libphobos-9-dev               D standard runtime library

The D source package is made up of the following components.

The D front-end for GCC:
 - d/*

Copyright (C) 2004-2007 David Friedman
Modified by Vincenzo Ampolo, Michael Parrot, Iain Buclaw, (C) 2009, 2010

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

On Debian GNU/Linux systems, the complete text of the GNU General
Public License is in `/usr/share/common-licenses/GPL', version 2 of this
license in `/usr/share/common-licenses/GPL-2'.


The DMD Compiler implementation of the D programming language:
 - d/dmd/*

Copyright (c) 1999-2010 by Digital Mars
All Rights Reserved
written by Walter Bright
http://www.digitalmars.com
License for redistribution is by either the Artistic License or
the GNU General Public License (v1).

On Debian GNU/Linux systems, the complete text of the GNU General
Public License is in `/usr/share/common-licenses/GPL', the Artistic
license in `/usr/share/common-licenses/Artistic'.


The Zlib data compression library:
 - d/phobos/etc/c/zlib/*

 (C) 1995-2004 Jean-loup Gailly and Mark Adler

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.


The Phobos standard runtime library:
 - d/phobos/*

Unless otherwise marked within the file, each file in the source
is under the following licenses:

Copyright (C) 2004-2005 by Digital Mars, www.digitalmars.com
Written by Walter Bright

This software is provided 'as-is', without any express or implied
warranty. In no event will the authors be held liable for any damages
arising from the use of this software.

Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, in both source and binary form, subject to the following
restrictions:

 o  The origin of this software must not be misrepresented; you must not
    claim that you wrote the original software. If you use this software
    in a product, an acknowledgment in the product documentation would be
    appreciated but is not required.
 o  Altered source versions must be plainly marked as such, and must not
    be misrepresented as being the original software.
 o  This notice may not be removed or altered from any source
    distribution.

By plainly marking modifications, something along the lines of adding to each
file that has been changed a "Modified by Foo Bar" line
underneath the "Written by" line would be adequate.

The libhsail-rt library is licensed under the following terms:

   Copyright (C) 2015-2017 Free Software Foundation, Inc.
   Contributed by Pekka Jaaskelainen <pekka.jaaskelainen@parmance.com>
   for General Processor Tech.

   Permission is hereby granted, free of charge, to any person obtaining a
   copy of this software and associated documentation files
   (the "Software"), to deal in the Software without restriction, including
   without limitation the rights to use, copy, modify, merge, publish,
   distribute, sublicense, and/or sell copies of the Software, and to
   permit persons to whom the Software is furnished to do so, subject to
   the following conditions:

   The above copyright notice and this permission notice shall be included
   in all copies or substantial portions of the Software.

   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
   OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
   MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
   IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
   DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
   OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE
   USE OR OTHER DEALINGS IN THE SOFTWARE.

libhsail-rt/rt/fp16.c is licensed under the following terms:

   Copyright (C) 2008-2017 Free Software Foundation, Inc.
   Contributed by CodeSourcery.

   This file is free software; you can redistribute it and/or modify it
   under the terms of the GNU General Public License as published by the
   Free Software Foundation; either version 3, or (at your option) any
   later version.

   This file is distributed in the hope that it will be useful, but
   WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
   General Public License for more details.

   Under Section 7 of GPL version 3, you are granted additional
   permissions described in the GCC Runtime Library Exception, version
   3.1, as published by the Free Software Foundation.

   You should have received a copy of the GNU General Public License and
   a copy of the GCC Runtime Library Exception along with this program;
   see the files COPYING3 and COPYING.RUNTIME respectively.  If not, see
   <http://www.gnu.org/licenses/>.

gcc/gm2:
Copyright (C) 2007-2019 Free Software Foundation, Inc.
Contributed by Gaius Mulley <gaius@glam.ac.uk>.

This file is part of GNU Modula-2.

GNU Modula-2 is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 3, or (at your option)
any later version.

GNU Modula-2 is distributed in the hope that it will be useful, but
WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
General Public License for more details.

gcc/gm2/**/*.texi:
Copyright (C) 2000, 2001, 2002, 2003, 2004, 2005, 2006, 2007, 2008, 2009, 2010,
2011, 2012, 2012, 2013 Free Software Foundation, Inc.

Permission is granted to copy, distribute and/or modify this document
under the terms of the GNU Free Documentation License, Version 1.3 or
any later version published by the Free Software Foundation; with no
Invariant Sections, no Front-Cover Texts, and no Back-Cover Texts.

gcc/gm2/gm2-coroutines:
Copyright (C) 2002, 2003, 2004, 2005, 2006, 2007, 2008, 2009, 2010
              Free Software Foundation, Inc.

This library is free software; you can redistribute it and/or
modify it under the terms of the GNU Lesser General Public
License as published by the Free Software Foundation; either
version 2.1 of the License, or (at your option) any later version.

This library is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
Lesser General Public License for more details.

gcc/gm2/ulm-lib-gm2:
Copyright (C) 2004, 2005, 2006, 2007, 2008, 2009, 2010
              Free Software Foundation, Inc.

GNU Modula-2 is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License as published by the Free
Software Foundation; either version 3, or (at your option) any later
version.

This file was originally part of the University of Ulm library

Ulm's Modula-2 Library
Copyright (C) 1984, 1985, 1986, 1987, 1988, 1989, 1990, 1991, 1992, 1993,
1994, 1995, 1996, 1997, 1998, 1999, 2000, 2001, 2002, 2003, 2004, 2005
by University of Ulm, SAI, D-89069 Ulm, Germany

gcc/gm2/ulm-lib-gm2/std/M2RTS.mod:
gcc/gm2/ulm-lib-gm2/std/Storage.mod:
gcc/gm2/ulm-lib-gm2/std/RTExceptions.mod:

Copyright (C) 2005, 2006, 2007, 2008, 2009, 2010 Free Software Foundation, Inc.

This library is free software; you can redistribute it and/or
modify it under the terms of the GNU Lesser General Public
License as published by the Free Software Foundation; either
version 2.1 of the License, or (at your option) any later version.

This library is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
Lesser General Public License for more details.

gcc/gm2/gm2-libs:
Copyright (C) 2001, 2002, 2003, 2004, 2005, 2006, 2007, 2008, 2009, 2010
Free Software Foundation, Inc.

This library is free software; you can redistribute it and/or
modify it under the terms of the GNU Lesser General Public
License as published by the Free Software Foundation; either
version 2.1 of the License, or (at your option) any later version.

This library is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
Lesser General Public License for more details.

./gm2-libs/cbuiltin.def:
./gm2-libs/MathLib0.def:
./gm2-libs/SYSTEM.def:
./gm2-libs/sckt.def:
./gm2-libs/Indexing.def:
./gm2-libs/Builtins.mod:
./gm2-libs/SFIO.mod:
./gm2-libs/MathLib0.mod:
./gm2-libs/gdbif.mod:
./gm2-libs/M2EXCEPTION.mod:
./gm2-libs/SFIO.def:
./gm2-libs/StringConvert.mod:
./gm2-libs/StringConvert.def:
./gm2-libs/config-host.in:
./gm2-libs/Indexing.mod:
./gm2-libs/errno.def:

Copyright (C) 2001-2019 Free Software Foundation, Inc.
Contributed by Gaius Mulley <gaius.mulley@southwales.ac.uk>.

GNU Modula-2 is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 3, or (at your option)
any later version.

GNU Modula-2 is distributed in the hope that it will be useful, but
WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
General Public License for more details.

./gm2-libs/M2EXCEPTION.def:
Library module defined by the International Standard
Information technology - programming languages
BS ISO/IEC 10514-1:1996E Part 1: Modula-2, Base Language.

Copyright ISO/IEC (International Organization for Standardization
and International Electrotechnical Commission) 1996, 1997, 1998,
1999, 2000, 2001, 2002, 2003, 2004, 2005, 2006, 2007, 2008, 2009, 2010
   
gcc/gm2/gm2-libiberty/:
Copyright (C) 2001, 2002, 2003, 2004, 2005, 2006, 2007, 2008, 2009, 2010
              Free Software Foundation, Inc.

GNU Modula-2 is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License as published by the Free
Software Foundation; either version 3, or (at your option) any later
version.

GNU Modula-2 is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or
FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
for more details.

gcc/gm2/gm2-libs-iso/:
This has a mix of licenses, both LGPL-2.1 and GPL-3.0, plus the apparently
unmodified definition modules from ISO/IEC.

gcc/gm2/gm2-libs-iso/*.def:

Library module defined by the International Standard
Information technology - programming languages
BS ISO/IEC 10514-1:1996E Part 1: Modula-2, Base Language.

Copyright ISO/IEC (International Organization for Standardization
and International Electrotechnical Commission) 1996, 1997, 1998,
1999, 2000, 2001, 2002, 2003, 2004, 2005, 2006, 2007, 2008, 2009, 2010

gcc/gm2/gm2-libs-iso/*.def:

Copyright (C) 2008, 2009, 2010 Free Software Foundation, Inc.

gcc/gm2/gm2-libs-iso/*.def:
This library is free software; you can redistribute it and/or
modify it under the terms of the GNU Lesser General Public
License as published by the Free Software Foundation; either
version 2.1 of the License, or (at your option) any later version.

This library is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
Lesser General Public License for more details.

gcc/gm2/gm2-libs-iso/*.mod:

Copyright (C) 2012 Free Software Foundation, Inc.

GNU Modula-2 is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License as published by the Free
Software Foundation; either version 3, or (at your option) any later
version.

GNU Modula-2 is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or
FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
for more details.

gcc/gm2/gm2-libs-iso/*.mod:

Copyright (C) 2009, 2010 Free Software Foundation, Inc.

This library is free software; you can redistribute it and/or
modify it under the terms of the GNU Lesser General Public
License as published by the Free Software Foundation; either
version 2.1 of the License, or (at your option) any later version.

This library is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
Lesser General Public License for more details.

gcc/gm2/gm2-libs-min/*:
Copyright (C) 2001-2019 Free Software Foundation, Inc.
mix of GPL-3.0 and LGPL-3.0

gcc/gm2/gm2-libs-pim/*:
Copyright (C) 2001-2019 Free Software Foundation, Inc.
mix of GPL-3.0 and LGPL-2.1/3

gcc/gm2/gm2-libs-ch/*:
Copyright (C) 2001-2019 Free Software Foundation, Inc.
mix of GPL-3.0 and LGPL-2.1/3

gcc/gm2/examples:
Copyright (C) 2005-2015 Free Software Foundation, Inc.
Mix of LGPL-2.1 and GPL-3.0.

gcc/gm2/images:
GPL-3+

gcc/gm2/el/gm2-mode.el:
;; Everyone is granted permission to copy, modify and redistribute
;; GNU Emacs, but only under the conditions described in the
;; GNU Emacs General Public License.   A copy of this license is
;; supposed to have been given to you along with GNU Emacs so you
;; can know your rights and responsibilities.  It should be in a
;; file named COPYING.  Among other things, the copyright notice
;; and this notice must be preserved on all copies.

gcc/gm2/mc-boot/:
Copyright (C) 2001-2018 Free Software Foundation, Inc.
Contributed by Gaius Mulley <gaius@glam.ac.uk>.
Mix of GPL-3 and LGPL-2.1.

gcc/testsuite/gm2/:
Copyright (C) 2001-2019 Free Software Foundation, Inc.
Mix of GPL-2+ and GPL-3+

libgm2:

libgm2/libiso/:
Copyright (C) 2008, 2009, 2010 Free Software Foundation, Inc.

This library is free software; you can redistribute it and/or
modify it under the terms of the GNU Lesser General Public
License as published by the Free Software Foundation; either
version 2.1 of the License, or (at your option) any later version.

This library is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
Lesser General Public License for more details.

libgm2/libpim/:
Copyright (C) 2005-2014 Free Software Foundation, Inc.
Mix of LGPL-2.1, LGPL-3 and GPL-3.

libgm2/liblog/:
Copyright (C) 2005-2018 Free Software Foundation, Inc.
Mix of LGPL-2.1 and LGPL-3.

libgm2/libpth/:
Copyright: (C) 1999-2006 Ralf S. Engelschall <rse@gnu.org>
License: LGPL-2.1+
 This library is free software; you can redistribute it and/or
 modify it under the terms of the GNU Library General Public
 License as published by the Free Software Foundation; either
 version 2.1 of the License, or (at your option) any later version.
 .
 This library is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 Library General Public License for more details.

libgm2/libulm/:
Copyright (C) 2001, 2002, 2003, 2004, 2005, 2006, 2007, 2008, 2009, 2010
              Free Software Foundation, Inc.

GNU Modula-2 is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License as published by the Free
Software Foundation; either version 3, or (at your option) any later
version.

GNU Modula-2 is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or
FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
for more details.

libgm2/libcor/:
Copyright (C) 2005-2019 Free Software Foundation, Inc.
Contributed by Gaius Mulley <gaius@glam.ac.uk>.

GNU Modula-2 is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 3, or (at your option)
any later version.

GNU Modula-2 is distributed in the hope that it will be useful, but
WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
General Public License for more details.

libgm2/libmin/:
Copyright (C) 2010, 2011, 2012, 2013 Free Software Foundation, Inc.

GNU Modula-2 is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License as published by the Free
Software Foundation; either version 3, or (at your option) any later
version.

GNU Modula-2 is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or
FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
for more details.

libgm2/p2c/:
Copyright (C) 2000, 2001, 2002, 2003, 2004, 2005, 2006, 2007, 2008, 2009, 2010
              Free Software Foundation, Inc.

GNU Modula-2 is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 3, or (at your option)
any later version.

GNU Modula-2 is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

newlib-X.Y.Z/:

Upstream Authors:
newlib@sources.redhat.com
Jeff Johnston <jjohnstn@redhat.com>
Tom Fitzsimmons <fitzsim@redhat.com>

The newlib subdirectory is a collection of software from several sources.
Each file may have its own copyright/license that is embedded in the source 
file.

This list documents those licenses which are more restrictive than
a BSD-like license or require the copyright notice
to be duplicated in documentation and/or other materials associated with
the distribution.  Certain licenses documented here only apply to
specific targets.  Certain clauses only apply if you are building the
code as part of your binary.

Note that this list may omit certain licenses that
only pertain to the copying/modifying of the individual source code. 
If you are distributing the source code, then you do not need to
worry about these omitted licenses, so long as you do not modify the
copyright information already in place.

Parts of this work are licensed under the terms of the GNU General
Public License. On Debian systems, the complete text of this license
can be found in /usr/share/common-licenses/GPL.

Parts of this work are licensed under the terms of the GNU Library
General Public License. On Debian systems, the complete text of this
license be found in /usr/share/common-licenses/LGPL.

(1) University of California, Berkeley

[1a]

Copyright (c) 1990 The Regents of the University of California.
All rights reserved.

Redistribution and use in source and binary forms are permitted
provided that the above copyright notice and this paragraph are
duplicated in all such forms and that any documentation,
and other materials related to such distribution and use 
acknowledge that the software was developed
by the University of California, Berkeley.  The name of the
University may not be used to endorse or promote products derived
from this software without specific prior written permission.
THIS SOFTWARE IS PROVIDED ``AS IS'' AND WITHOUT ANY EXPRESS OR
IMPLIED WARRANTIES, INCLUDING, WITHOUT LIMITATION, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE.

[1b]

Copyright (c) 1990 The Regents of the University of California.
All rights reserved.

Redistribution and use in source and binary forms are permitted
provided that the above copyright notice and this paragraph are
duplicated in all such forms and that any documentation,
advertising materials, and other materials related to such
distribution and use acknowledge that the software was developed
by the University of California, Berkeley.  The name of the
University may not be used to endorse or promote products derived
from this software without specific prior written permission.
THIS SOFTWARE IS PROVIDED ``AS IS'' AND WITHOUT ANY EXPRESS OR
IMPLIED WARRANTIES, INCLUDING, WITHOUT LIMITATION, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE.

[1c]

Copyright (c) 1981, 1983, 1986, 1988, 1989, 1991, 1992, 1993, 1994 
The Regents of the University of California.
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.
3. All advertising materials mentioning features or use of this software
   must display the following acknowledgement:
     This product includes software developed by the University of
     California, Berkeley and its contributors.
4. Neither the name of the University nor the names of its contributors
   may be used to endorse or promote products derived from this software
   without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE REGENTS AND CONTRIBUTORS ``AS IS'' AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED.  IN NO EVENT SHALL THE REGENTS OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
SUCH DAMAGE.

[1d]

Copyright (c) 1988, 1990, 1993 Regents of the University of California.
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.
3. Neither the name of the University nor the names of its contributors
   may be used to endorse or promote products derived from this software
   without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE REGENTS AND CONTRIBUTORS ``AS IS'' AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED.  IN NO EVENT SHALL THE REGENTS OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
SUCH DAMAGE.

[1e]

Copyright (c) 1982, 1986, 1989, 1991, 1993, 1994
The Regents of the University of California.  All rights reserved.
(c) UNIX System Laboratories, Inc.
All or some portions of this file are derived from material licensed
to the University of California by American Telephone and Telegraph
Co. or Unix System Laboratories, Inc. and are reproduced herein with
the permission of UNIX System Laboratories, Inc.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.
3. All advertising materials mentioning features or use of this software
   must display the following acknowledgement:
     This product includes software developed by the University of
     California, Berkeley and its contributors.
4. Neither the name of the University nor the names of its contributors
   may be used to endorse or promote products derived from this software
   without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE REGENTS AND CONTRIBUTORS ``AS IS'' AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED.  IN NO EVENT SHALL THE REGENTS OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
SUCH DAMAGE.

[1f]

Copyright (c) 1987, 1988, 2000 Regents of the University of California.
All rights reserved.

Redistribution and use in source and binary forms are permitted
provided that: (1) source distributions retain this entire copyright
notice and comment, and (2) distributions including binaries display
the following acknowledgement:  ``This product includes software
developed by the University of California, Berkeley and its contributors''
in the documentation or other materials provided with the distribution
and in all advertising materials mentioning features or use of this
software. Neither the name of the University nor the names of its
contributors may be used to endorse or promote products derived
from this software without specific prior written permission.
THIS SOFTWARE IS PROVIDED ``AS IS'' AND WITHOUT ANY EXPRESS OR
IMPLIED WARRANTIES, INCLUDING, WITHOUT LIMITATION, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE.

-------------------------------------------------------------
 Please note that in some of the above alternate licenses, there is a
 statement regarding that acknowledgement must be made in any
 advertising materials for products using the code.  This restriction
 no longer applies due to the following license change:

  ftp://ftp.cs.berkeley.edu/pub/4bsd/README.Impt.License.Change

 In some cases the defunct clause has been removed in modified newlib code and
 in some cases, the clause has been left as-is.
-------------------------------------------------------------

(2) Cygwin (cygwin targets only)

Copyright 2001 Red Hat, Inc.

This software is a copyrighted work licensed under the terms of the
Cygwin license.  Please consult the file "CYGWIN_LICENSE" for
details.

(3) David M. Gay at AT&T

The author of this software is David M. Gay.

Copyright (c) 1991 by AT&T.

Permission to use, copy, modify, and distribute this software for any
purpose without fee is hereby granted, provided that this entire notice
is included in all copies of any software which is or includes a copy
or modification of this software and in all copies of the supporting
documentation for such software.

THIS SOFTWARE IS BEING PROVIDED "AS IS", WITHOUT ANY EXPRESS OR IMPLIED
WARRANTY.  IN PARTICULAR, NEITHER THE AUTHOR NOR AT&T MAKES ANY
REPRESENTATION OR WARRANTY OF ANY KIND CONCERNING THE MERCHANTABILITY
OF THIS SOFTWARE OR ITS FITNESS FOR ANY PARTICULAR PURPOSE.

(4) Advanced Micro Devices

Copyright 1989, 1990 Advanced Micro Devices, Inc.

This software is the property of Advanced Micro Devices, Inc  (AMD)  which
specifically  grants the user the right to modify, use and distribute this
software provided this notice is not removed or altered.  All other rights
are reserved by AMD.

AMD MAKES NO WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, WITH REGARD TO THIS
SOFTWARE.  IN NO EVENT SHALL AMD BE LIABLE FOR INCIDENTAL OR CONSEQUENTIAL
DAMAGES IN CONNECTION WITH OR ARISING FROM THE FURNISHING, PERFORMANCE, OR
USE OF THIS SOFTWARE.

So that all may benefit from your experience, please report  any  problems
or  suggestions about this software to the 29K Technical Support Center at
800-29-29-AMD (800-292-9263) in the USA, or 0800-89-1131  in  the  UK,  or
0031-11-1129 in Japan, toll free.  The direct dial number is 512-462-4118.

Advanced Micro Devices, Inc.
29K Support Products
Mail Stop 573
5900 E. Ben White Blvd.
Austin, TX 78741
800-292-9263

(5) C.W. Sandmann

Copyright (C) 1993 C.W. Sandmann

This file may be freely distributed as long as the author's name remains.

(6) Eric Backus

(C) Copyright 1992 Eric Backus

This software may be used freely so long as this copyright notice is
left intact.  There is no warrantee on this software.

(7) Sun Microsystems

Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.

Developed at SunPro, a Sun Microsystems, Inc. business.
Permission to use, copy, modify, and distribute this
software is freely granted, provided that this notice 
is preserved.

(8) Hewlett Packard

(c) Copyright 1986 HEWLETT-PACKARD COMPANY

To anyone who acknowledges that this file is provided "AS IS"
without any express or implied warranty:
    permission to use, copy, modify, and distribute this file
for any purpose is hereby granted without fee, provided that
the above copyright notice and this notice appears in all
copies, and that the name of Hewlett-Packard Company not be
used in advertising or publicity pertaining to distribution
of the software without specific, written prior permission.
Hewlett-Packard Company makes no representations about the
suitability of this software for any purpose.

(9) Hans-Peter Nilsson

Copyright (C) 2001 Hans-Peter Nilsson

Permission to use, copy, modify, and distribute this software is
freely granted, provided that the above copyright notice, this notice
and the following disclaimer are preserved with no changes.

THIS SOFTWARE IS PROVIDED ``AS IS'' AND WITHOUT ANY EXPRESS OR
IMPLIED WARRANTIES, INCLUDING, WITHOUT LIMITATION, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
PURPOSE.

(10) Stephane Carrez (m68hc11-elf/m68hc12-elf targets only)

Copyright (C) 1999, 2000, 2001, 2002 Stephane Carrez (stcarrez@nerim.fr)

The authors hereby grant permission to use, copy, modify, distribute,
and license this software and its documentation for any purpose, provided
that existing copyright notices are retained in all copies and that this
notice is included verbatim in any distributions. No written agreement,
license, or royalty fee is required for any of the authorized uses.
Modifications to this software may be copyrighted by their authors
and need not follow the licensing terms described here, provided that
the new terms are clearly indicated on the first page of each file where
they apply.

(11) Christopher G. Demetriou

Copyright (c) 2001 Christopher G. Demetriou
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.
3. The name of the author may not be used to endorse or promote products
   derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

(12) SuperH, Inc.

Copyright 2002 SuperH, Inc. All rights reserved

This software is the property of SuperH, Inc (SuperH) which specifically
grants the user the right to modify, use and distribute this software
provided this notice is not removed or altered.  All other rights are
reserved by SuperH.

SUPERH MAKES NO WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, WITH REGARD TO
THIS SOFTWARE.  IN NO EVENT SHALL SUPERH BE LIABLE FOR INDIRECT, SPECIAL, 
INCIDENTAL OR CONSEQUENTIAL DAMAGES IN CONNECTION WITH OR ARISING FROM
THE FURNISHING, PERFORMANCE, OR USE OF THIS SOFTWARE.

So that all may benefit from your experience, please report any problems
or suggestions about this software to the SuperH Support Center via
e-mail at softwaresupport@superh.com .

SuperH, Inc.
405 River Oaks Parkway
San Jose
CA 95134
USA

(13) Royal Institute of Technology

Copyright (c) 1999 Kungliga Tekniska Hgskolan
(Royal Institute of Technology, Stockholm, Sweden).
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:

1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.

3. Neither the name of KTH nor the names of its contributors may be
   used to endorse or promote products derived from this software without
   specific prior written permission.

THIS SOFTWARE IS PROVIDED BY KTH AND ITS CONTRIBUTORS ``AS IS'' AND ANY
EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL KTH OR ITS CONTRIBUTORS BE
LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR
BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR
OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF
ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

(14) Alexey Zelkin

Copyright (c) 2000, 2001 Alexey Zelkin <phantom@FreeBSD.org>
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR AND CONTRIBUTORS ``AS IS'' AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
SUCH DAMAGE.

(15) Andrey A. Chernov

Copyright (C) 1997 by Andrey A. Chernov, Moscow, Russia.
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED.  IN NO EVENT SHALL THE REGENTS OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
SUCH DAMAGE.

(16) FreeBSD

Copyright (c) 1997-2002 FreeBSD Project.
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR AND CONTRIBUTORS ``AS IS'' AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
SUCH DAMAGE.

(17) S. L. Moshier

Author:  S. L. Moshier.

Copyright (c) 1984,2000 S.L. Moshier

Permission to use, copy, modify, and distribute this software for any
purpose without fee is hereby granted, provided that this entire notice
is included in all copies of any software which is or includes a copy
or modification of this software and in all copies of the supporting
documentation for such software.

THIS SOFTWARE IS BEING PROVIDED "AS IS", WITHOUT ANY EXPRESS OR IMPLIED
WARRANTY.  IN PARTICULAR,  THE AUTHOR MAKES NO REPRESENTATION
OR WARRANTY OF ANY KIND CONCERNING THE MERCHANTABILITY OF THIS
SOFTWARE OR ITS FITNESS FOR ANY PARTICULAR PURPOSE.

(18) Citrus Project

Copyright (c)1999 Citrus Project,
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR AND CONTRIBUTORS ``AS IS'' AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
SUCH DAMAGE.

(19) Todd C. Miller

Copyright (c) 1998 Todd C. Miller <Todd.Miller@courtesan.com>
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.
3. The name of the author may not be used to endorse or promote products
   derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES,
INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY
AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL
THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS;
OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR
OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF
ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

(20) DJ Delorie (i386) 

Copyright (C) 1991 DJ Delorie
All rights reserved.

Redistribution and use in source and binary forms is permitted
provided that the above copyright notice and following paragraph are
duplicated in all such forms.

This file is distributed WITHOUT ANY WARRANTY; without even the implied
warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

(21) Free Software Foundation LGPL License (*-linux* targets only)

   Copyright (C) 1990-1999, 2000, 2001 
   Free Software Foundation, Inc.
   This file is part of the GNU C Library.
   Contributed by Mark Kettenis <kettenis@phys.uva.nl>, 1997.

   The GNU C Library is free software; you can redistribute it and/or
   modify it under the terms of the GNU Lesser General Public
   License as published by the Free Software Foundation; either
   version 2.1 of the License, or (at your option) any later version.

   The GNU C Library is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
   Lesser General Public License for more details.

   You should have received a copy of the GNU Lesser General Public
   License along with the GNU C Library; if not, write to the Free
   Software Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA
   02110-1301 USA

(22) Xavier Leroy LGPL License (i[3456]86-*-linux* targets only)

Copyright (C) 1996 Xavier Leroy (Xavier.Leroy@inria.fr)

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU Library General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.
                                                     
This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU Library General Public License for more details.

(23) Intel (i960)

Copyright (c) 1993 Intel Corporation

Intel hereby grants you permission to copy, modify, and distribute this
software and its documentation.  Intel grants this permission provided
that the above copyright notice appears in all copies and that both the
copyright notice and this permission notice appear in supporting
documentation.  In addition, Intel grants this permission provided that
you prominently mark as "not part of the original" any modifications
made to this software or documentation, and that the name of Intel
Corporation not be used in advertising or publicity pertaining to
distribution of the software or the documentation without specific,
written prior permission.

Intel Corporation provides this AS IS, WITHOUT ANY WARRANTY, EXPRESS OR
IMPLIED, INCLUDING, WITHOUT LIMITATION, ANY WARRANTY OF MERCHANTABILITY
OR FITNESS FOR A PARTICULAR PURPOSE.  Intel makes no guarantee or
representations regarding the use of, or the results of the use of,
the software and documentation in terms of correctness, accuracy,
reliability, currentness, or otherwise; and you rely on the software,
documentation and results solely at your own risk.

IN NO EVENT SHALL INTEL BE LIABLE FOR ANY LOSS OF USE, LOSS OF BUSINESS,
LOSS OF PROFITS, INDIRECT, INCIDENTAL, SPECIAL OR CONSEQUENTIAL DAMAGES
OF ANY KIND.  IN NO EVENT SHALL INTEL'S TOTAL LIABILITY EXCEED THE SUM
PAID TO INTEL FOR THE PRODUCT LICENSED HEREUNDER.

(24) Hewlett-Packard  (hppa targets only)

(c) Copyright 1986 HEWLETT-PACKARD COMPANY

To anyone who acknowledges that this file is provided "AS IS"
without any express or implied warranty:
    permission to use, copy, modify, and distribute this file
for any purpose is hereby granted without fee, provided that
the above copyright notice and this notice appears in all
copies, and that the name of Hewlett-Packard Company not be
used in advertising or publicity pertaining to distribution
of the software without specific, written prior permission.
Hewlett-Packard Company makes no representations about the
suitability of this software for any purpose.

(25) Henry Spencer (only *-linux targets)

Copyright 1992, 1993, 1994 Henry Spencer.  All rights reserved.
This software is not subject to any license of the American Telephone
and Telegraph Company or of the Regents of the University of California.

Permission is granted to anyone to use this software for any purpose on
any computer system, and to alter it and redistribute it, subject
to the following restrictions:

1. The author is not responsible for the consequences of use of this
   software, no matter how awful, even if they arise from flaws in it.

2. The origin of this software must not be misrepresented, either by
   explicit claim or by omission.  Since few users ever read sources,
   credits must appear in the documentation.

3. Altered versions must be plainly marked as such, and must not be
   misrepresented as being the original software.  Since few users
   ever read sources, credits must appear in the documentation.

4. This notice may not be removed or altered.

(26) Mike Barcroft

Copyright (c) 2001 Mike Barcroft <mike@FreeBSD.org>
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR AND CONTRIBUTORS ``AS IS'' AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
SUCH DAMAGE.

(27) Konstantin Chuguev (--enable-newlib-iconv)

Copyright (c) 1999, 2000
   Konstantin Chuguev.  All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR AND CONTRIBUTORS ``AS IS'' AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
SUCH DAMAGE.

   iconv (Charset Conversion Library) v2.0

(27) Artem Bityuckiy (--enable-newlib-iconv)

Copyright (c) 2003, Artem B. Bityuckiy, SoftMine Corporation.
Rights transferred to Franklin Electronic Publishers.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR AND CONTRIBUTORS ``AS IS'' AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
SUCH DAMAGE.

(28) Red Hat Incorporated

Unless otherwise stated in each remaining newlib file, the remaining
files in the newlib subdirectory default to the following copyright.
It should be noted that Red Hat Incorporated now owns copyrights
belonging to Cygnus Solutions and Cygnus Support.

Copyright (c) 1994, 1997, 2001, 2002, 2003, 2004 Red Hat Incorporated.
All rights reserved.

Redistribution and use in source and binary forms, with or without 
modification, are permitted provided that the following conditions are met: 

    Redistributions of source code must retain the above copyright 
    notice, this list of conditions and the following disclaimer.

    Redistributions in binary form must reproduce the above copyright
    notice, this list of conditions and the following disclaimer in the
    documentation and/or other materials provided with the distribution.

    The name of Red Hat Incorporated may not be used to endorse 
    or promote products derived from this software without specific 
    prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" 
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE 
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED.  IN NO EVENT SHALL RED HAT INCORPORATED BE LIABLE FOR ANY
DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND 
ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE. 



The Debian packaging is:

    Copyright © 2010-2024 Stephen Kitt <skitt@debian.org>

and is licensed under the GPL version 3 or later, see above.


GPL-3.txt

                    GNU GENERAL PUBLIC LICENSE
                       Version 3, 29 June 2007

 Copyright (C) 2007 Free Software Foundation, Inc. <https://fsf.org/>
 Everyone is permitted to copy and distribute verbatim copies
 of this license document, but changing it is not allowed.

                            Preamble

  The GNU General Public License is a free, copyleft license for
software and other kinds of works.

  The licenses for most software and other practical works are designed
to take away your freedom to share and change the works.  By contrast,
the GNU General Public License is intended to guarantee your freedom to
share and change all versions of a program--to make sure it remains free
software for all its users.  We, the Free Software Foundation, use the
GNU General Public License for most of our software; it applies also to
any other work released this way by its authors.  You can apply it to
your programs, too.

  When we speak of free software, we are referring to freedom, not
price.  Our General Public Licenses are designed to make sure that you
have the freedom to distribute copies of free software (and charge for
them if you wish), that you receive source code or can get it if you
want it, that you can change the software or use pieces of it in new
free programs, and that you know you can do these things.

  To protect your rights, we need to prevent others from denying you
these rights or asking you to surrender the rights.  Therefore, you have
certain responsibilities if you distribute copies of the software, or if
you modify it: responsibilities to respect the freedom of others.

  For example, if you distribute copies of such a program, whether
gratis or for a fee, you must pass on to the recipients the same
freedoms that you received.  You must make sure that they, too, receive
or can get the source code.  And you must show them these terms so they
know their rights.

  Developers that use the GNU GPL protect your rights with two steps:
(1) assert copyright on the software, and (2) offer you this License
giving you legal permission to copy, distribute and/or modify it.

  For the developers' and authors' protection, the GPL clearly explains
that there is no warranty for this free software.  For both users' and
authors' sake, the GPL requires that modified versions be marked as
changed, so that their problems will not be attributed erroneously to
authors of previous versions.

  Some devices are designed to deny users access to install or run
modified versions of the software inside them, although the manufacturer
can do so.  This is fundamentally incompatible with the aim of
protecting users' freedom to change the software.  The systematic
pattern of such abuse occurs in the area of products for individuals to
use, which is precisely where it is most unacceptable.  Therefore, we
have designed this version of the GPL to prohibit the practice for those
products.  If such problems arise substantially in other domains, we
stand ready to extend this provision to those domains in future versions
of the GPL, as needed to protect the freedom of users.

  Finally, every program is threatened constantly by software patents.
States should not allow patents to restrict development and use of
software on general-purpose computers, but in those that do, we wish to
avoid the special danger that patents applied to a free program could
make it effectively proprietary.  To prevent this, the GPL assures that
patents cannot be used to render the program non-free.

  The precise terms and conditions for copying, distribution and
modification follow.

                       TERMS AND CONDITIONS

  0. Definitions.

  "This License" refers to version 3 of the GNU General Public License.

  "Copyright" also means copyright-like laws that apply to other kinds of
works, such as semiconductor masks.

  "The Program" refers to any copyrightable work licensed under this
License.  Each licensee is addressed as "you".  "Licensees" and
"recipients" may be individuals or organizations.

  To "modify" a work means to copy from or adapt all or part of the work
in a fashion requiring copyright permission, other than the making of an
exact copy.  The resulting work is called a "modified version" of the
earlier work or a work "based on" the earlier work.

  A "covered work" means either the unmodified Program or a work based
on the Program.

  To "propagate" a work means to do anything with it that, without
permission, would make you directly or secondarily liable for
infringement under applicable copyright law, except executing it on a
computer or modifying a private copy.  Propagation includes copying,
distribution (with or without modification), making available to the
public, and in some countries other activities as well.

  To "convey" a work means any kind of propagation that enables other
parties to make or receive copies.  Mere interaction with a user through
a computer network, with no transfer of a copy, is not conveying.

  An interactive user interface displays "Appropriate Legal Notices"
to the extent that it includes a convenient and prominently visible
feature that (1) displays an appropriate copyright notice, and (2)
tells the user that there is no warranty for the work (except to the
extent that warranties are provided), that licensees may convey the
work under this License, and how to view a copy of this License.  If
the interface presents a list of user commands or options, such as a
menu, a prominent item in the list meets this criterion.

  1. Source Code.

  The "source code" for a work means the preferred form of the work
for making modifications to it.  "Object code" means any non-source
form of a work.

  A "Standard Interface" means an interface that either is an official
standard defined by a recognized standards body, or, in the case of
interfaces specified for a particular programming language, one that
is widely used among developers working in that language.

  The "System Libraries" of an executable work include anything, other
than the work as a whole, that (a) is included in the normal form of
packaging a Major Component, but which is not part of that Major
Component, and (b) serves only to enable use of the work with that
Major Component, or to implement a Standard Interface for which an
implementation is available to the public in source code form.  A
"Major Component", in this context, means a major essential component
(kernel, window system, and so on) of the specific operating system
(if any) on which the executable work runs, or a compiler used to
produce the work, or an object code interpreter used to run it.

  The "Corresponding Source" for a work in object code form means all
the source code needed to generate, install, and (for an executable
work) run the object code and to modify the work, including scripts to
control those activities.  However, it does not include the work's
System Libraries, or general-purpose tools or generally available free
programs which are used unmodified in performing those activities but
which are not part of the work.  For example, Corresponding Source
includes interface definition files associated with source files for
the work, and the source code for shared libraries and dynamically
linked subprograms that the work is specifically designed to require,
such as by intimate data communication or control flow between those
subprograms and other parts of the work.

  The Corresponding Source need not include anything that users
can regenerate automatically from other parts of the Corresponding
Source.

  The Corresponding Source for a work in source code form is that
same work.

  2. Basic Permissions.

  All rights granted under this License are granted for the term of
copyright on the Program, and are irrevocable provided the stated
conditions are met.  This License explicitly affirms your unlimited
permission to run the unmodified Program.  The output from running a
covered work is covered by this License only if the output, given its
content, constitutes a covered work.  This License acknowledges your
rights of fair use or other equivalent, as provided by copyright law.

  You may make, run and propagate covered works that you do not
convey, without conditions so long as your license otherwise remains
in force.  You may convey covered works to others for the sole purpose
of having them make modifications exclusively for you, or provide you
with facilities for running those works, provided that you comply with
the terms of this License in conveying all material for which you do
not control copyright.  Those thus making or running the covered works
for you must do so exclusively on your behalf, under your direction
and control, on terms that prohibit them from making any copies of
your copyrighted material outside their relationship with you.

  Conveying under any other circumstances is permitted solely under
the conditions stated below.  Sublicensing is not allowed; section 10
makes it unnecessary.

  3. Protecting Users' Legal Rights From Anti-Circumvention Law.

  No covered work shall be deemed part of an effective technological
measure under any applicable law fulfilling obligations under article
11 of the WIPO copyright treaty adopted on 20 December 1996, or
similar laws prohibiting or restricting circumvention of such
measures.

  When you convey a covered work, you waive any legal power to forbid
circumvention of technological measures to the extent such circumvention
is effected by exercising rights under this License with respect to
the covered work, and you disclaim any intention to limit operation or
modification of the work as a means of enforcing, against the work's
users, your or third parties' legal rights to forbid circumvention of
technological measures.

  4. Conveying Verbatim Copies.

  You may convey verbatim copies of the Program's source code as you
receive it, in any medium, provided that you conspicuously and
appropriately publish on each copy an appropriate copyright notice;
keep intact all notices stating that this License and any
non-permissive terms added in accord with section 7 apply to the code;
keep intact all notices of the absence of any warranty; and give all
recipients a copy of this License along with the Program.

  You may charge any price or no price for each copy that you convey,
and you may offer support or warranty protection for a fee.

  5. Conveying Modified Source Versions.

  You may convey a work based on the Program, or the modifications to
produce it from the Program, in the form of source code under the
terms of section 4, provided that you also meet all of these conditions:

    a) The work must carry prominent notices stating that you modified
    it, and giving a relevant date.

    b) The work must carry prominent notices stating that it is
    released under this License and any conditions added under section
    7.  This requirement modifies the requirement in section 4 to
    "keep intact all notices".

    c) You must license the entire work, as a whole, under this
    License to anyone who comes into possession of a copy.  This
    License will therefore apply, along with any applicable section 7
    additional terms, to the whole of the work, and all its parts,
    regardless of how they are packaged.  This License gives no
    permission to license the work in any other way, but it does not
    invalidate such permission if you have separately received it.

    d) If the work has interactive user interfaces, each must display
    Appropriate Legal Notices; however, if the Program has interactive
    interfaces that do not display Appropriate Legal Notices, your
    work need not make them do so.

  A compilation of a covered work with other separate and independent
works, which are not by their nature extensions of the covered work,
and which are not combined with it such as to form a larger program,
in or on a volume of a storage or distribution medium, is called an
"aggregate" if the compilation and its resulting copyright are not
used to limit the access or legal rights of the compilation's users
beyond what the individual works permit.  Inclusion of a covered work
in an aggregate does not cause this License to apply to the other
parts of the aggregate.

  6. Conveying Non-Source Forms.

  You may convey a covered work in object code form under the terms
of sections 4 and 5, provided that you also convey the
machine-readable Corresponding Source under the terms of this License,
in one of these ways:

    a) Convey the object code in, or embodied in, a physical product
    (including a physical distribution medium), accompanied by the
    Corresponding Source fixed on a durable physical medium
    customarily used for software interchange.

    b) Convey the object code in, or embodied in, a physical product
    (including a physical distribution medium), accompanied by a
    written offer, valid for at least three years and valid for as
    long as you offer spare parts or customer support for that product
    model, to give anyone who possesses the object code either (1) a
    copy of the Corresponding Source for all the software in the
    product that is covered by this License, on a durable physical
    medium customarily used for software interchange, for a price no
    more than your reasonable cost of physically performing this
    conveying of source, or (2) access to copy the
    Corresponding Source from a network server at no charge.

    c) Convey individual copies of the object code with a copy of the
    written offer to provide the Corresponding Source.  This
    alternative is allowed only occasionally and noncommercially, and
    only if you received the object code with such an offer, in accord
    with subsection 6b.

    d) Convey the object code by offering access from a designated
    place (gratis or for a charge), and offer equivalent access to the
    Corresponding Source in the same way through the same place at no
    further charge.  You need not require recipients to copy the
    Corresponding Source along with the object code.  If the place to
    copy the object code is a network server, the Corresponding Source
    may be on a different server (operated by you or a third party)
    that supports equivalent copying facilities, provided you maintain
    clear directions next to the object code saying where to find the
    Corresponding Source.  Regardless of what server hosts the
    Corresponding Source, you remain obligated to ensure that it is
    available for as long as needed to satisfy these requirements.

    e) Convey the object code using peer-to-peer transmission, provided
    you inform other peers where the object code and Corresponding
    Source of the work are being offered to the general public at no
    charge under subsection 6d.

  A separable portion of the object code, whose source code is excluded
from the Corresponding Source as a System Library, need not be
included in conveying the object code work.

  A "User Product" is either (1) a "consumer product", which means any
tangible personal property which is normally used for personal, family,
or household purposes, or (2) anything designed or sold for incorporation
into a dwelling.  In determining whether a product is a consumer product,
doubtful cases shall be resolved in favor of coverage.  For a particular
product received by a particular user, "normally used" refers to a
typical or common use of that class of product, regardless of the status
of the particular user or of the way in which the particular user
actually uses, or expects or is expected to use, the product.  A product
is a consumer product regardless of whether the product has substantial
commercial, industrial or non-consumer uses, unless such uses represent
the only significant mode of use of the product.

  "Installation Information" for a User Product means any methods,
procedures, authorization keys, or other information required to install
and execute modified versions of a covered work in that User Product from
a modified version of its Corresponding Source.  The information must
suffice to ensure that the continued functioning of the modified object
code is in no case prevented or interfered with solely because
modification has been made.

  If you convey an object code work under this section in, or with, or
specifically for use in, a User Product, and the conveying occurs as
part of a transaction in which the right of possession and use of the
User Product is transferred to the recipient in perpetuity or for a
fixed term (regardless of how the transaction is characterized), the
Corresponding Source conveyed under this section must be accompanied
by the Installation Information.  But this requirement does not apply
if neither you nor any third party retains the ability to install
modified object code on the User Product (for example, the work has
been installed in ROM).

  The requirement to provide Installation Information does not include a
requirement to continue to provide support service, warranty, or updates
for a work that has been modified or installed by the recipient, or for
the User Product in which it has been modified or installed.  Access to a
network may be denied when the modification itself materially and
adversely affects the operation of the network or violates the rules and
protocols for communication across the network.

  Corresponding Source conveyed, and Installation Information provided,
in accord with this section must be in a format that is publicly
documented (and with an implementation available to the public in
source code form), and must require no special password or key for
unpacking, reading or copying.

  7. Additional Terms.

  "Additional permissions" are terms that supplement the terms of this
License by making exceptions from one or more of its conditions.
Additional permissions that are applicable to the entire Program shall
be treated as though they were included in this License, to the extent
that they are valid under applicable law.  If additional permissions
apply only to part of the Program, that part may be used separately
under those permissions, but the entire Program remains governed by
this License without regard to the additional permissions.

  When you convey a copy of a covered work, you may at your option
remove any additional permissions from that copy, or from any part of
it.  (Additional permissions may be written to require their own
removal in certain cases when you modify the work.)  You may place
additional permissions on material, added by you to a covered work,
for which you have or can give appropriate copyright permission.

  Notwithstanding any other provision of this License, for material you
add to a covered work, you may (if authorized by the copyright holders of
that material) supplement the terms of this License with terms:

    a) Disclaiming warranty or limiting liability differently from the
    terms of sections 15 and 16 of this License; or

    b) Requiring preservation of specified reasonable legal notices or
    author attributions in that material or in the Appropriate Legal
    Notices displayed by works containing it; or

    c) Prohibiting misrepresentation of the origin of that material, or
    requiring that modified versions of such material be marked in
    reasonable ways as different from the original version; or

    d) Limiting the use for publicity purposes of names of licensors or
    authors of the material; or

    e) Declining to grant rights under trademark law for use of some
    trade names, trademarks, or service marks; or

    f) Requiring indemnification of licensors and authors of that
    material by anyone who conveys the material (or modified versions of
    it) with contractual assumptions of liability to the recipient, for
    any liability that these contractual assumptions directly impose on
    those licensors and authors.

  All other non-permissive additional terms are considered "further
restrictions" within the meaning of section 10.  If the Program as you
received it, or any part of it, contains a notice stating that it is
governed by this License along with a term that is a further
restriction, you may remove that term.  If a license document contains
a further restriction but permits relicensing or conveying under this
License, you may add to a covered work material governed by the terms
of that license document, provided that the further restriction does
not survive such relicensing or conveying.

  If you add terms to a covered work in accord with this section, you
must place, in the relevant source files, a statement of the
additional terms that apply to those files, or a notice indicating
where to find the applicable terms.

  Additional terms, permissive or non-permissive, may be stated in the
form of a separately written license, or stated as exceptions;
the above requirements apply either way.

  8. Termination.

  You may not propagate or modify a covered work except as expressly
provided under this License.  Any attempt otherwise to propagate or
modify it is void, and will automatically terminate your rights under
this License (including any patent licenses granted under the third
paragraph of section 11).

  However, if you cease all violation of this License, then your
license from a particular copyright holder is reinstated (a)
provisionally, unless and until the copyright holder explicitly and
finally terminates your license, and (b) permanently, if the copyright
holder fails to notify you of the violation by some reasonable means
prior to 60 days after the cessation.

  Moreover, your license from a particular copyright holder is
reinstated permanently if the copyright holder notifies you of the
violation by some reasonable means, this is the first time you have
received notice of violation of this License (for any work) from that
copyright holder, and you cure the violation prior to 30 days after
your receipt of the notice.

  Termination of your rights under this section does not terminate the
licenses of parties who have received copies or rights from you under
this License.  If your rights have been terminated and not permanently
reinstated, you do not qualify to receive new licenses for the same
material under section 10.

  9. Acceptance Not Required for Having Copies.

  You are not required to accept this License in order to receive or
run a copy of the Program.  Ancillary propagation of a covered work
occurring solely as a consequence of using peer-to-peer transmission
to receive a copy likewise does not require acceptance.  However,
nothing other than this License grants you permission to propagate or
modify any covered work.  These actions infringe copyright if you do
not accept this License.  Therefore, by modifying or propagating a
covered work, you indicate your acceptance of this License to do so.

  10. Automatic Licensing of Downstream Recipients.

  Each time you convey a covered work, the recipient automatically
receives a license from the original licensors, to run, modify and
propagate that work, subject to this License.  You are not responsible
for enforcing compliance by third parties with this License.

  An "entity transaction" is a transaction transferring control of an
organization, or substantially all assets of one, or subdividing an
organization, or merging organizations.  If propagation of a covered
work results from an entity transaction, each party to that
transaction who receives a copy of the work also receives whatever
licenses to the work the party's predecessor in interest had or could
give under the previous paragraph, plus a right to possession of the
Corresponding Source of the work from the predecessor in interest, if
the predecessor has it or can get it with reasonable efforts.

  You may not impose any further restrictions on the exercise of the
rights granted or affirmed under this License.  For example, you may
not impose a license fee, royalty, or other charge for exercise of
rights granted under this License, and you may not initiate litigation
(including a cross-claim or counterclaim in a lawsuit) alleging that
any patent claim is infringed by making, using, selling, offering for
sale, or importing the Program or any portion of it.

  11. Patents.

  A "contributor" is a copyright holder who authorizes use under this
License of the Program or a work on which the Program is based.  The
work thus licensed is called the contributor's "contributor version".

  A contributor's "essential patent claims" are all patent claims
owned or controlled by the contributor, whether already acquired or
hereafter acquired, that would be infringed by some manner, permitted
by this License, of making, using, or selling its contributor version,
but do not include claims that would be infringed only as a
consequence of further modification of the contributor version.  For
purposes of this definition, "control" includes the right to grant
patent sublicenses in a manner consistent with the requirements of
this License.

  Each contributor grants you a non-exclusive, worldwide, royalty-free
patent license under the contributor's essential patent claims, to
make, use, sell, offer for sale, import and otherwise run, modify and
propagate the contents of its contributor version.

  In the following three paragraphs, a "patent license" is any express
agreement or commitment, however denominated, not to enforce a patent
(such as an express permission to practice a patent or covenant not to
sue for patent infringement).  To "grant" such a patent license to a
party means to make such an agreement or commitment not to enforce a
patent against the party.

  If you convey a covered work, knowingly relying on a patent license,
and the Corresponding Source of the work is not available for anyone
to copy, free of charge and under the terms of this License, through a
publicly available network server or other readily accessible means,
then you must either (1) cause the Corresponding Source to be so
available, or (2) arrange to deprive yourself of the benefit of the
patent license for this particular work, or (3) arrange, in a manner
consistent with the requirements of this License, to extend the patent
license to downstream recipients.  "Knowingly relying" means you have
actual knowledge that, but for the patent license, your conveying the
covered work in a country, or your recipient's use of the covered work
in a country, would infringe one or more identifiable patents in that
country that you have reason to believe are valid.

  If, pursuant to or in connection with a single transaction or
arrangement, you convey, or propagate by procuring conveyance of, a
covered work, and grant a patent license to some of the parties
receiving the covered work authorizing them to use, propagate, modify
or convey a specific copy of the covered work, then the patent license
you grant is automatically extended to all recipients of the covered
work and works based on it.

  A patent license is "discriminatory" if it does not include within
the scope of its coverage, prohibits the exercise of, or is
conditioned on the non-exercise of one or more of the rights that are
specifically granted under this License.  You may not convey a covered
work if you are a party to an arrangement with a third party that is
in the business of distributing software, under which you make payment
to the third party based on the extent of your activity of conveying
the work, and under which the third party grants, to any of the
parties who would receive the covered work from you, a discriminatory
patent license (a) in connection with copies of the covered work
conveyed by you (or copies made from those copies), or (b) primarily
for and in connection with specific products or compilations that
contain the covered work, unless you entered into that arrangement,
or that patent license was granted, prior to 28 March 2007.

  Nothing in this License shall be construed as excluding or limiting
any implied license or other defenses to infringement that may
otherwise be available to you under applicable patent law.

  12. No Surrender of Others' Freedom.

  If conditions are imposed on you (whether by court order, agreement or
otherwise) that contradict the conditions of this License, they do not
excuse you from the conditions of this License.  If you cannot convey a
covered work so as to satisfy simultaneously your obligations under this
License and any other pertinent obligations, then as a consequence you may
not convey it at all.  For example, if you agree to terms that obligate you
to collect a royalty for further conveying from those to whom you convey
the Program, the only way you could satisfy both those terms and this
License would be to refrain entirely from conveying the Program.

  13. Use with the GNU Affero General Public License.

  Notwithstanding any other provision of this License, you have
permission to link or combine any covered work with a work licensed
under version 3 of the GNU Affero General Public License into a single
combined work, and to convey the resulting work.  The terms of this
License will continue to apply to the part which is the covered work,
but the special requirements of the GNU Affero General Public License,
section 13, concerning interaction through a network will apply to the
combination as such.

  14. Revised Versions of this License.

  The Free Software Foundation may publish revised and/or new versions of
the GNU General Public License from time to time.  Such new versions will
be similar in spirit to the present version, but may differ in detail to
address new problems or concerns.

  Each version is given a distinguishing version number.  If the
Program specifies that a certain numbered version of the GNU General
Public License "or any later version" applies to it, you have the
option of following the terms and conditions either of that numbered
version or of any later version published by the Free Software
Foundation.  If the Program does not specify a version number of the
GNU General Public License, you may choose any version ever published
by the Free Software Foundation.

  If the Program specifies that a proxy can decide which future
versions of the GNU General Public License can be used, that proxy's
public statement of acceptance of a version permanently authorizes you
to choose that version for the Program.

  Later license versions may give you additional or different
permissions.  However, no additional obligations are imposed on any
author or copyright holder as a result of your choosing to follow a
later version.

  15. Disclaimer of Warranty.

  THERE IS NO WARRANTY FOR THE PROGRAM, TO THE EXTENT PERMITTED BY
APPLICABLE LAW.  EXCEPT WHEN OTHERWISE STATED IN WRITING THE COPYRIGHT
HOLDERS AND/OR OTHER PARTIES PROVIDE THE PROGRAM "AS IS" WITHOUT WARRANTY
OF ANY KIND, EITHER EXPRESSED OR IMPLIED, INCLUDING, BUT NOT LIMITED TO,
THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
PURPOSE.  THE ENTIRE RISK AS TO THE QUALITY AND PERFORMANCE OF THE PROGRAM
IS WITH YOU.  SHOULD THE PROGRAM PROVE DEFECTIVE, YOU ASSUME THE COST OF
ALL NECESSARY SERVICING, REPAIR OR CORRECTION.

  16. Limitation of Liability.

  IN NO EVENT UNLESS REQUIRED BY APPLICABLE LAW OR AGREED TO IN WRITING
WILL ANY COPYRIGHT HOLDER, OR ANY OTHER PARTY WHO MODIFIES AND/OR CONVEYS
THE PROGRAM AS PERMITTED ABOVE, BE LIABLE TO YOU FOR DAMAGES, INCLUDING ANY
GENERAL, SPECIAL, INCIDENTAL OR CONSEQUENTIAL DAMAGES ARISING OUT OF THE
USE OR INABILITY TO USE THE PROGRAM (INCLUDING BUT NOT LIMITED TO LOSS OF
DATA OR DATA BEING RENDERED INACCURATE OR LOSSES SUSTAINED BY YOU OR THIRD
PARTIES OR A FAILURE OF THE PROGRAM TO OPERATE WITH ANY OTHER PROGRAMS),
EVEN IF SUCH HOLDER OR OTHER PARTY HAS BEEN ADVISED OF THE POSSIBILITY OF
SUCH DAMAGES.

  17. Interpretation of Sections 15 and 16.

  If the disclaimer of warranty and limitation of liability provided
above cannot be given local legal effect according to their terms,
reviewing courts shall apply local law that most closely approximates
an absolute waiver of all civil liability in connection with the
Program, unless a warranty or assumption of liability accompanies a
copy of the Program in return for a fee.

                     END OF TERMS AND CONDITIONS

            How to Apply These Terms to Your New Programs

  If you develop a new program, and you want it to be of the greatest
possible use to the public, the best way to achieve this is to make it
free software which everyone can redistribute and change under these terms.

  To do so, attach the following notices to the program.  It is safest
to attach them to the start of each source file to most effectively
state the exclusion of warranty; and each file should have at least
the "copyright" line and a pointer to where the full notice is found.

    <one line to give the program's name and a brief idea of what it does.>
    Copyright (C) <year>  <name of author>

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <https://www.gnu.org/licenses/>.

Also add information on how to contact you by electronic and paper mail.

  If the program does terminal interaction, make it output a short
notice like this when it starts in an interactive mode:

    <program>  Copyright (C) <year>  <name of author>
    This program comes with ABSOLUTELY NO WARRANTY; for details type `show w'.
    This is free software, and you are welcome to redistribute it
    under certain conditions; type `show c' for details.

The hypothetical commands `show w' and `show c' should show the appropriate
parts of the General Public License.  Of course, your program's commands
might be different; for a GUI interface, you would use an "about box".

  You should also get your employer (if you work as a programmer) or school,
if any, to sign a "copyright disclaimer" for the program, if necessary.
For more information on this, and how to apply and follow the GNU GPL, see
<https://www.gnu.org/licenses/>.

  The GNU General Public License does not permit incorporating your program
into proprietary programs.  If your program is a subroutine library, you
may consider it more useful to permit linking proprietary applications with
the library.  If this is what you want to do, use the GNU Lesser General
Public License instead of this License.  But first, please read
<https://www.gnu.org/licenses/why-not-lgpl.html>.



~~~~~~~~

[Back to contents](#contents)

<a name="section-14"></a>

## 14 · glslang

~~~~~~~~text
The full Apache 2.0 text appears in section 18.

GLSLANG_TOOLS_TOOL_NOTICES.txt

Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: glslang
Source: https://github.com/KhronosGroup/glslang

Files: *
Copyright: 2002-2005 3Dlabs Inc. Ltd
	   2002 NVIDIA Corporation
	   2002-2010 The ANGLE Project Authors
	   2012-2015 LunarG, Inc
	   2015-2016 Google, Inc
	   2017 ARM Limited
License: BSD-3-clause

Files: glslang/MachineIndependent/gl_types.h
       SPIRV/GLSL.std.450.h
       SPIRV/spirv.hpp
Copyright: 2013-2016 The Khronos Group Inc
License: MIT

Files: glslang/MachineIndependent/glslang_tab.cpp
       glslang/MachineIndependent/glslang_tab.cpp.h
Copyright: 1984, 1989-1990, 2000-2015 Free Software Foundation, Inc
License: GPL-3

Files: debian/*
Copyright: 2016 Timo Aaltonen <tjaalton@debian.org>
License: GPL-3 or MIT or BSD-3-clause

License: BSD-3-clause
 Redistribution and use in source and binary forms, with or without
 modification, are permitted provided that the following conditions
 are met:
 .
    Redistributions of source code must retain the above copyright
    notice, this list of conditions and the following disclaimer.
 .
    Redistributions in binary form must reproduce the above
    copyright notice, this list of conditions and the following
    disclaimer in the documentation and/or other materials provided
    with the distribution.
 .
    Neither the name of the copyright holder nor the names of its
    contributors may be used to endorse or promote products derived
    from this software without specific prior written permission.
 .
 THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
 FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
 COPYRIGHT HOLDERS OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
 INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
 BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN
 ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 POSSIBILITY OF SUCH DAMAGE.

License: GPL-3
 This package is free software; you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation; either version 3 of the License, or
 (at your option) any later version.
 .
 This package is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.
 .
 You should have received a copy of the GNU General Public License
 along with this program. If not, see <https://www.gnu.org/licenses/>
 .
 On Debian systems, the complete text of the GNU General
 Public License version 3 can be found in "/usr/share/common-licenses/GPL-3".

License: MIT
 Permission is hereby granted, free of charge, to any person obtaining a copy
 of this software and/or associated documentation files (the "Materials"),
 to deal in the Materials without restriction, including without limitation
 the rights to use, copy, modify, merge, publish, distribute, sublicense,
 and/or sell copies of the Materials, and to permit persons to whom the
 Materials are furnished to do so, subject to the following conditions:
 . 
 The above copyright notice and this permission notice shall be included in
 all copies or substantial portions of the Materials.
 .
 MODIFICATIONS TO THIS FILE MAY MEAN IT NO LONGER ACCURATELY REFLECTS KHRONOS
 STANDARDS. THE UNMODIFIED, NORMATIVE VERSIONS OF KHRONOS SPECIFICATIONS AND
 HEADER INFORMATION ARE LOCATED AT https://www.khronos.org/registry/ 
 .
 THE MATERIALS ARE PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
 OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
 THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 FROM,OUT OF OR IN CONNECTION WITH THE MATERIALS OR THE USE OR OTHER DEALINGS
 IN THE MATERIALS.

Files: glslang/MachineIndependent/preprocessor/Pp.cpp
       glslang/MachineIndependent/preprocessor/PpAtom.cpp
       glslang/MachineIndependent/preprocessor/PpContext.cpp
       glslang/MachineIndependent/preprocessor/PpContext.h
       glslang/MachineIndependent/preprocessor/PpScanner.cpp
       glslang/MachineIndependent/preprocessor/PpTokens.cpp
       glslang/MachineIndependent/preprocessor/PpTokens.h
Copyright: 2002, NVIDIA Corporation
License: Apple-MIT-license

License: Apple-MIT-license
 NVIDIA Corporation("NVIDIA") supplies this software to you in
 consideration of your agreement to the following terms, and your use,
 installation, modification or redistribution of this NVIDIA software
 constitutes acceptance of these terms.  If you do not agree with these
 terms, please do not use, install, modify or redistribute this NVIDIA
 software.
 .
 In consideration of your agreement to abide by the following terms, and
 subject to these terms, NVIDIA grants you a personal, non-exclusive
 license, under NVIDIA's copyrights in this original NVIDIA software (the
 "NVIDIA Software"), to use, reproduce, modify and redistribute the
 NVIDIA Software, with or without modifications, in source and/or binary
 forms; provided that if you redistribute the NVIDIA Software, you must
 retain the copyright notice of NVIDIA, this notice and the following
 text and disclaimers in all such redistributions of the NVIDIA Software.
 Neither the name, trademarks, service marks nor logos of NVIDIA
 Corporation may be used to endorse or promote products derived from the
 NVIDIA Software without specific prior written permission from NVIDIA.
 Except as expressly stated in this notice, no other rights or licenses
 express or implied, are granted by NVIDIA herein, including but not
 limited to any patent rights that may be infringed by your derivative
 works or by other works in which the NVIDIA Software may be
 incorporated. No hardware is licensed hereunder.
 .
 THE NVIDIA SOFTWARE IS BEING PROVIDED ON AN "AS IS" BASIS, WITHOUT
 WARRANTIES OR CONDITIONS OF ANY KIND, EITHER EXPRESS OR IMPLIED,
 INCLUDING WITHOUT LIMITATION, WARRANTIES OR CONDITIONS OF TITLE,
 NON-INFRINGEMENT, MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE, OR
 ITS USE AND OPERATION EITHER ALONE OR IN COMBINATION WITH OTHER
 PRODUCTS.
 .
 IN NO EVENT SHALL NVIDIA BE LIABLE FOR ANY SPECIAL, INDIRECT,
 INCIDENTAL, EXEMPLARY, CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED
 TO, LOST PROFITS; PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF
 USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) OR ARISING IN ANY WAY
 OUT OF THE USE, REPRODUCTION, MODIFICATION AND/OR DISTRIBUTION OF THE
 NVIDIA SOFTWARE, HOWEVER CAUSED AND WHETHER UNDER THEORY OF CONTRACT,
 TORT (INCLUDING NEGLIGENCE), STRICT LIABILITY OR OTHERWISE, EVEN IF
 NVIDIA HAS BEEN ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

Files: update_glslang_sources.py
Copyright: 2017 The Glslang Authors
License: Apache-2.0

License: Apache-2.0
 Licensed under the Apache License, Version 2.0 (the "License");
 you may not use this file except in compliance with the License.
 You may obtain a copy of the License at
 .
     http://www.apache.org/licenses/LICENSE-2.0
 .
 Unless required by applicable law or agreed to in writing, software
 distributed under the License is distributed on an "AS IS" BASIS,
 WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 See the License for the specific language governing permissions and
 limitations under the License.
 .
 On Debian systems, the complete text of the Apache 2.0
 License can be found in "/usr/share/common-licenses/Apache-2.0".



~~~~~~~~

[Back to contents](#contents)

<a name="section-15"></a>

## 15 · SPIRV-Tools

~~~~~~~~text
The full Apache 2.0 text appears in section 18.

SPIRV_TOOLS_TOOL_NOTICES.txt

Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: spirv-tools
Source: https://github.com/KhronosGroup/SPIRV-Tools

Files: *
Copyright: 2016-2017 Google Inc.
           2015-2017 The Khronos Group Inc.
           2017 LunarG Inc.
           2016-2018 Valve Corporation
           2017-2018 Pierre Moreau
License: Apache-2.0

Files: debian/*
Copyright: 2018 Timo Aaltonen <tjaalton@debian.org>
License: Apache-2.0

License: Apache-2.0
 On Debian systems, the complete text of the Apache License version 2.0
 can be found in "/usr/share/common-licenses/Apache-2.0".



~~~~~~~~

[Back to contents](#contents)

<a name="section-16"></a>

## 16 · SPIRV-Cross

~~~~~~~~text
The full Apache 2.0 text appears in section 18.

SPIRV_CROSS_MIT.txt

SPIRV-Cross generated Metal helper code

Source: https://github.com/KhronosGroup/SPIRV-Cross/
Release build tool: Debian package 2021.01.15+1.4.304.1-2

The SPIRV-Cross code generator sources are available under Apache-2.0 OR MIT.
This distribution uses the MIT option for generated helper code where applicable.
No SPIRV-Cross executable or library is included in the plugin runtime.

Copyright 2016-2021 Google Inc.
Copyright 2015-2021 Arm Limited
Copyright 2016-2021 Robert Konrad
Copyright 2016-2021 The Brenwill Workshop Ltd.
Copyright 2018-2021 Bradley Austin Davis

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.


SPIRV_CROSS_TOOL_NOTICES.txt

Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: SPIRV-Cross
Source: https://github.com/KhronosGroup/SPIRV-Cross/

Files: *
Copyright: 2014-2020, The Khronos Group Inc.
           2016-2021, Google Inc.
           2015-2021, ARM Limited
           2019-2021, Hans-Kristian Arntzen
           2018-2021, Bradley Austin Davis
           2016-2021, The Brenwill Workshop Ltd.
           2016-2021, Robert Konrad
License: Apache-2.0

Files: CMakeLists.txt
       main.cpp
       spirv_cfg.*
       spirv_common.hpp
       spirv_cpp.*
       spirv_cross.*
       spirv_cross_c.*
       spirv_cross_containers.hpp
       spirv_cross_error_handling.hpp
       spirv_cross_parsed_ir.*
       spirv_cross_util.*
       spirv_glsl.*
       spirv_hlsl.*
       spirv_msl.*
       spirv_parser.*
       spirv_reflect.*
Copyright: 2016-2021, Google Inc.
           2015-2021, Arm Limited
           2016-2021, Robert Konrad
           2016-2021, The Brenwill Workshop Ltd.
           2018-2021, Bradley Austin Davis
License: Apache-2.0 or Expat

Files: GLSL.std.450.h
       spirv.h
       spirv.hpp
Copyright: 2014-2020, The Khronos Group Inc.
License: Expat

Files: debian/*
Copyright: 2021, Collabora, Ltd.
License: Apache-2.0

License: Apache-2.0
 On Debian systems, the complete text of the Apache License version 2.0
 can be found in "/usr/share/common-licenses/Apache-2.0".

License: Expat
 Permission is hereby granted, free of charge, to any person obtaining
 a copy of this software and associated documentation files (the
 "Software"), to deal in the Software without restriction, including
 without limitation the rights to use, copy, modify, merge, publish,
 distribute, sublicense, and\/or sell copies of the Software, and to
 permit persons to whom the Software is furnished to do so, subject to
 the following conditions:
 .
 The above copyright notice and this permission notice shall be
 included in all copies or substantial portions of the Software.
 .
 THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE
 LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION
 OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION
 WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.



~~~~~~~~

[Back to contents](#contents)

<a name="section-17"></a>

## 17 · GNU Lesser General Public License 2.1

**Codebases using LGPL 2.1 or later**

- **ISO DataMosh** — the original plugin code. See the repository [LICENSE](LICENSE).
- [FFglitch and FFmpeg](#section-02) — the modified CPU codec libraries used by both builds.
- [ISO MPEG4 Shader Lab](#section-03) — the MPEG-4 Part 2 GPU codec and shader adaptations.
- [FFglitch Shader Lab](#section-04) — the MPEG-2 GPU codec and shader adaptations.

These components allow version 2.1 or any later version. Individual third-party files retain their own notices.

~~~~~~~~text
                  GNU LESSER GENERAL PUBLIC LICENSE
                       Version 2.1, February 1999

 Copyright (C) 1991, 1999 Free Software Foundation, Inc.
 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 Everyone is permitted to copy and distribute verbatim copies
 of this license document, but changing it is not allowed.

[This is the first released version of the Lesser GPL.  It also counts
 as the successor of the GNU Library Public License, version 2, hence
 the version number 2.1.]

                            Preamble

  The licenses for most software are designed to take away your
freedom to share and change it.  By contrast, the GNU General Public
Licenses are intended to guarantee your freedom to share and change
free software--to make sure the software is free for all its users.

  This license, the Lesser General Public License, applies to some
specially designated software packages--typically libraries--of the
Free Software Foundation and other authors who decide to use it.  You
can use it too, but we suggest you first think carefully about whether
this license or the ordinary General Public License is the better
strategy to use in any particular case, based on the explanations below.

  When we speak of free software, we are referring to freedom of use,
not price.  Our General Public Licenses are designed to make sure that
you have the freedom to distribute copies of free software (and charge
for this service if you wish); that you receive source code or can get
it if you want it; that you can change the software and use pieces of
it in new free programs; and that you are informed that you can do
these things.

  To protect your rights, we need to make restrictions that forbid
distributors to deny you these rights or to ask you to surrender these
rights.  These restrictions translate to certain responsibilities for
you if you distribute copies of the library or if you modify it.

  For example, if you distribute copies of the library, whether gratis
or for a fee, you must give the recipients all the rights that we gave
you.  You must make sure that they, too, receive or can get the source
code.  If you link other code with the library, you must provide
complete object files to the recipients, so that they can relink them
with the library after making changes to the library and recompiling
it.  And you must show them these terms so they know their rights.

  We protect your rights with a two-step method: (1) we copyright the
library, and (2) we offer you this license, which gives you legal
permission to copy, distribute and/or modify the library.

  To protect each distributor, we want to make it very clear that
there is no warranty for the free library.  Also, if the library is
modified by someone else and passed on, the recipients should know
that what they have is not the original version, so that the original
author's reputation will not be affected by problems that might be
introduced by others.

  Finally, software patents pose a constant threat to the existence of
any free program.  We wish to make sure that a company cannot
effectively restrict the users of a free program by obtaining a
restrictive license from a patent holder.  Therefore, we insist that
any patent license obtained for a version of the library must be
consistent with the full freedom of use specified in this license.

  Most GNU software, including some libraries, is covered by the
ordinary GNU General Public License.  This license, the GNU Lesser
General Public License, applies to certain designated libraries, and
is quite different from the ordinary General Public License.  We use
this license for certain libraries in order to permit linking those
libraries into non-free programs.

  When a program is linked with a library, whether statically or using
a shared library, the combination of the two is legally speaking a
combined work, a derivative of the original library.  The ordinary
General Public License therefore permits such linking only if the
entire combination fits its criteria of freedom.  The Lesser General
Public License permits more lax criteria for linking other code with
the library.

  We call this license the "Lesser" General Public License because it
does Less to protect the user's freedom than the ordinary General
Public License.  It also provides other free software developers Less
of an advantage over competing non-free programs.  These disadvantages
are the reason we use the ordinary General Public License for many
libraries.  However, the Lesser license provides advantages in certain
special circumstances.

  For example, on rare occasions, there may be a special need to
encourage the widest possible use of a certain library, so that it becomes
a de-facto standard.  To achieve this, non-free programs must be
allowed to use the library.  A more frequent case is that a free
library does the same job as widely used non-free libraries.  In this
case, there is little to gain by limiting the free library to free
software only, so we use the Lesser General Public License.

  In other cases, permission to use a particular library in non-free
programs enables a greater number of people to use a large body of
free software.  For example, permission to use the GNU C Library in
non-free programs enables many more people to use the whole GNU
operating system, as well as its variant, the GNU/Linux operating
system.

  Although the Lesser General Public License is Less protective of the
users' freedom, it does ensure that the user of a program that is
linked with the Library has the freedom and the wherewithal to run
that program using a modified version of the Library.

  The precise terms and conditions for copying, distribution and
modification follow.  Pay close attention to the difference between a
"work based on the library" and a "work that uses the library".  The
former contains code derived from the library, whereas the latter must
be combined with the library in order to run.

                  GNU LESSER GENERAL PUBLIC LICENSE
   TERMS AND CONDITIONS FOR COPYING, DISTRIBUTION AND MODIFICATION

  0. This License Agreement applies to any software library or other
program which contains a notice placed by the copyright holder or
other authorized party saying it may be distributed under the terms of
this Lesser General Public License (also called "this License").
Each licensee is addressed as "you".

  A "library" means a collection of software functions and/or data
prepared so as to be conveniently linked with application programs
(which use some of those functions and data) to form executables.

  The "Library", below, refers to any such software library or work
which has been distributed under these terms.  A "work based on the
Library" means either the Library or any derivative work under
copyright law: that is to say, a work containing the Library or a
portion of it, either verbatim or with modifications and/or translated
straightforwardly into another language.  (Hereinafter, translation is
included without limitation in the term "modification".)

  "Source code" for a work means the preferred form of the work for
making modifications to it.  For a library, complete source code means
all the source code for all modules it contains, plus any associated
interface definition files, plus the scripts used to control compilation
and installation of the library.

  Activities other than copying, distribution and modification are not
covered by this License; they are outside its scope.  The act of
running a program using the Library is not restricted, and output from
such a program is covered only if its contents constitute a work based
on the Library (independent of the use of the Library in a tool for
writing it).  Whether that is true depends on what the Library does
and what the program that uses the Library does.

  1. You may copy and distribute verbatim copies of the Library's
complete source code as you receive it, in any medium, provided that
you conspicuously and appropriately publish on each copy an
appropriate copyright notice and disclaimer of warranty; keep intact
all the notices that refer to this License and to the absence of any
warranty; and distribute a copy of this License along with the
Library.

  You may charge a fee for the physical act of transferring a copy,
and you may at your option offer warranty protection in exchange for a
fee.

  2. You may modify your copy or copies of the Library or any portion
of it, thus forming a work based on the Library, and copy and
distribute such modifications or work under the terms of Section 1
above, provided that you also meet all of these conditions:

    a) The modified work must itself be a software library.

    b) You must cause the files modified to carry prominent notices
    stating that you changed the files and the date of any change.

    c) You must cause the whole of the work to be licensed at no
    charge to all third parties under the terms of this License.

    d) If a facility in the modified Library refers to a function or a
    table of data to be supplied by an application program that uses
    the facility, other than as an argument passed when the facility
    is invoked, then you must make a good faith effort to ensure that,
    in the event an application does not supply such function or
    table, the facility still operates, and performs whatever part of
    its purpose remains meaningful.

    (For example, a function in a library to compute square roots has
    a purpose that is entirely well-defined independent of the
    application.  Therefore, Subsection 2d requires that any
    application-supplied function or table used by this function must
    be optional: if the application does not supply it, the square
    root function must still compute square roots.)

These requirements apply to the modified work as a whole.  If
identifiable sections of that work are not derived from the Library,
and can be reasonably considered independent and separate works in
themselves, then this License, and its terms, do not apply to those
sections when you distribute them as separate works.  But when you
distribute the same sections as part of a whole which is a work based
on the Library, the distribution of the whole must be on the terms of
this License, whose permissions for other licensees extend to the
entire whole, and thus to each and every part regardless of who wrote
it.

Thus, it is not the intent of this section to claim rights or contest
your rights to work written entirely by you; rather, the intent is to
exercise the right to control the distribution of derivative or
collective works based on the Library.

In addition, mere aggregation of another work not based on the Library
with the Library (or with a work based on the Library) on a volume of
a storage or distribution medium does not bring the other work under
the scope of this License.

  3. You may opt to apply the terms of the ordinary GNU General Public
License instead of this License to a given copy of the Library.  To do
this, you must alter all the notices that refer to this License, so
that they refer to the ordinary GNU General Public License, version 2,
instead of to this License.  (If a newer version than version 2 of the
ordinary GNU General Public License has appeared, then you can specify
that version instead if you wish.)  Do not make any other change in
these notices.

  Once this change is made in a given copy, it is irreversible for
that copy, so the ordinary GNU General Public License applies to all
subsequent copies and derivative works made from that copy.

  This option is useful when you wish to copy part of the code of
the Library into a program that is not a library.

  4. You may copy and distribute the Library (or a portion or
derivative of it, under Section 2) in object code or executable form
under the terms of Sections 1 and 2 above provided that you accompany
it with the complete corresponding machine-readable source code, which
must be distributed under the terms of Sections 1 and 2 above on a
medium customarily used for software interchange.

  If distribution of object code is made by offering access to copy
from a designated place, then offering equivalent access to copy the
source code from the same place satisfies the requirement to
distribute the source code, even though third parties are not
compelled to copy the source along with the object code.

  5. A program that contains no derivative of any portion of the
Library, but is designed to work with the Library by being compiled or
linked with it, is called a "work that uses the Library".  Such a
work, in isolation, is not a derivative work of the Library, and
therefore falls outside the scope of this License.

  However, linking a "work that uses the Library" with the Library
creates an executable that is a derivative of the Library (because it
contains portions of the Library), rather than a "work that uses the
library".  The executable is therefore covered by this License.
Section 6 states terms for distribution of such executables.

  When a "work that uses the Library" uses material from a header file
that is part of the Library, the object code for the work may be a
derivative work of the Library even though the source code is not.
Whether this is true is especially significant if the work can be
linked without the Library, or if the work is itself a library.  The
threshold for this to be true is not precisely defined by law.

  If such an object file uses only numerical parameters, data
structure layouts and accessors, and small macros and small inline
functions (ten lines or less in length), then the use of the object
file is unrestricted, regardless of whether it is legally a derivative
work.  (Executables containing this object code plus portions of the
Library will still fall under Section 6.)

  Otherwise, if the work is a derivative of the Library, you may
distribute the object code for the work under the terms of Section 6.
Any executables containing that work also fall under Section 6,
whether or not they are linked directly with the Library itself.

  6. As an exception to the Sections above, you may also combine or
link a "work that uses the Library" with the Library to produce a
work containing portions of the Library, and distribute that work
under terms of your choice, provided that the terms permit
modification of the work for the customer's own use and reverse
engineering for debugging such modifications.

  You must give prominent notice with each copy of the work that the
Library is used in it and that the Library and its use are covered by
this License.  You must supply a copy of this License.  If the work
during execution displays copyright notices, you must include the
copyright notice for the Library among them, as well as a reference
directing the user to the copy of this License.  Also, you must do one
of these things:

    a) Accompany the work with the complete corresponding
    machine-readable source code for the Library including whatever
    changes were used in the work (which must be distributed under
    Sections 1 and 2 above); and, if the work is an executable linked
    with the Library, with the complete machine-readable "work that
    uses the Library", as object code and/or source code, so that the
    user can modify the Library and then relink to produce a modified
    executable containing the modified Library.  (It is understood
    that the user who changes the contents of definitions files in the
    Library will not necessarily be able to recompile the application
    to use the modified definitions.)

    b) Use a suitable shared library mechanism for linking with the
    Library.  A suitable mechanism is one that (1) uses at run time a
    copy of the library already present on the user's computer system,
    rather than copying library functions into the executable, and (2)
    will operate properly with a modified version of the library, if
    the user installs one, as long as the modified version is
    interface-compatible with the version that the work was made with.

    c) Accompany the work with a written offer, valid for at
    least three years, to give the same user the materials
    specified in Subsection 6a, above, for a charge no more
    than the cost of performing this distribution.

    d) If distribution of the work is made by offering access to copy
    from a designated place, offer equivalent access to copy the above
    specified materials from the same place.

    e) Verify that the user has already received a copy of these
    materials or that you have already sent this user a copy.

  For an executable, the required form of the "work that uses the
Library" must include any data and utility programs needed for
reproducing the executable from it.  However, as a special exception,
the materials to be distributed need not include anything that is
normally distributed (in either source or binary form) with the major
components (compiler, kernel, and so on) of the operating system on
which the executable runs, unless that component itself accompanies
the executable.

  It may happen that this requirement contradicts the license
restrictions of other proprietary libraries that do not normally
accompany the operating system.  Such a contradiction means you cannot
use both them and the Library together in an executable that you
distribute.

  7. You may place library facilities that are a work based on the
Library side-by-side in a single library together with other library
facilities not covered by this License, and distribute such a combined
library, provided that the separate distribution of the work based on
the Library and of the other library facilities is otherwise
permitted, and provided that you do these two things:

    a) Accompany the combined library with a copy of the same work
    based on the Library, uncombined with any other library
    facilities.  This must be distributed under the terms of the
    Sections above.

    b) Give prominent notice with the combined library of the fact
    that part of it is a work based on the Library, and explaining
    where to find the accompanying uncombined form of the same work.

  8. You may not copy, modify, sublicense, link with, or distribute
the Library except as expressly provided under this License.  Any
attempt otherwise to copy, modify, sublicense, link with, or
distribute the Library is void, and will automatically terminate your
rights under this License.  However, parties who have received copies,
or rights, from you under this License will not have their licenses
terminated so long as such parties remain in full compliance.

  9. You are not required to accept this License, since you have not
signed it.  However, nothing else grants you permission to modify or
distribute the Library or its derivative works.  These actions are
prohibited by law if you do not accept this License.  Therefore, by
modifying or distributing the Library (or any work based on the
Library), you indicate your acceptance of this License to do so, and
all its terms and conditions for copying, distributing or modifying
the Library or works based on it.

  10. Each time you redistribute the Library (or any work based on the
Library), the recipient automatically receives a license from the
original licensor to copy, distribute, link with or modify the Library
subject to these terms and conditions.  You may not impose any further
restrictions on the recipients' exercise of the rights granted herein.
You are not responsible for enforcing compliance by third parties with
this License.

  11. If, as a consequence of a court judgment or allegation of patent
infringement or for any other reason (not limited to patent issues),
conditions are imposed on you (whether by court order, agreement or
otherwise) that contradict the conditions of this License, they do not
excuse you from the conditions of this License.  If you cannot
distribute so as to satisfy simultaneously your obligations under this
License and any other pertinent obligations, then as a consequence you
may not distribute the Library at all.  For example, if a patent
license would not permit royalty-free redistribution of the Library by
all those who receive copies directly or indirectly through you, then
the only way you could satisfy both it and this License would be to
refrain entirely from distribution of the Library.

If any portion of this section is held invalid or unenforceable under any
particular circumstance, the balance of the section is intended to apply,
and the section as a whole is intended to apply in other circumstances.

It is not the purpose of this section to induce you to infringe any
patents or other property right claims or to contest validity of any
such claims; this section has the sole purpose of protecting the
integrity of the free software distribution system which is
implemented by public license practices.  Many people have made
generous contributions to the wide range of software distributed
through that system in reliance on consistent application of that
system; it is up to the author/donor to decide if he or she is willing
to distribute software through any other system and a licensee cannot
impose that choice.

This section is intended to make thoroughly clear what is believed to
be a consequence of the rest of this License.

  12. If the distribution and/or use of the Library is restricted in
certain countries either by patents or by copyrighted interfaces, the
original copyright holder who places the Library under this License may add
an explicit geographical distribution limitation excluding those countries,
so that distribution is permitted only in or among countries not thus
excluded.  In such case, this License incorporates the limitation as if
written in the body of this License.

  13. The Free Software Foundation may publish revised and/or new
versions of the Lesser General Public License from time to time.
Such new versions will be similar in spirit to the present version,
but may differ in detail to address new problems or concerns.

Each version is given a distinguishing version number.  If the Library
specifies a version number of this License which applies to it and
"any later version", you have the option of following the terms and
conditions either of that version or of any later version published by
the Free Software Foundation.  If the Library does not specify a
license version number, you may choose any version ever published by
the Free Software Foundation.

  14. If you wish to incorporate parts of the Library into other free
programs whose distribution conditions are incompatible with these,
write to the author to ask for permission.  For software which is
copyrighted by the Free Software Foundation, write to the Free
Software Foundation; we sometimes make exceptions for this.  Our
decision will be guided by the two goals of preserving the free status
of all derivatives of our free software and of promoting the sharing
and reuse of software generally.

                            NO WARRANTY

  15. BECAUSE THE LIBRARY IS LICENSED FREE OF CHARGE, THERE IS NO
WARRANTY FOR THE LIBRARY, TO THE EXTENT PERMITTED BY APPLICABLE LAW.
EXCEPT WHEN OTHERWISE STATED IN WRITING THE COPYRIGHT HOLDERS AND/OR
OTHER PARTIES PROVIDE THE LIBRARY "AS IS" WITHOUT WARRANTY OF ANY
KIND, EITHER EXPRESSED OR IMPLIED, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
PURPOSE.  THE ENTIRE RISK AS TO THE QUALITY AND PERFORMANCE OF THE
LIBRARY IS WITH YOU.  SHOULD THE LIBRARY PROVE DEFECTIVE, YOU ASSUME
THE COST OF ALL NECESSARY SERVICING, REPAIR OR CORRECTION.

  16. IN NO EVENT UNLESS REQUIRED BY APPLICABLE LAW OR AGREED TO IN
WRITING WILL ANY COPYRIGHT HOLDER, OR ANY OTHER PARTY WHO MAY MODIFY
AND/OR REDISTRIBUTE THE LIBRARY AS PERMITTED ABOVE, BE LIABLE TO YOU
FOR DAMAGES, INCLUDING ANY GENERAL, SPECIAL, INCIDENTAL OR
CONSEQUENTIAL DAMAGES ARISING OUT OF THE USE OR INABILITY TO USE THE
LIBRARY (INCLUDING BUT NOT LIMITED TO LOSS OF DATA OR DATA BEING
RENDERED INACCURATE OR LOSSES SUSTAINED BY YOU OR THIRD PARTIES OR A
FAILURE OF THE LIBRARY TO OPERATE WITH ANY OTHER SOFTWARE), EVEN IF
SUCH HOLDER OR OTHER PARTY HAS BEEN ADVISED OF THE POSSIBILITY OF SUCH
DAMAGES.

                     END OF TERMS AND CONDITIONS

           How to Apply These Terms to Your New Libraries

  If you develop a new library, and you want it to be of the greatest
possible use to the public, we recommend making it free software that
everyone can redistribute and change.  You can do so by permitting
redistribution under these terms (or, alternatively, under the terms of the
ordinary General Public License).

  To apply these terms, attach the following notices to the library.  It is
safest to attach them to the start of each source file to most effectively
convey the exclusion of warranty; and each file should have at least the
"copyright" line and a pointer to where the full notice is found.

    <one line to give the library's name and a brief idea of what it does.>
    Copyright (C) <year>  <name of author>

    This library is free software; you can redistribute it and/or
    modify it under the terms of the GNU Lesser General Public
    License as published by the Free Software Foundation; either
    version 2.1 of the License, or (at your option) any later version.

    This library is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
    Lesser General Public License for more details.

    You should have received a copy of the GNU Lesser General Public
    License along with this library; if not, write to the Free Software
    Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA

Also add information on how to contact you by electronic and paper mail.

You should also get your employer (if you work as a programmer) or your
school, if any, to sign a "copyright disclaimer" for the library, if
necessary.  Here is a sample; alter the names:

  Yoyodyne, Inc., hereby disclaims all copyright interest in the
  library `Frob' (a library for tweaking knobs) written by James Random Hacker.

  <signature of Ty Coon>, 1 April 1990
  Ty Coon, President of Vice

That's all there is to it!



~~~~~~~~

[Back to contents](#contents)

<a name="section-18"></a>

## 18 · Apache License 2.0

**Shader tools with Apache 2.0 notices**

- [glslang](#section-14) — the Apache 2.0 notice covers `update_glslang_sources.py`. Other files have separate terms.
- [SPIRV-Tools](#section-15) — the tool sources listed under Apache 2.0 in the component notices.
- [SPIRV-Cross](#section-16) — the code generator is available under Apache 2.0 or MIT. ISO DataMosh uses the MIT option for generated helper code where applicable.

These tools support offline Metal shader generation. ISO DataMosh itself uses LGPL 2.1 or later.

~~~~~~~~text

                                 Apache License
                           Version 2.0, January 2004
                        http://www.apache.org/licenses/

   TERMS AND CONDITIONS FOR USE, REPRODUCTION, AND DISTRIBUTION

   1. Definitions.

      "License" shall mean the terms and conditions for use, reproduction,
      and distribution as defined by Sections 1 through 9 of this document.

      "Licensor" shall mean the copyright owner or entity authorized by
      the copyright owner that is granting the License.

      "Legal Entity" shall mean the union of the acting entity and all
      other entities that control, are controlled by, or are under common
      control with that entity. For the purposes of this definition,
      "control" means (i) the power, direct or indirect, to cause the
      direction or management of such entity, whether by contract or
      otherwise, or (ii) ownership of fifty percent (50%) or more of the
      outstanding shares, or (iii) beneficial ownership of such entity.

      "You" (or "Your") shall mean an individual or Legal Entity
      exercising permissions granted by this License.

      "Source" form shall mean the preferred form for making modifications,
      including but not limited to software source code, documentation
      source, and configuration files.

      "Object" form shall mean any form resulting from mechanical
      transformation or translation of a Source form, including but
      not limited to compiled object code, generated documentation,
      and conversions to other media types.

      "Work" shall mean the work of authorship, whether in Source or
      Object form, made available under the License, as indicated by a
      copyright notice that is included in or attached to the work
      (an example is provided in the Appendix below).

      "Derivative Works" shall mean any work, whether in Source or Object
      form, that is based on (or derived from) the Work and for which the
      editorial revisions, annotations, elaborations, or other modifications
      represent, as a whole, an original work of authorship. For the purposes
      of this License, Derivative Works shall not include works that remain
      separable from, or merely link (or bind by name) to the interfaces of,
      the Work and Derivative Works thereof.

      "Contribution" shall mean any work of authorship, including
      the original version of the Work and any modifications or additions
      to that Work or Derivative Works thereof, that is intentionally
      submitted to Licensor for inclusion in the Work by the copyright owner
      or by an individual or Legal Entity authorized to submit on behalf of
      the copyright owner. For the purposes of this definition, "submitted"
      means any form of electronic, verbal, or written communication sent
      to the Licensor or its representatives, including but not limited to
      communication on electronic mailing lists, source code control systems,
      and issue tracking systems that are managed by, or on behalf of, the
      Licensor for the purpose of discussing and improving the Work, but
      excluding communication that is conspicuously marked or otherwise
      designated in writing by the copyright owner as "Not a Contribution."

      "Contributor" shall mean Licensor and any individual or Legal Entity
      on behalf of whom a Contribution has been received by Licensor and
      subsequently incorporated within the Work.

   2. Grant of Copyright License. Subject to the terms and conditions of
      this License, each Contributor hereby grants to You a perpetual,
      worldwide, non-exclusive, no-charge, royalty-free, irrevocable
      copyright license to reproduce, prepare Derivative Works of,
      publicly display, publicly perform, sublicense, and distribute the
      Work and such Derivative Works in Source or Object form.

   3. Grant of Patent License. Subject to the terms and conditions of
      this License, each Contributor hereby grants to You a perpetual,
      worldwide, non-exclusive, no-charge, royalty-free, irrevocable
      (except as stated in this section) patent license to make, have made,
      use, offer to sell, sell, import, and otherwise transfer the Work,
      where such license applies only to those patent claims licensable
      by such Contributor that are necessarily infringed by their
      Contribution(s) alone or by combination of their Contribution(s)
      with the Work to which such Contribution(s) was submitted. If You
      institute patent litigation against any entity (including a
      cross-claim or counterclaim in a lawsuit) alleging that the Work
      or a Contribution incorporated within the Work constitutes direct
      or contributory patent infringement, then any patent licenses
      granted to You under this License for that Work shall terminate
      as of the date such litigation is filed.

   4. Redistribution. You may reproduce and distribute copies of the
      Work or Derivative Works thereof in any medium, with or without
      modifications, and in Source or Object form, provided that You
      meet the following conditions:

      (a) You must give any other recipients of the Work or
          Derivative Works a copy of this License; and

      (b) You must cause any modified files to carry prominent notices
          stating that You changed the files; and

      (c) You must retain, in the Source form of any Derivative Works
          that You distribute, all copyright, patent, trademark, and
          attribution notices from the Source form of the Work,
          excluding those notices that do not pertain to any part of
          the Derivative Works; and

      (d) If the Work includes a "NOTICE" text file as part of its
          distribution, then any Derivative Works that You distribute must
          include a readable copy of the attribution notices contained
          within such NOTICE file, excluding those notices that do not
          pertain to any part of the Derivative Works, in at least one
          of the following places: within a NOTICE text file distributed
          as part of the Derivative Works; within the Source form or
          documentation, if provided along with the Derivative Works; or,
          within a display generated by the Derivative Works, if and
          wherever such third-party notices normally appear. The contents
          of the NOTICE file are for informational purposes only and
          do not modify the License. You may add Your own attribution
          notices within Derivative Works that You distribute, alongside
          or as an addendum to the NOTICE text from the Work, provided
          that such additional attribution notices cannot be construed
          as modifying the License.

      You may add Your own copyright statement to Your modifications and
      may provide additional or different license terms and conditions
      for use, reproduction, or distribution of Your modifications, or
      for any such Derivative Works as a whole, provided Your use,
      reproduction, and distribution of the Work otherwise complies with
      the conditions stated in this License.

   5. Submission of Contributions. Unless You explicitly state otherwise,
      any Contribution intentionally submitted for inclusion in the Work
      by You to the Licensor shall be under the terms and conditions of
      this License, without any additional terms or conditions.
      Notwithstanding the above, nothing herein shall supersede or modify
      the terms of any separate license agreement you may have executed
      with Licensor regarding such Contributions.

   6. Trademarks. This License does not grant permission to use the trade
      names, trademarks, service marks, or product names of the Licensor,
      except as required for reasonable and customary use in describing the
      origin of the Work and reproducing the content of the NOTICE file.

   7. Disclaimer of Warranty. Unless required by applicable law or
      agreed to in writing, Licensor provides the Work (and each
      Contributor provides its Contributions) on an "AS IS" BASIS,
      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or
      implied, including, without limitation, any warranties or conditions
      of TITLE, NON-INFRINGEMENT, MERCHANTABILITY, or FITNESS FOR A
      PARTICULAR PURPOSE. You are solely responsible for determining the
      appropriateness of using or redistributing the Work and assume any
      risks associated with Your exercise of permissions under this License.

   8. Limitation of Liability. In no event and under no legal theory,
      whether in tort (including negligence), contract, or otherwise,
      unless required by applicable law (such as deliberate and grossly
      negligent acts) or agreed to in writing, shall any Contributor be
      liable to You for damages, including any direct, indirect, special,
      incidental, or consequential damages of any character arising as a
      result of this License or out of the use or inability to use the
      Work (including but not limited to damages for loss of goodwill,
      work stoppage, computer failure or malfunction, or any and all
      other commercial damages or losses), even if such Contributor
      has been advised of the possibility of such damages.

   9. Accepting Warranty or Additional Liability. While redistributing
      the Work or Derivative Works thereof, You may choose to offer,
      and charge a fee for, acceptance of support, warranty, indemnity,
      or other liability obligations and/or rights consistent with this
      License. However, in accepting such obligations, You may act only
      on Your own behalf and on Your sole responsibility, not on behalf
      of any other Contributor, and only if You agree to indemnify,
      defend, and hold each Contributor harmless for any liability
      incurred by, or claims asserted against, such Contributor by reason
      of your accepting any such warranty or additional liability.

   END OF TERMS AND CONDITIONS

   APPENDIX: How to apply the Apache License to your work.

      To apply the Apache License to your work, attach the following
      boilerplate notice, with the fields enclosed by brackets "[]"
      replaced with your own identifying information. (Don't include
      the brackets!)  The text should be enclosed in the appropriate
      comment syntax for the file format. We also recommend that a
      file or class name and description of purpose be included on the
      same "printed page" as the copyright notice for easier
      identification within third-party archives.

   Copyright [yyyy] [name of copyright owner]

   Licensed under the Apache License, Version 2.0 (the "License");
   you may not use this file except in compliance with the License.
   You may obtain a copy of the License at

       http://www.apache.org/licenses/LICENSE-2.0

   Unless required by applicable law or agreed to in writing, software
   distributed under the License is distributed on an "AS IS" BASIS,
   WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
   See the License for the specific language governing permissions and
   limitations under the License.



~~~~~~~~

[Back to contents](#contents)

<a name="section-19"></a>

## 19 · Source records and checksums

~~~~~~~~text
FFglitch and FFmpeg/ffglitch.lock.json

{
  "name": "FFglitch",
  "version": "0.10.2",
  "source": "https://ffglitch.org/pub/src/ffglitch-0.10.2.tar.xz",
  "sha256": "7aecbbd4ce1b042846e43038be8b4cab16616505279d5310d33d16aa425ba46e",
  "patches": [
    "patches/ffglitch-native-macroblock-hook.patch",
    "patches/ffglitch-json-alignment.patch",
    "patches/ffglitch-pixelsort-hardening.patch",
    "patches/ffglitch-json-macroblock-ownership.patch",
    "patches/ffglitch-jpeg-dc-import.patch",
    "patches/ffglitch-integer-motion-quality.patch",
    "patches/ffglitch-live-pipeline-1.13.0.patch",
    "patches/ffglitch-motion-sense.patch",
    "patches/ffglitch-motion-search-bias.patch",
    "patches/ffglitch-selected-reconstruction-1.16.1.patch",
    "patches/ffglitch-mpeg2-codec-1.52.31.patch"
  ],
  "distribution_note": "Patched source subset for the MPEG-4 Part 2 and MPEG-2 plugin build. Includes FFglitch avcodec and avutil sources, QuickJS, and configure and Make inputs. The patches are recorded for reference and are already applied."
}


FFglitch Scripts/ffglitch-scripts.lock.json

{
  "repository": "https://github.com/ramiropolla/ffglitch-scripts",
  "branch": "main",
  "commit": "3ae36ef943a7fdaedd130cd884b13ae59af1dde4",
  "commit_date": "2025-11-02T18:07:40+01:00",
  "license": "Unlicense",
  "files": [
    {
      "path": "LICENSE",
      "sha256": "6b0382b16279f26ff69014300541967a356a666eb0b91b422f6862f6b7dad17e",
      "bytes": 1211
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/Readme.md",
      "sha256": "1960c88c95029b39855d6c92c9301998a1390d4c711bf10ab586b9ef60cf8db9",
      "bytes": 429
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/RP_average.js",
      "sha256": "d77772208bd24aed640d3dabad7f7286bed7aab98d9c0d5d57f3753770b7cb10",
      "bytes": 2117
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/RP_mv_sink_and_rise.js",
      "sha256": "7979c93c57c5a9fb0c35a2a899833be8a5f74accce97fa8ef652d950214d3519",
      "bytes": 947
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_AverageBastard.js",
      "sha256": "285826a55152c10fe0ee650efdc590226d5dd9ef6bf2b32cad334f66e7b8ff79",
      "bytes": 1961
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_AverageBastard2.js",
      "sha256": "e46c954a8788c2773836bed2fe2b17aed66a5b9f80a4ac56de3a6504b10d1ee9",
      "bytes": 1889
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_AverageBastard3.js",
      "sha256": "878c9d1848795ac176c263fba0d5f05b3fbcd2a76d69912b2799c3f036154336",
      "bytes": 714
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_antiGravity.js",
      "sha256": "ef616688eefca39a853c4eb3b634a4dc8475ff0f823911e6c4fca85a8712a9d8",
      "bytes": 912
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_circle.js",
      "sha256": "22b967d5a268760b69f6c04924aa01e67c9a477c11557b3674e7648dc5367cb1",
      "bytes": 553
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_circular.js",
      "sha256": "76d1823da9356ecc94274f26be813c4340e24880f10640724fc1bc21c0998aea",
      "bytes": 460
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_delay.js",
      "sha256": "88992ba2090add5c0f3b6658b28669479ceca60ce494e9b27631ef07e3ea146f",
      "bytes": 1359
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_doubleRight.js",
      "sha256": "822f4ed02325b0357080483c8a259c4e3f43c738d297a034f5cb05b206d74306",
      "bytes": 536
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_doubleSpeed.js",
      "sha256": "0900f12bf9184aadde21a9bdc030027022dbf98161f790fdcfa3ff90fa76303f",
      "bytes": 413
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_gravity.js",
      "sha256": "9456eae8823f2255d4a8259573f56b54b70a0f349645860000bad6d785cc62ad",
      "bytes": 907
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_horizontalZoom.js",
      "sha256": "ac71ea6cc2d3dfb3a2441cb16d0b08e3c39ca37dbcec8e872877dd5b5c829220",
      "bytes": 727
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_largestRandom.js",
      "sha256": "522565507baab7ac682965aebb3df104fe898f9e36ffe7d268b806ac36fe9adf",
      "bytes": 1006
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_maxZero.js",
      "sha256": "ef607e68c8c0abef3240845e5b663f5a9edc17d749382d391f98e937fb257093",
      "bytes": 699
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_minZero.js",
      "sha256": "10517530e3bf37d2db64a21b6ebedfef3f83c57c3a1a1e94d40d4c9f97db3d96",
      "bytes": 699
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_mirrorX.js",
      "sha256": "af5e4c1ccc611b8061baef3d499ec3027d45685c43332782f9790d74c19aa70d",
      "bytes": 404
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_mirrorY.js",
      "sha256": "1101480ec336bcdf83a4e4617b61c87312731fb2d759b96ed97b5cdad0542e9e",
      "bytes": 404
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_onlyFall.js",
      "sha256": "2125f0b8304850223fb1f2233f3686364efb53034ebf9451fdcc007c5ef01621",
      "bytes": 487
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_onlyRise.js",
      "sha256": "1692e8ec89d5f1a819dc1b5e361059773ae33c04af9b5f1c4f42487f6678ae8a",
      "bytes": 486
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_randomiser.js",
      "sha256": "6dae09215a80db491367017b681b1a157abfad796cd4ff62c10eb89a1f06e9ae",
      "bytes": 776
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_reverse.js",
      "sha256": "379dad4e378ee625bc36ce132446b6a9fe306bcf2ef112a313d8f0457677dcb3",
      "bytes": 362
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_ringBuffer.js",
      "sha256": "b48fb7b3e19397c0c298b30a1360b81d52992d253391ac594030f1471170ac14",
      "bytes": 1837
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_rotate180.js",
      "sha256": "9ccb0fe0a8b98982f88d779b80e19e372d5cc6e40a81e0bcb678b4388ea41fa9",
      "bytes": 380
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_rotate180Negative.js",
      "sha256": "85ed78d3b9e9b3d1c8946fa9dc19176f7cb2554e2090a9535205650f116849b6",
      "bytes": 413
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_slamZoom.js",
      "sha256": "41bc7df7cc9bfd4fd5af5d0bb146e9f1cb15f6dfb542f5ae38c2816c0e5ec5ca",
      "bytes": 714
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_splitPhase.js",
      "sha256": "b10e06697254611a8335db0be2647413a9f999a212fb3b747ec7915aeebed656",
      "bytes": 858
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_swap.js",
      "sha256": "b56971532c923dca4be34d32f9ab370511970ffb3256f4dae1508e14389a7788",
      "bytes": 409
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_verticalZoom.js",
      "sha256": "ca58cd99679854ce907aaf72d288a8708598360748744cce1adb2ef9013b7154",
      "bytes": 726
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_zoomIn.js",
      "sha256": "33f23a23a7b654424f2662a6823590d3f679ae15b49104a529a55b575ef0c8da",
      "bytes": 713
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_zoomInOut.js",
      "sha256": "30ce46d2012006d75cb05cfa9649ca118197c84a9067f11956b18d4e8cd8424c",
      "bytes": 894
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_zoomOut.js",
      "sha256": "fb31d414275603fbf45703e211300aa0f42a673aa6183a16c7ecf7d1d83146f0",
      "bytes": 715
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/instant_damage/dd_zoomWhoops.js",
      "sha256": "06bf0d2d727dc0cb84e89339c1b5bb019addd004c0fff39de195505ad2ffd832",
      "bytes": 718
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(180).js",
      "sha256": "3f00fa48227ac86e686ada9c7e2206f82f8a275c9cc8eaedfdcc1111545b9208",
      "bytes": 1482
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(antiGrav).js",
      "sha256": "4cec162d1d2546a55ad6eb87cd942e981ad30328245ed328fae1e94f4de5f413",
      "bytes": 1877
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(circular).js",
      "sha256": "fdfd53a630d81effa15a8a9be014c9625ce238eae453caa9150c318a22e1f7e2",
      "bytes": 745
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(displaceX).js",
      "sha256": "202546893fb5c99f85ca940134fe97a444c4af9a8a677b15d6ba5b2846c4f53b",
      "bytes": 739
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(displaceY).js",
      "sha256": "dda1dff3316c4b327221960a455bc205a76f7b4c2ae86917f32808a2f43b0cd3",
      "bytes": 739
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(double).js",
      "sha256": "e5e0b7c427bd4026df96869af64a9a0558d63b250c551a9072f2db25c39887fe",
      "bytes": 650
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(grav).js",
      "sha256": "b02451c7d8a98b2e605a260dc0b1fc708d6048d08a38fa39913116d7603f60b5",
      "bytes": 1869
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(invert).js",
      "sha256": "3f12a1964bd0af06f5db3c631c5d6be3cf83072162a675b22a3f119f9dbdba8c",
      "bytes": 652
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(invertN).js",
      "sha256": "1aae4cf7408a06cf82de19b78c0a8b566d4305a5095215eab205e634d12e2a7b",
      "bytes": 938
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(invertRandomN).js",
      "sha256": "e8b28c85c02d4c3e338f0c05892d4ce915848ff76cc30bce4866e3f41d15184d",
      "bytes": 1029
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(progDisplaceX).js",
      "sha256": "ab27f1434cb3e1562fb47d8eda7f9fdca6c17c112ae611399027be76f8688753",
      "bytes": 1267
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(progDisplaceY).js",
      "sha256": "32cfd6be49e87accbab2ace2031c8d5195016d2d5f8128c5e05b560f80be3a57",
      "bytes": 1267
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(progSlamZoom).js",
      "sha256": "18289a90170d8f3cb81dcb31010b014c1f2eac5f7989523ea874bf8a1602c739",
      "bytes": 1363
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(progZoom).js",
      "sha256": "bf5742904572679bd79729f915385b7bbac0ee7a24a32b271ae76d77ea9c8288",
      "bytes": 1357
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(random).js",
      "sha256": "c55282f1b682f89aca3ec736913d6d8d27e3d3e50c2274328d5b70e888e494ea",
      "bytes": 1135
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(randomMultiple).js",
      "sha256": "c6594892c044059db22c2cfbb7378fc71ef88125f84a6a3ca3175707da3cd021",
      "bytes": 805
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(randomX).js",
      "sha256": "a632294bf056202d602b2e5959e394a7d55ada9e90c70b0bc4ccad4dc2283dea",
      "bytes": 1082
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(randomY).js",
      "sha256": "8408719bc9c017bf6f676ebbeb10e8114ebd28c6b4d5f40d727fbb5d80e975c2",
      "bytes": 1065
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(randomZoom).js",
      "sha256": "cf772c717b95d096ee497c7d261ab5aa02906923befe4ddb3fd29a26ebd54fe8",
      "bytes": 1016
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(shear).js",
      "sha256": "0a832052e951abd18553c74a4a1fed40b21c7e67d4fbd6bcdeef3be1be69331a",
      "bytes": 969
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(slamZoom).js",
      "sha256": "c7da040f651ec973992a0b8e137678ac536ee089ff1ee2f106853d48fc7063cf",
      "bytes": 1033
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(sliceHB).js",
      "sha256": "1775f414c8d216182f1c366e285294a9aaec11270caf529657a6be2e179ef9f7",
      "bytes": 905
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(sliceHT).js",
      "sha256": "27d4378bf4540e5918f9acbd11ce5ed5786de18dd5c3e6286f8e8859bc832203",
      "bytes": 902
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(sliceVL).js",
      "sha256": "beedf985520cb34089b1ae6ec41574ac4a73964072cb4a4601427a0a5ad66957",
      "bytes": 902
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(sliceVR).js",
      "sha256": "64a9e9623c9cfe240273040e54e36d2c7db42d73d1da67186d6773e31a35ab1c",
      "bytes": 903
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(stop).js",
      "sha256": "083b99e7b32e19d721cf5486644f8d5e6c8c44ade73ed5c8c5a768d851d8ef9b",
      "bytes": 650
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(stopX).js",
      "sha256": "a8f04ed853b5dd87f0d82261d2e990de6e461e563954ce8fc02eccdbf0872b14",
      "bytes": 928
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(stopXY).js",
      "sha256": "6dca15719b790fc74b51e607d3f752aafa3ab9df691cae6c69dae20ec24da4f9",
      "bytes": 936
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(stopXYSmash).js",
      "sha256": "817b89095048f4c13802a5b5a28439ccc421425e9963dd3d982a970876a7533b",
      "bytes": 1186
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(stopY).js",
      "sha256": "069ef6f755ef58c8ce8ed1d9da52c88750ff33e04c9be9781a37ff526b9ff09c",
      "bytes": 928
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(swap).js",
      "sha256": "cc7f28d2583392bfae597f7fee80bc8acf33a65e8bf70ae3881b6e61261728c1",
      "bytes": 646
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(swapN).js",
      "sha256": "69379f99fcbc6f40cb875a6f4efbacf30f90ba63c1701904def1e829de2a330a",
      "bytes": 931
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(swapRandomN).js",
      "sha256": "5ba92f9b6b5aa6af7098e5e03de4c645cd30dbfc598052dabf1571a45544991b",
      "bytes": 1025
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(twitch).js",
      "sha256": "6a2561071e4bab71f56607a3ebcffd387f6437787c5cba2f35ea93a44466c76b",
      "bytes": 1389
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(wave).js",
      "sha256": "802cb627bf5f3d827dae7eb3b647c1d7bc401740df000512020c5ad349a423e8",
      "bytes": 1091
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(wave2).js",
      "sha256": "b67f62428dc522462925948efe3dfd362dbf70db4f4ede6655a9969e838ae5e8",
      "bytes": 1117
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/random_damage/dd_RandomDamage(zoom).js",
      "sha256": "b668cd8dc51d385ed7df575211a55602b4be6c5178f09a9865513add397cd244",
      "bytes": 967
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/selective_damage/dd_BlurFastest.js",
      "sha256": "d6f48335fa36ca6163fcf57ddbf069be8e6151a4d9388574ae56039cdac7f8c0",
      "bytes": 1942
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/selective_damage/dd_BlurSlowest.js",
      "sha256": "482df408e9a5db9b7f5e4e394b0dbd5c25d422b46e6f2f7cd453a7cd4479bbe3",
      "bytes": 1999
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/selective_damage/dd_MultiplyFastest.js",
      "sha256": "0d1758b46647d52fd69f7eb01347c4b878c25802a8003c927579b3d6e9646d91",
      "bytes": 939
    },
    {
      "path": "free-for-all/dd-glitch-assist-scriptsv10/selective_damage/dd_MultiplySlowest.js",
      "sha256": "2474c4bb3d3fccbac0a0d5a6e3e37dceb877dd948e755025cb656b46f37f55a5",
      "bytes": 939
    }
  ],
  "scope": "DD GlitchAssist collection and upstream license"
}


FFGL SDK/PROVENANCE.json

{
  "library": "FFGL SDK",
  "plugin_api_target": "2.2",
  "source": "Official repository clone",
  "upstream": "https://github.com/resolume/ffgl",
  "commit": "5b6e07840277df9ec35a228b9eb067636316350f",
  "license": "BSD-3-Clause",
  "license_file": "LICENSE.md",
  "modifications": [
    {
      "file": "source/lib/ffglex/FFGLUtilities.cpp",
      "change": "Normalize Windows.h include to windows.h for case-sensitive MinGW cross-compilation; no runtime or algorithm change."
    },
    {
      "file": "source/lib/ffgl/FFGLPluginManager.h",
      "change": "Made GetParamElementName, SetParamElementValue, GetNumPendingParamEvents and ConsumeParamEvents virtual so the plugin can override them."
    }
  ],
  "integration_date": "2026-12-22"
}


GLEW/PROVENANCE.json

{
  "library": "GLEW",
  "version": "2.2.0",
  "source": "GLEW 2.2.0 headers and loader from the original ISO DataMosh source distribution",
  "upstream": "https://github.com/nigels-com/glew",
  "upstream_archive_comparison": "Not performed; no byte-identical upstream claim",
  "license_file": "LICENSE.txt",
  "sha256": {
    "LICENSE.txt": "8991cd11befec7c6a63662700f03c0cc42e864b6e77c7e70b80297c951a7f0ff",
    "include/GL/eglew.h": "ee79be7fd5a4e0cacdf084c0e8b8a91f6d5b584bebea5eb029a6c818bb52e134",
    "include/GL/glew.h": "d3a05edf0b6c45bdbdb5704cacfa68a4666ae682e09b7970bb7310d38cfc3d0e",
    "include/GL/glxew.h": "3636de3f32d25e85d45a7d4e54d82a805a4552f89f58255624efe7357352ec52",
    "include/GL/wglew.h": "f9cca214f4d1937068d42de9be921b37a6d86e90c090b8a1b9649231be053c8d",
    "src/glew.c": "1854f4a3607cc6fa8efdd915a8077c24073d2dd837fccc488af64ac2aafe2ac0"
  }
}


zlib/PROVENANCE.json

{
  "name": "zlib",
  "version": "1.4",
  "release_date": "2026-11-04",
  "source_url": "https://zlib.net/zlib-1.4.tar.xz",
  "source_sha256": "4f11c512053d7bab8d9e9b89bde3575add3e4c50a383b42ef6cb837035fc5a7c",
  "hash_reference_url": "https://zlib.net/",
  "hash_verified": true,
  "signature_verified": false,
  "retrieved_utc": "2026-11-12T16:04:01.587593+00:00",
  "source_modifications": [],
  "license_file": "LICENSE"
}


~~~~~~~~

[Back to contents](#contents)
