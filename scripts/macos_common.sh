#!/usr/bin/env bash
# Sourced by the Mac build scripts. No downloading or global configuration.

iso_macos_setup() {
    export ISO_MACOS_ARCH="$1"
    case "$ISO_MACOS_ARCH" in arm64|x86_64) ;; *) printf '%s\n' 'Expected arm64 or x86_64.' >&2; return 2 ;; esac
    export ISO_MACOS_DEPLOYMENT_TARGET="${ISO_MACOS_DEPLOYMENT_TARGET:-11.0}"
    if [[ "$(uname -s)" == Darwin && -z "${ISO_LLVM_BIN:-}" ]]; then
        export ISO_MACOS_SDK="${ISO_MACOS_SDK:-$(xcrun --sdk macosx --show-sdk-path)}"
        ISO_MACOS_CC=$(xcrun --find clang)
        ISO_MACOS_CXX=$(xcrun --find clang++)
        ISO_MACOS_AR=$(xcrun --find ar)
        ISO_MACOS_RANLIB=$(xcrun --find ranlib)
        ISO_MACOS_NM=$(xcrun --find nm)
        ISO_MACOS_STRIP=$(xcrun --find strip)
        ISO_MACOS_LIPO=$(xcrun --find lipo)
        ISO_MACOS_LINK_FLAGS=()
        ISO_MACOS_CMAKE_ARGS=(-DCMAKE_C_COMPILER="$ISO_MACOS_CC" -DCMAKE_CXX_COMPILER="$ISO_MACOS_CXX"
            -DCMAKE_OBJCXX_COMPILER="$ISO_MACOS_CXX")
    else
        : "${ISO_LLVM_BIN:?Set ISO_LLVM_BIN to the directory containing clang and ld64.lld.}"
        : "${ISO_MACOS_SDK:?Set ISO_MACOS_SDK to an authorized, genuine macOS SDK.}"
        export ISO_LLVM_BIN ISO_MACOS_SDK
        ISO_MACOS_CC="$ISO_LLVM_BIN/clang"
        ISO_MACOS_CXX="$ISO_LLVM_BIN/clang++"
        ISO_MACOS_AR="$ISO_LLVM_BIN/llvm-ar"
        ISO_MACOS_RANLIB="$ISO_LLVM_BIN/llvm-ranlib"
        ISO_MACOS_NM="$ISO_LLVM_BIN/llvm-nm"
        ISO_MACOS_STRIP="$ISO_LLVM_BIN/llvm-strip"
        ISO_MACOS_LIPO="$ISO_LLVM_BIN/llvm-lipo"
        ISO_MACOS_LINK_FLAGS=(-fuse-ld=lld -mlinker-version=609)
        ISO_MACOS_CMAKE_ARGS=(-DCMAKE_TOOLCHAIN_FILE="$ISO_SOURCE_DIR/cmake/macos/llvm-cross.cmake")
    fi
    test -f "$ISO_MACOS_SDK/SDKSettings.plist"
    for iso_tool in "$ISO_MACOS_CC" "$ISO_MACOS_CXX" "$ISO_MACOS_AR" "$ISO_MACOS_RANLIB" "$ISO_MACOS_NM" "$ISO_MACOS_STRIP" "$ISO_MACOS_LIPO"; do
        test -x "$iso_tool" || { printf 'Missing executable: %s\n' "$iso_tool" >&2; return 2; }
    done
    ISO_MACOS_TARGET_FLAGS=("--target=$ISO_MACOS_ARCH-apple-macos$ISO_MACOS_DEPLOYMENT_TARGET" -isysroot "$ISO_MACOS_SDK")
    ISO_MACOS_CMAKE_ARGS+=(
        -DCMAKE_OSX_ARCHITECTURES="$ISO_MACOS_ARCH"
        -DCMAKE_OSX_SYSROOT="$ISO_MACOS_SDK"
        -DCMAKE_OSX_DEPLOYMENT_TARGET="$ISO_MACOS_DEPLOYMENT_TARGET")
}

iso_macos_compiler_wrapper() {
    local iso_wrapper_path="$1" iso_compiler="$2"
    shift 2
    {
        printf '#!/usr/bin/env bash\nexec '
        printf '%q ' "$iso_compiler" "${ISO_MACOS_TARGET_FLAGS[@]}" "$@"
        # Stock macOS Bash 3.2 treats an empty array as unbound under nounset.
        # Only LLVM cross-builds need extra linker arguments.
        if [[ -n "${ISO_MACOS_LINK_FLAGS[0]-}" ]]; then
            printf '%q ' "${ISO_MACOS_LINK_FLAGS[@]}"
        fi
        printf '"$@"\n'
    } > "$iso_wrapper_path"
    chmod 755 "$iso_wrapper_path"
}
