# ISO DataMosh
This FFGL plugin datamoshes your visuals in real-time to create glitchy smearing and digital decay. Combine 143 Mosh Mods across 3 mod bays to manipulate motion vectors and create complex glitch effects. Includes 5 different live refresh techniques to help keep your visuals from glitching out too much. Automatically detect scene cuts so that the motion vectors transition between cuts. Choose between the MPEG-4 Part 2 codec for traditional datamoshing or the MPEG-2 codec for a DVD-style glitch flavor. Comes with 30 Resolume presets to kickstart your experimentation. Built with a GPU-powered engine and automatic CPU fallback. Check out the [user manual](USER_MANUAL.md) for more info.
<br><br>

## Download the FFGL plugin
- Available for Windows & Mac
- Minimum version of Resolume required: v7.03.0
- https://www.patreon.com/c/isoscelesVJ
<br><br>

## Behind the scenes
- It’s been a long-term dream of mine to create a real-time datamoshing tool for VJing. I had a ton of ideas that I experimented with throughout the development of this FFGL plugin. The foundation of this FFGL plugin is the [FFglitch](https://github.com/ramiropolla/ffglitch-core) and [FFedit](https://github.com/Edesem/FFedit) codebases. For many years I've used [dd_GlitchAssist](https://dazdisley.co.uk/dd_GlitchAssist/) in my [VJ packs](https://www.jasonfletcher.info/vjloops/datamosh-madness.html) and I was thrilled to discover that the [Daz Disley's scripts](https://github.com/ramiropolla/ffglitch-scripts/tree/main/free-for-all/dd-glitch-assist-scriptsv10) had been open-sourced. Those scripts served as a springboard for creating a collection of 143 Mosh Mods. Over the course of 39 days and 267 iterations, I used ChatGPT 6.3 Astra Pro to develop this codebase, refine its features, fix bugs, and optimize the GPU engine.
- Many thanks to the team of beta testers: _CB1116, Christian Craigen, Dragoo, Firecat, Gpot, Kevin Von Krol, Optic Tempo, Panopticon.Party, RexAffects, RooTxVisualS, SnacknPack, Visional, zzyzz_
<br><br>

## Build from source
Use a short checkout path without spaces. FFglitch requires this for out-of-tree builds. Run the commands from the repository root in Bash.

Install CMake 3.20 or later, Ninja, GNU Make, and NASM. Python 3.10 or later is recommended for the source checks. The repository includes the library sources and generated shaders. The dependency scripts build the patched FFglitch libraries and zlib locally. Keep the supplied headers and libraries together because the plugin uses private codec callbacks.

| Target | GPU engine | Build output |
| --- | --- | --- |
| Windows x64 | OpenGL 4.3 | `build/windows-x64/ISODataMosh.dll` |
| MacOS 11 and later (Apple Silicon & Intel) | Metal | `build/macos/universal/ISODataMosh.bundle` |

### Windows x64
Use a Linux build host with GCC, G++, and a MinGW-w64 x86-64 POSIX-thread toolchain on `PATH`. Include the target binutils and `windres`. The scripts recognize the `x86_64-w64-mingw32-gcc-posix` and `x86_64-w64-mingw32-g++-posix` executables and their unsuffixed POSIX equivalents.

```bash
bash scripts/build_ffglitch.sh windows
bash scripts/build_windows.sh
```

The first command builds zlib and FFglitch. The second builds the unsigned DLL. After editing just the plugin, rerun the second command. For dependency errors, check `build/ffglitch-windows/configure.log` and `build/ffglitch-windows/build.log`.

### MacOS universal
Use a Mac with Xcode Command Line Tools, a macOS SDK, and the build tools above. NASM is needed for the Intel slice even when building on Apple silicon.

```bash
bash scripts/build_macos.sh
```

The script builds dependencies and the plugin for each architecture, merges the two slices with `lipo`, then ad hoc signs and verifies the bundle when Apple’s `codesign` is available. Developer ID signing and notarization are separate distribution steps.

On a machine with limited memory, use `ISO_BUILD_JOBS=2 ISO_SPLIT_METAL_REGISTRY=ON bash scripts/build_macos.sh`. This uses Python to split the embedded Metal source into smaller compilation units.
<br><br>

## Source and generated files
The [plugin entry point](src/ISODatamosh.cpp) registers the parameters. CPU processing lives in [src/codec](src/codec), GPU processing in [src/gpu](src/gpu), and shader sources in [shaders](shaders). See the [Mod control ranges](docs/MOD_BAY_RANGES.csv) for the three bays.

CMake checks the Help catalog and platform shaders when it finds Python. To change the Help text, edit [en.json](docs/help/en.json), then regenerate and verify it.

```bash
python3 -B scripts/generate_help.py
python3 -B scripts/generate_help.py --check
```

The [parameter reference](docs/help/attribute_contract.txt) preserves the original IDs and labels used by the generator to check Help routing. The generator maps them to the current layout. Rebuilding the embedded Metal shaders after changing shader code also requires `glslangValidator`, `spirv-val`, and `spirv-cross`.
<br><br>

## License
ISO DataMosh is free software. You may redistribute it and modify it under the [GNU Lesser General Public License](LICENSE) as published by the Free Software Foundation, either version 2.1 or, at your option, any later version (`LGPL-2.1-or-later`). ISO DataMosh comes without warranty, including any implied warranty of merchantability or fitness for a particular purpose.

Both builds statically link modified FFglitch libraries based on FFmpeg under LGPL-2.1-or-later. To rebuild with your own changes, edit the bundled library sources and follow the build instructions from a clean checkout. Use the source that matches your binary release.

Third-party components retain their own licenses and copyright notices. See [Third-party notices](THIRD_PARTY_NOTICES.md) for component terms.
