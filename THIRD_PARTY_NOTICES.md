# Third-party notices

The original ISO DataMosh code is licensed under [LGPL-2.1-or-later](LICENSE). Third-party code retains its own licenses and copyright notices. The [licenses](licenses) directory includes copies of the principal terms. This inventory describes the plugin build. Individual components and optional upstream sources can have different terms.

## Host interface and graphics

- [Resolume FFGL](https://github.com/resolume/ffgl) at revision `5b6e07840277df9ec35a228b9eb067636316350f` provides the FFGL 2.2 host interface. The [SDK library](third_party/ffgl/source/lib) has two local changes. [FFGLUtilities.cpp](third_party/ffgl/source/lib/ffglex/FFGLUtilities.cpp) uses lowercase `windows.h` for case-sensitive builds. [FFGLPluginManager.h](third_party/ffgl/source/lib/ffgl/FFGLPluginManager.h) makes four parameter element and event methods virtual. Use the bundled SDK headers and implementation together. See the [SDK modification record](third_party/ffgl/PROVENANCE.json) and [BSD 3-Clause notice](licenses/FFGL_BSD_3_CLAUSE.txt).
- [GLEW 2.2.0](https://github.com/nigels-com/glew) supplies the Windows OpenGL loader. The [source and headers](third_party/glew) retain the [GLEW, Mesa, and Khronos notices](licenses/GLEW_NOTICES.txt). The MPEG-4 backend also includes [Khronos headers](src/gpu/mpeg4/include/PROVENANCE.json) with [MIT notices](src/gpu/mpeg4/licenses/KHRONOS-MIT.txt).
- The GPU codec implementations originate in ISO MPEG4 Shader Lab 0.3.0 and FFglitch Shader Lab 0.4.0. Their LGPL-2.1-or-later codec code and shader adaptations identify the original FFmpeg authors and files. See the retained [MPEG-4 notices](src/gpu/mpeg4/licenses) and [MPEG-2 notices](src/gpu/mpeg2/licenses). References to standalone tools or archives in those upstream notices describe the original projects.
- The scalar forward transform derives from the Independent JPEG Group. **This software is based in part on the work of the Independent JPEG Group.** See the [IJG notice](src/gpu/mpeg2/licenses/IJG-notice.txt) and [IJG README](src/gpu/mpeg4/licenses/IJG-README.txt).

The [Metal registry](src/gpu/metal) is generated offline from the shader sources. Tool notices cover [glslang](licenses/GLSLANG_TOOLS_TOOL_NOTICES.txt), [SPIRV-Tools](licenses/SPIRV_TOOLS_TOOL_NOTICES.txt), and [SPIRV-Cross](licenses/SPIRV_CROSS_TOOL_NOTICES.txt), including the [MIT notice for generated helper code](licenses/SPIRV_CROSS_MIT.txt) and [Apache 2.0 text](licenses/APACHE-2.0.txt). The macOS build uses system frameworks including Metal, IOSurface, Foundation, and OpenGL. Apple SDKs and shader compiler binaries are external tools.

## FFglitch, FFmpeg, and QuickJS

The [vendored source](third_party/ffglitch) is a build subset of [FFglitch 0.10.2](https://ffglitch.org/pub/src/ffglitch-0.10.2.tar.xz) by Ramiro Polla and contributors, based on FFmpeg. Its [source record](third_party/ffglitch.lock.json) lists the upstream archive hash and the [local patches](patches). The source already includes the changes. Do not reapply the patches.

The CPU engine links static `libavcodec` and `libavutil` for MPEG-4 Part 2 and MPEG-2. The build disables GPL, version-3, nonfree, network, and automatic external library selection. This configuration reports LGPL version 2.1 or later. See the [upstream licensing overview](third_party/ffglitch/LICENSE.md) and [LGPL 2.1 text](licenses/LGPL-2.1.txt). The [JSON implementation](third_party/ffglitch/libavutil/json.c) and [header](third_party/ffglitch/libavutil/json.h) retain Ramiro Polla’s MIT permission notice. FFglitch’s embedded [QuickJS](third_party/ffglitch/libavutil/quickjs) retains the [QuickJS MIT license](licenses/QUICKJS_MIT.txt).

The repository includes the source, headers, build scripts, and generated inputs needed to rebuild and relink the plugin with modified libraries. FFglitch reads some upstream Makefiles under `tests`, `tools`, and `doc` during normal library builds. The subset supports the plugin configuration in [the build instructions](README.md#build-from-source).

### Local changes in 1.54.61

The dated notices in the FFglitch and FFGL files record the **2026-12-22** integration of the existing changes into this source release. Earlier development dates are unavailable. The 11 patches in the [FFglitch source record](third_party/ffglitch.lock.json) reproduce the changes to 18 files before the notices were added.

| FFglitch directory | Changes |
| --- | --- |
| [libavcodec](third_party/ffglitch/libavcodec) | Private callbacks, motion estimation, coefficient reconstruction, MPEG-2 edge handling, intra block counts, bitstream reuse and JSON ownership |
| [libavutil](third_party/ffglitch/libavutil) | JSON memory alignment, reuse and allocation tracking |
| [libavfilter](third_party/ffglitch/libavfilter/pixelsort.cpp) | Pixel sorting comparisons and allocation error handling. Both plugin builds disable this filter library. |

For the GPU ports, the [MPEG-2](shaders/mpeg2) and [MPEG-4](shaders/mpeg4) shader sources retain the relevant upstream credits. The plugin adapts the codec pipelines for real-time motion editing and reconstruction. The [Metal generator](src/gpu/metal/generate_shaders.py) produces the embedded registry from shader sources.

## Mod scripts

The DD GlitchAssist collection comes from Daz Disley’s dd_GlitchAssist and Ramiro Polla’s [ffglitch-scripts](https://github.com/ramiropolla/ffglitch-scripts) at commit `3ae36ef943a7fdaedd130cd884b13ae59af1dde4`. The [port’s README](third_party/ffglitch-scripts/free-for-all/dd-glitch-assist-scriptsv10/Readme.md) credits the original collection. The included [Unlicense](third_party/ffglitch-scripts/LICENSE) comes from the ffglitch-scripts repository.

The [source inventory](third_party/ffglitch-scripts.lock.json) records hashes for the included files. The [generator](scripts/embed_scripts.py) uses the original catalog order for stable IDs and embeds the 52 active legacy effects. The [adapter manifest](src/scripts/catalog_manifest.json) records the transformations. The legacy GPU ports adapt the same algorithms. The native Mods and bounded elementary math helpers were developed for the plugin.

## zlib and runtime libraries

- The [zlib 1.4 library](third_party/zlib) by Jean-loup Gailly and Mark Adler is built statically. See its [permission notice](licenses/ZLIB_LICENSE.txt) and [archive provenance](third_party/zlib/PROVENANCE.json). The Windows dependency script copies `libzs.a` to `libz.a` for FFglitch’s linker probe.
- The Windows build uses the MinGW-w64 POSIX toolchain and statically links compiler runtime components. See the [MinGW-w64 and winpthreads notices](licenses/MINGW_W64_NOTICES.txt), [GCC runtime notices and exception](licenses/GCC_RUNTIME_NOTICES.txt), and [GPL 3 text](licenses/GPL-3.txt). Operating system libraries are provided by the host.
