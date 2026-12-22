#!/usr/bin/env bash
# Build the pinned, vendored zlib as a static library. No network access.
set -euo pipefail
ISO_SOURCE_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
ISO_ZLIB_PLATFORM=${1:-windows}
ISO_ZLIB_BUILD=${2:-"$ISO_SOURCE_DIR/build/zlib-$ISO_ZLIB_PLATFORM"}
case "$ISO_ZLIB_PLATFORM" in
    native|windows) ;;
    *) printf '%s\n' 'Usage: build_zlib.sh [native|windows] [build-directory]' >&2; exit 2 ;;
esac
mkdir -p "$ISO_ZLIB_BUILD"
ISO_ZLIB_BUILD=$(cd -- "$ISO_ZLIB_BUILD" && pwd -P)
ISO_BUILD_LOG="$ISO_ZLIB_BUILD/build-script.log"
printf 'Pinned zlib 1.4 static %s build\n' "$ISO_ZLIB_PLATFORM" > "$ISO_BUILD_LOG"
source "$ISO_SOURCE_DIR/scripts/build_common.sh"
ISO_ZLIB_ARGS=(
    -S "$ISO_SOURCE_DIR/third_party/zlib" -B "$ISO_ZLIB_BUILD" -G Ninja
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_POSITION_INDEPENDENT_CODE=ON
    -DCMAKE_INSTALL_PREFIX="$ISO_ZLIB_BUILD/install" -DCMAKE_INSTALL_LIBDIR=lib
    -DZLIB_BUILD_SHARED=OFF -DZLIB_BUILD_STATIC=ON -DZLIB_BUILD_TESTING=OFF
)
if [[ "$ISO_ZLIB_PLATFORM" == windows ]]; then
    ISO_ZLIB_ARGS+=( -DCMAKE_TOOLCHAIN_FILE="$ISO_SOURCE_DIR/cmake/mingw-x64.cmake" )
fi
iso_run_logged cmake "${ISO_ZLIB_ARGS[@]}"
iso_run_logged cmake --build "$ISO_ZLIB_BUILD" --parallel "${ISO_BUILD_JOBS:-4}"
iso_run_logged cmake --install "$ISO_ZLIB_BUILD"
if [[ "$ISO_ZLIB_PLATFORM" == windows ]]; then
    # Upstream 1.4 uses libzs.a on Windows. FFglitch's zlib feature probe
    # expects -lz; provide an identical archive name inside this build only.
    iso_run_logged cmake -E copy_if_different "$ISO_ZLIB_BUILD/install/lib/libzs.a" "$ISO_ZLIB_BUILD/install/lib/libz.a"
fi
test -s "$ISO_ZLIB_BUILD/install/lib/libz.a"
test -s "$ISO_ZLIB_BUILD/install/include/zlib.h"
printf 'Built static zlib in %s\n' "$ISO_ZLIB_BUILD/install" | tee -a "$ISO_BUILD_LOG"
