#!/usr/bin/env bash
# Build the pinned, locally patched FFglitch codec subset. No network download.
set -euo pipefail
iso_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
iso_platform="${1:-windows}"
iso_build="${2:-$iso_root/build/ffglitch-$iso_platform}"
iso_source="$iso_root/third_party/ffglitch"
iso_zlib_build="${ISO_ZLIB_BUILD_DIR:-$iso_root/build/zlib-$iso_platform}"
case "$iso_platform" in
  native|windows) ;;
  *) printf '%s\n' 'Usage: build_ffglitch.sh [native|windows] [build-directory]'; exit 2 ;;
esac
if ! command -v nasm >/dev/null; then
  printf '%s\n' 'NASM is required for the release build and portable runtime-dispatched SIMD.' >&2
  exit 2
fi
"$iso_root/scripts/build_zlib.sh" "$iso_platform" "$iso_zlib_build"
iso_zlib_prefix="$(cd "$iso_zlib_build/install" && pwd)"
mkdir -p "$iso_build"
iso_build="$(cd "$iso_build" && pwd)"
iso_args=(
  "--prefix=$iso_build/install"
  --disable-programs --disable-doc --disable-network --disable-autodetect
  --disable-everything --disable-avdevice --disable-avfilter --disable-avformat
  --disable-postproc --disable-swresample --disable-swscale --disable-shared --enable-static
  --enable-pic --disable-debug --disable-gpl --disable-version3 --disable-nonfree
  --enable-avcodec --enable-avutil
  --enable-encoder=mpeg4,mpeg2video --enable-decoder=mpeg4,mpeg2video
  --enable-parser=mpeg4video,mpegvideo --enable-zlib --pkg-config=false
  "--extra-cflags=-I$iso_zlib_prefix/include"
  "--extra-ldflags=-L$iso_zlib_prefix/lib"
)
if [[ "$iso_platform" == windows ]]; then
  iso_cc="${ISO_MINGW_CC:-}"
  iso_cxx="${ISO_MINGW_CXX:-}"
  iso_prefix="${ISO_MINGW_PREFIX-x86_64-w64-mingw32-}"
  if [[ -z "$iso_cc" ]]; then
    if command -v x86_64-w64-mingw32-gcc-posix >/dev/null; then
      iso_cc=x86_64-w64-mingw32-gcc-posix
    elif command -v x86_64-w64-mingw32-gcc >/dev/null; then
      iso_cc=x86_64-w64-mingw32-gcc
    elif [[ "$(uname -s)" == MINGW* || "$(uname -s)" == MSYS* ]]; then
      iso_cc=gcc; iso_prefix="${ISO_MINGW_PREFIX-}"
    else
      printf '%s\n' 'MinGW compiler unavailable. Set ISO_MINGW_CC and ISO_MINGW_CXX.' >&2; exit 2
    fi
  fi
  if [[ -z "$iso_cxx" ]]; then
    iso_cxx="${iso_cc/gcc/g++}"
  fi
  command -v "$iso_cc" >/dev/null
  command -v "$iso_cxx" >/dev/null
  if ! "$iso_cxx" -v 2>&1 | grep -q 'Thread model: posix'; then
    printf '%s\n' 'A MinGW-w64 POSIX thread model compiler is required.' >&2; exit 2
  fi
  iso_args+=(--target-os=mingw32 --arch=x86_64 --enable-cross-compile
    "--cross-prefix=$iso_prefix" "--cc=$iso_cc" "--cxx=$iso_cxx")
fi
cd "$iso_build"
printf '%q ' "$iso_source/configure" "${iso_args[@]}" > configure-command.txt
printf '\n' >> configure-command.txt
"$iso_source/configure" "${iso_args[@]}" > configure.log 2>&1
make -j"${ISO_BUILD_JOBS:-4}" > build.log 2>&1
for iso_component in avcodec avutil; do
  test -s "lib$iso_component/lib$iso_component.a"
done
printf 'Built %s codec libraries in %s\n' "$iso_platform" "$iso_build"
