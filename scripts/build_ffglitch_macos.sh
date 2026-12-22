#!/usr/bin/env bash
# Build the pinned zlib and FFglitch sources for one Mac architecture.
set -euo pipefail
ISO_SOURCE_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
ISO_DEP_ARCH=${1:-arm64}
ISO_DEP_BUILD=${2:-"$ISO_SOURCE_DIR/build/macos/deps-$ISO_DEP_ARCH"}
mkdir -p "$ISO_DEP_BUILD"
ISO_DEP_BUILD=$(cd -- "$ISO_DEP_BUILD" && pwd -P)
ISO_BUILD_LOG="$ISO_DEP_BUILD/build-script.log"
printf 'ISO DataMosh pinned dependencies: macOS %s\n' "$ISO_DEP_ARCH" > "$ISO_BUILD_LOG"
source "$ISO_SOURCE_DIR/scripts/build_common.sh"
source "$ISO_SOURCE_DIR/scripts/macos_common.sh"
iso_macos_setup "$ISO_DEP_ARCH"
if [[ "$ISO_DEP_ARCH" == x86_64 ]] && ! command -v nasm >/dev/null; then
    printf '%s\n' 'NASM is required to retain Intel codec runtime-dispatched SIMD.' >&2; exit 2
fi
iso_run_logged cmake -S "$ISO_SOURCE_DIR/third_party/zlib" -B "$ISO_DEP_BUILD/zlib" -G Ninja \
    "${ISO_MACOS_CMAKE_ARGS[@]}" -DCMAKE_BUILD_TYPE=Release -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
    -DCMAKE_INSTALL_PREFIX="$ISO_DEP_BUILD/zlib/install" -DCMAKE_INSTALL_LIBDIR=lib \
    -DZLIB_BUILD_SHARED=OFF -DZLIB_BUILD_STATIC=ON -DZLIB_BUILD_TESTING=OFF
iso_run_logged cmake --build "$ISO_DEP_BUILD/zlib" --parallel "${ISO_BUILD_JOBS:-4}"
iso_run_logged cmake --install "$ISO_DEP_BUILD/zlib"
test -s "$ISO_DEP_BUILD/zlib/install/lib/libz.a"
mkdir -p "$ISO_DEP_BUILD/ffglitch" "$ISO_DEP_BUILD/wrappers"
iso_macos_compiler_wrapper "$ISO_DEP_BUILD/wrappers/cc" "$ISO_MACOS_CC"
iso_macos_compiler_wrapper "$ISO_DEP_BUILD/wrappers/cxx" "$ISO_MACOS_CXX" -stdlib=libc++
iso_ff_arch="$ISO_DEP_ARCH"
[[ "$iso_ff_arch" != arm64 ]] || iso_ff_arch=aarch64
cd "$ISO_DEP_BUILD/ffglitch"
iso_run_logged "$ISO_SOURCE_DIR/third_party/ffglitch/configure" \
    --prefix="$ISO_DEP_BUILD/ffglitch/install" \
    --disable-programs --disable-doc --disable-network --disable-autodetect \
    --disable-everything --disable-avdevice --disable-avfilter --disable-avformat \
    --disable-postproc --disable-swresample --disable-swscale --disable-shared --enable-static \
    --enable-pic --disable-debug --disable-gpl --disable-version3 --disable-nonfree \
    --enable-avcodec --enable-avutil --enable-encoder=mpeg4,mpeg2video --enable-decoder=mpeg4,mpeg2video \
    --enable-parser=mpeg4video,mpegvideo --enable-zlib --pkg-config=false \
    --target-os=darwin --arch="$iso_ff_arch" --enable-cross-compile \
    --cc="$ISO_DEP_BUILD/wrappers/cc" --cxx="$ISO_DEP_BUILD/wrappers/cxx" \
    --ar="$ISO_MACOS_AR" --ranlib="$ISO_MACOS_RANLIB" --nm="$ISO_MACOS_NM" --strip="$ISO_MACOS_STRIP" \
    --sysroot="$ISO_MACOS_SDK" \
    --extra-cflags="-I$ISO_DEP_BUILD/zlib/install/include" \
    --extra-ldflags="-L$ISO_DEP_BUILD/zlib/install/lib"
iso_run_logged make -j"${ISO_BUILD_JOBS:-4}"
test -s libavcodec/libavcodec.a
test -s libavutil/libavutil.a
printf 'Built Mac %s dependencies: %s\n' "$ISO_DEP_ARCH" "$ISO_DEP_BUILD" | tee -a "$ISO_BUILD_LOG"
