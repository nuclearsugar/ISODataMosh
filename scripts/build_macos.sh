#!/usr/bin/env bash
# Native Apple tools or a real LLVM/macOS SDK cross-toolchain. No downloads.
set -euo pipefail
ISO_SOURCE_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
ISO_MAC_BUILD=${1:-"$ISO_SOURCE_DIR/build/macos"}
mkdir -p "$ISO_MAC_BUILD"
ISO_MAC_BUILD=$(cd -- "$ISO_MAC_BUILD" && pwd -P)
ISO_BUILD_LOG="$ISO_MAC_BUILD/build-script.log"
printf 'ISO DataMosh macOS universal build\n' > "$ISO_BUILD_LOG"
source "$ISO_SOURCE_DIR/scripts/build_common.sh"
source "$ISO_SOURCE_DIR/scripts/macos_common.sh"
iso_run_logged cmake --version
iso_run_logged ninja --version
for iso_arch in arm64 x86_64; do
    iso_macos_setup "$iso_arch"
    iso_run_logged "$ISO_SOURCE_DIR/scripts/build_ffglitch_macos.sh" "$iso_arch" "$ISO_MAC_BUILD/deps-$iso_arch"
    iso_run_logged cmake -S "$ISO_SOURCE_DIR" -B "$ISO_MAC_BUILD/plugin-$iso_arch" -G Ninja \
        "${ISO_MACOS_CMAKE_ARGS[@]}" -DCMAKE_BUILD_TYPE=Release \
        -DISO_SPLIT_METAL_REGISTRY="${ISO_SPLIT_METAL_REGISTRY:-OFF}" \
        -DFFGLITCH_BUILD_DIR="$ISO_MAC_BUILD/deps-$iso_arch/ffglitch" \
        -DISO_ZLIB_ROOT="$ISO_MAC_BUILD/deps-$iso_arch/zlib/install"
    iso_run_logged cmake --build "$ISO_MAC_BUILD/plugin-$iso_arch" --parallel "${ISO_BUILD_JOBS:-4}" --verbose
done
ISO_ARM_BUNDLE="$ISO_MAC_BUILD/plugin-arm64/ISODataMosh.bundle"
ISO_INTEL_BUNDLE="$ISO_MAC_BUILD/plugin-x86_64/ISODataMosh.bundle"
iso_run_logged cmp "$ISO_ARM_BUNDLE/Contents/Info.plist" "$ISO_INTEL_BUNDLE/Contents/Info.plist"
ISO_FINAL_BUNDLE="$ISO_MAC_BUILD/universal/ISODataMosh.bundle"
mkdir -p "$ISO_FINAL_BUNDLE/Contents/MacOS"
iso_run_logged cmake -E copy "$ISO_ARM_BUNDLE/Contents/Info.plist" "$ISO_FINAL_BUNDLE/Contents/Info.plist"
iso_run_logged "$ISO_MACOS_LIPO" -create \
    "$ISO_ARM_BUNDLE/Contents/MacOS/ISODataMosh" "$ISO_INTEL_BUNDLE/Contents/MacOS/ISODataMosh" \
    -output "$ISO_FINAL_BUNDLE/Contents/MacOS/ISODataMosh"
chmod 755 "$ISO_FINAL_BUNDLE/Contents/MacOS/ISODataMosh"
iso_run_logged "$ISO_MACOS_LIPO" -archs "$ISO_FINAL_BUNDLE/Contents/MacOS/ISODataMosh"
# Sign only after both slices and final plist have been assembled. Native Apple
# codesign is preferred; a pinned rcodesign can provide a cross-build ad-hoc seal.
if [[ "$(uname -s)" == Darwin ]] && command -v codesign >/dev/null; then
    iso_run_logged codesign --force --sign - --timestamp=none "$ISO_FINAL_BUNDLE"
    iso_run_logged codesign --verify --strict --verbose=2 "$ISO_FINAL_BUNDLE"
elif [[ -n "${ISO_RCODESIGN:-}" ]]; then
    iso_run_logged "$ISO_RCODESIGN" --config-file /dev/null sign --timestamp-url none "$ISO_FINAL_BUNDLE"
else
    printf '%s\n' 'Universal bundle assembled. Final bundle signing was NOT RUN.' | tee -a "$ISO_BUILD_LOG"
fi
printf 'Built: %s\nTest the bundle in Resolume before distribution.\n' "$ISO_FINAL_BUNDLE" | tee -a "$ISO_BUILD_LOG"
