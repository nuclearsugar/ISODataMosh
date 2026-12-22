#!/usr/bin/env bash
set -euo pipefail

# Requires the documented MinGW-w64 POSIX toolchain, CMake and Ninja on PATH.
# Build matching FFglitch libraries with build_ffglitch.sh first.
# Usage: build_windows.sh [plugin-build-directory] [ffglitch-build-directory]
ISO_SOURCE_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
ISO_PLUGIN_BUILD=${1:-"$ISO_SOURCE_DIR/build/windows-x64"}
ISO_CODEC_BUILD=${2:-"$ISO_SOURCE_DIR/build/ffglitch-windows"}
ISO_ZLIB_PREFIX=${ISO_ZLIB_ROOT:-${ISO_ZLIB_BUILD_DIR:-"$ISO_SOURCE_DIR/build/zlib-windows"}/install}
ISO_BUILD_JOBS=${ISO_BUILD_JOBS:-4}
mkdir -p "$ISO_PLUGIN_BUILD"
ISO_PLUGIN_BUILD=$(cd -- "$ISO_PLUGIN_BUILD" && pwd -P)
ISO_BUILD_LOG="$ISO_PLUGIN_BUILD/build-script.log"
printf 'ISO DataMosh Windows x64 build\n' > "$ISO_BUILD_LOG"
source "$ISO_SOURCE_DIR/scripts/build_common.sh"

iso_run_logged cmake --version
iso_run_logged ninja --version
iso_run_logged cmake -S "$ISO_SOURCE_DIR" -B "$ISO_PLUGIN_BUILD" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$ISO_SOURCE_DIR/cmake/mingw-x64.cmake" \
    -DCMAKE_BUILD_TYPE=Release \
    -DFFGLITCH_BUILD_DIR="$ISO_CODEC_BUILD" -DISO_ZLIB_ROOT="$ISO_ZLIB_PREFIX"
iso_run_logged cmake --build "$ISO_PLUGIN_BUILD" --parallel "$ISO_BUILD_JOBS" --verbose

if command -v x86_64-w64-mingw32-objdump >/dev/null 2>&1
then
    iso_run_logged x86_64-w64-mingw32-objdump -f "$ISO_PLUGIN_BUILD/ISODataMosh.dll"
else
    iso_run_logged objdump -f "$ISO_PLUGIN_BUILD/ISODataMosh.dll"
fi
printf 'Built: %s\nNative Windows/Resolume runtime validation is a separate step.\n' "$ISO_PLUGIN_BUILD/ISODataMosh.dll" | tee -a "$ISO_BUILD_LOG"
