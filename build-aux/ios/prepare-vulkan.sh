#!/usr/bin/env bash
# Copyright (c) 2026 The GTK Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# Prepare MoltenVK and the Vulkan development files for the iOS cross build.
#
# iOS has no native Vulkan driver; MoltenVK implements Vulkan on top of Metal.
# The stock iOS release of MoltenVK is built for devices and aborts on the iOS
# simulator Metal driver, which rejects a number of pixel formats (see
# https://github.com/KhronosGroup/MoltenVK/issues/2353).  The script therefore
# builds MoltenVK from source with MVK_OS_SIMULATOR=1 by default, which keeps
# the library usable on the simulator while still emitting the arm64 slice the
# cross build links against.  Set MOLTENVK_SIMULATOR=0 to use the prebuilt
# release instead.
#
# The Vulkan headers, MoltenVK's static library and a vulkan.pc file are
# installed into the cross prefix.  The Clang iOS runtime archive needed by
# MoltenVK's availability checks is copied alongside the library.
#
# Usage:
#   build-aux/ios/prepare-vulkan.sh <prefix> <build-dir>
#
# Environment:
#   MOLTENVK_VERSION    MoltenVK release to use (default: 1.4.2)
#   MOLTENVK_SIMULATOR  build the simulator-compatible library (default: 1)
#   MOLTENVK_REBUILD    set to 1 to force rebuilding the static library
#   MOLTENVK_TARBALL    prebuilt tarball to use instead of downloading
#   GTK_IOS_GH_MIRROR   GitHub mirror (default: gh-proxy.com)
#   IOS_SDK / IOS_CC / IOS_CXX / IOS_AR / IOS_TARGET
#   IOS_MIN_VERSION     deployment target (default: 17.0)

set -euo pipefail

PREFIX="${1:?prefix argument required}"
BUILD_DIR="${2:?build directory required}"
AUX_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PATCH_FILE="$AUX_DIR/moltenvk-simulator.patch"

if ! command -v glslc >/dev/null 2>&1; then
  printf 'ERROR: glslc is required to build the Vulkan shaders (install the shaderc / glslc package)\n' >&2
  exit 1
fi

MOLTENVK_VERSION="${MOLTENVK_VERSION:-1.4.2}"
MOLTENVK_SIMULATOR="${MOLTENVK_SIMULATOR:-1}"
MOLTENVK_REBUILD="${MOLTENVK_REBUILD:-0}"
GH_MIRROR="${GTK_IOS_GH_MIRROR:-https://gh-proxy.com/https://github.com}"
IOS_MIN_VERSION="${IOS_MIN_VERSION:-17.0}"

IOS_CC="${IOS_CC:-clang}"
IOS_CXX="${IOS_CXX:-${IOS_CC}++}"
IOS_AR="${IOS_AR:-ar}"
IOS_SDK="${IOS_SDK:-}"
IOS_TARGET="${IOS_TARGET:-arm64-apple-ios$IOS_MIN_VERSION}"

log () { printf '==> %s\n' "$*"; }
die () { printf 'ERROR: %s\n' "$*" >&2; exit 1; }

if [ -z "$IOS_SDK" ]; then
  IOS_SDK="$(find "$HOME/.swiftpm/swift-sdks" -maxdepth 7 \
               -type d -name 'iPhoneOS.sdk' -print -quit 2>/dev/null || true)"
fi

moltenvk_dir="$BUILD_DIR/moltenvk"
downloads_dir="$moltenvk_dir/downloads"
src_dir="$moltenvk_dir/src"
deps_dir="$moltenvk_dir/deps"
build_dir="$moltenvk_dir/build-simulator"
lib_out="$moltenvk_dir/libMoltenVK-simulator.a"
mkdir -p "$moltenvk_dir" "$downloads_dir" "$PREFIX/include" "$PREFIX/lib" \
  "$PREFIX/lib/pkgconfig"

fetch_tarball () {
  local name="$1" repo="$2" ref="$3" dest="$4"

  [ -s "$dest" ] && return
  log "Downloading $name"
  if ! curl -fL --retry 3 --retry-delay 2 -o "$dest" \
      "$GH_MIRROR/$repo/archive/$ref.tar.gz"; then
    rm -f "$dest"
    curl -fL --retry 3 --retry-delay 2 -o "$dest" \
      "https://github.com/$repo/archive/$ref.tar.gz"
  fi
}

extract_tarball () {
  local tarball="$1" dest="$2"

  [ -f "$dest/.extracted" ] && return
  rm -rf "$dest"
  mkdir -p "$dest"
  tar -xzf "$tarball" --strip-components=1 -C "$dest"
  touch "$dest/.extracted"
}

fetch_source () {
  local dest="$1" tarball="$2"

  [ -f "$dest/.extracted" ] && return
  fetch_tarball "MoltenVK $MOLTENVK_VERSION sources" "KhronosGroup/MoltenVK" \
    "refs/tags/v$MOLTENVK_VERSION" "$tarball"
  extract_tarball "$tarball" "$dest"
}

fetch_dependency () {
  local name="$1" repo="$2" dest="$3" rev

  [ -f "$dest/.extracted" ] && return
  rev="$(tr -d '[:space:]' < "$src_dir/ExternalRevisions/${name}_repo_revision")"
  [ -n "$rev" ] || die "Missing revision for $name"
  fetch_tarball "$name" "$repo" "$rev" "$dest.tar.gz"
  extract_tarball "$dest.tar.gz" "$dest"
}

apply_simulator_patch () {
  local src="$1"
  local target="$src/MoltenVK/MoltenVK/GPUObjects/MVKDevice.mm"

  if grep -q "The simulator Metal device does not advertise any GPU family" \
      "$target" 2>/dev/null; then
    return
  fi
  log "Applying the MoltenVK simulator patch"
  patch -p1 --forward --batch -d "$src" < "$PATCH_FILE" ||
    die "Unable to apply $PATCH_FILE"
}

install_headers () {
  local vk_include="$1" mvk_api="$2"

  [ -f "$vk_include/vulkan/vulkan.h" ] ||
    die "Vulkan headers missing from $vk_include"
  [ -f "$mvk_api/mvk_vulkan.h" ] ||
    die "MoltenVK headers missing from $mvk_api"
  rm -rf "$PREFIX/include/vulkan" "$PREFIX/include/vk_video" \
    "$PREFIX/include/MoltenVK"
  cp -a "$vk_include/vulkan" "$vk_include/vk_video" "$PREFIX/include/"
  mkdir -p "$PREFIX/include/MoltenVK"
  cp -aL "$mvk_api/." "$PREFIX/include/MoltenVK/"
}

install_clang_rt () {
  local clang_rt="" candidate

  for candidate in "$(dirname "$IOS_CC")"/../lib/clang/*/lib/darwin/libclang_rt.ios.a \
                   "$HOME"/.swiftpm/swift-sdks/darwin.artifactbundle/Developer/Toolchains/XcodeDefault.xctoolchain/usr/lib/clang/*/lib/darwin/libclang_rt.ios.a \
                   "$HOME"/.local/share/x86sim-dev/swift/usr/lib/clang/*/lib/darwin/libclang_rt.ios.a; do
    if [ -f "$candidate" ]; then
      clang_rt="$candidate"
      break
    fi
  done
  if [ -z "$clang_rt" ]; then
    clang_rt="$(find "$HOME/.swiftpm" "$HOME/.local/share/x86sim-dev" \
                  -path '*/lib/darwin/libclang_rt.ios.a' -print -quit 2>/dev/null || true)"
  fi
  [ -n "$clang_rt" ] && [ -f "$clang_rt" ] ||
    die "libclang_rt.ios.a not found in the Swift toolchain"
  cp -f "$clang_rt" "$PREFIX/lib/libclang_rt.ios.a"
}

write_pkgconfig () {
  cat > "$PREFIX/lib/pkgconfig/vulkan.pc" <<EOF
prefix=$PREFIX
libdir=\${prefix}/lib
includedir=\${prefix}/include

Name: vulkan
Description: MoltenVK Vulkan implementation for iOS
Version: $MOLTENVK_VERSION
Libs: -L\${libdir} -Wl,-force_load,\${libdir}/libMoltenVK.a -lclang_rt.ios -lc++ -framework Metal -framework Foundation -framework QuartzCore -framework IOSurface -framework CoreGraphics -framework CoreFoundation -framework IOKit
Cflags: -I\${includedir}
EOF
}

prepare_prebuilt () {
  local tarball="${MOLTENVK_TARBALL:-$moltenvk_dir/MoltenVK-ios.tar}"
  local unpacked="$moltenvk_dir/extracted"
  local include_src lib_src

  if [ ! -s "$tarball" ]; then
    log "Downloading MoltenVK $MOLTENVK_VERSION (prebuilt)"
    if ! curl -fL --retry 3 --retry-delay 2 -o "$tarball" \
        "$GH_MIRROR/KhronosGroup/MoltenVK/releases/download/v${MOLTENVK_VERSION}/MoltenVK-ios.tar"; then
      rm -f "$tarball"
      curl -fL --retry 3 --retry-delay 2 -o "$tarball" \
        "https://github.com/KhronosGroup/MoltenVK/releases/download/v${MOLTENVK_VERSION}/MoltenVK-ios.tar"
    fi
  fi
  [ -s "$tarball" ] || die "MoltenVK tarball not found: $tarball"

  if [ ! -d "$unpacked/MoltenVK/MoltenVK/include" ]; then
    rm -rf "$unpacked"
    mkdir -p "$unpacked"
    tar -xf "$tarball" -C "$unpacked"
  fi

  include_src="$unpacked/MoltenVK/MoltenVK/include"
  lib_src="$(find "$unpacked/MoltenVK/MoltenVK/static" \
               -path '*/ios-arm64/libMoltenVK.a' -print -quit 2>/dev/null || true)"
  if [ -z "$lib_src" ] || [ ! -f "$lib_src" ]; then
    lib_src="$(find "$unpacked/MoltenVK/MoltenVK/static" \
                 -name 'libMoltenVK.a' -print -quit 2>/dev/null || true)"
  fi
  [ -n "$lib_src" ] && [ -f "$lib_src" ] ||
    die "libMoltenVK.a missing from MoltenVK package"

  install_headers "$include_src" "$include_src/MoltenVK"
  cp -f "$lib_src" "$PREFIX/lib/libMoltenVK.a"
}

build_moltenvk_from_source () {
  local src="$src_dir" deps="$deps_dir"
  local obj_dir="$build_dir/obj"
  local stamp script_hash jobs

  [ -n "$IOS_SDK" ] && [ -d "$IOS_SDK" ] ||
    die "IOS_SDK is not set or does not exist"
  [ -f "$PATCH_FILE" ] || die "MoltenVK simulator patch not found: $PATCH_FILE"

  fetch_source "$src" "$downloads_dir/MoltenVK-$MOLTENVK_VERSION.tar.gz"
  apply_simulator_patch "$src"
  fetch_dependency "Vulkan-Headers" "KhronosGroup/Vulkan-Headers" \
    "$deps/Vulkan-Headers"
  fetch_dependency "SPIRV-Headers" "KhronosGroup/SPIRV-Headers" \
    "$deps/SPIRV-Headers"
  fetch_dependency "SPIRV-Cross" "KhronosGroup/SPIRV-Cross" \
    "$deps/SPIRV-Cross"
  fetch_dependency "cereal" "USCiLab/cereal" "$deps/cereal"

  script_hash="$(cat "${BASH_SOURCE[0]}" "$PATCH_FILE" | sha256sum | cut -d' ' -f1)"
  stamp="$MOLTENVK_VERSION $MOLTENVK_SIMULATOR $script_hash"

  if [ "$MOLTENVK_REBUILD" != 1 ] && [ -f "$lib_out" ] &&
     [ -f "$build_dir/stamp" ] && [ "$(cat "$build_dir/stamp")" = "$stamp" ]; then
    log "Reusing simulator MoltenVK build in $build_dir"
  else
    log "Building MoltenVK $MOLTENVK_VERSION for the iOS simulator"
    rm -rf "$build_dir"
    mkdir -p "$obj_dir"

    cat > "$obj_dir/mvkGitRevDerived.h" <<EOF
// Auto-generated by MoltenVK
static const char* mvkRevString = "v$MOLTENVK_VERSION";
EOF

    cat > "$build_dir/compile-one.sh" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
f="$1"
obj="$MVK_OBJ_DIR/$(printf '%s' "$f" | tr '/' '_').o"
flags=(
  -target "$MVK_TARGET" -isysroot "$MVK_SDK"
  -miphoneos-version-min="$MVK_MIN_VERSION"
  -O2 -fblocks
  -Wno-deprecated-declarations -Wno-unguarded-availability-new
  -Wno-vla-cxx-extension
  -DMVK_OS_SIMULATOR=1
  -DMVK_FRAMEWORK_VERSION="$MVK_VERSION"
  -DMVK_CONFIG_LOG_LEVEL=3
  -DMVK_USE_METAL_PRIVATE_API=0
  -DMVK_USE_CEREAL=1
  -DMVK_EXCLUDE_SPIRV_TOOLS=1
  -DSPIRV_CROSS_NAMESPACE_OVERRIDE=MVK_spirv_cross
  -I"$MVK_SRC"
  -I"$MVK_SRC/Common"
  -I"$MVK_SRC/MoltenVK/include"
  -I"$MVK_SRC/MoltenVKShaderConverter"
  -I"$MVK_SRC/MoltenVK/MoltenVK/API"
  -I"$MVK_SRC/MoltenVK/MoltenVK/Commands"
  -I"$MVK_SRC/MoltenVK/MoltenVK/GPUObjects"
  -I"$MVK_SRC/MoltenVK/MoltenVK/Layers"
  -I"$MVK_SRC/MoltenVK/MoltenVK/OS"
  -I"$MVK_SRC/MoltenVK/MoltenVK/Utility"
  -I"$MVK_SRC/MoltenVK/MoltenVK/Vulkan"
  -I"$MVK_OBJ_DIR"
  -I"$MVK_DEPS/Vulkan-Headers/include"
  -I"$MVK_DEPS/SPIRV-Headers/include"
  -I"$MVK_DEPS/SPIRV-Cross"
  -I"$MVK_DEPS/cereal/include"
)
case "$f" in
  *.cpp|*.mm) "$MVK_CXX" -std=c++17 "${flags[@]}" -c "$f" -o "$obj" ;;
  *) "$MVK_CC" "${flags[@]}" -c "$f" -o "$obj" ;;
esac
EOF
    chmod +x "$build_dir/compile-one.sh"

    {
      find "$src/MoltenVK/MoltenVK" "$src/Common" \
        "$src/MoltenVKShaderConverter/MoltenVKShaderConverter" \
        -type f \( -name '*.c' -o -name '*.cpp' -o -name '*.m' -o -name '*.mm' \) \
        | sort
      for file in spirv_cross.cpp spirv_cfg.cpp spirv_cross_parsed_ir.cpp \
                  spirv_parser.cpp spirv_glsl.cpp spirv_msl.cpp spirv_reflect.cpp; do
        printf '%s\n' "$deps/SPIRV-Cross/$file"
      done
    } > "$build_dir/sources.txt"

    export MVK_SRC="$src" MVK_DEPS="$deps"
    export MVK_OBJ_DIR="$obj_dir" MVK_VERSION="$MOLTENVK_VERSION"
    export MVK_TARGET="$IOS_TARGET" MVK_SDK="$IOS_SDK"
    export MVK_MIN_VERSION="$IOS_MIN_VERSION"
    export MVK_CC="$IOS_CC" MVK_CXX="$IOS_CXX"
    jobs="$(nproc 2>/dev/null || printf 4)"
    xargs -P "$jobs" -n 1 "$build_dir/compile-one.sh" \
      < "$build_dir/sources.txt"
    "$IOS_AR" rcs "$lib_out" "$obj_dir"/*.o
    printf '%s\n' "$stamp" > "$build_dir/stamp"
  fi

  install_headers "$deps/Vulkan-Headers/include" \
    "$src/MoltenVK/MoltenVK/API"
  cp -f "$lib_out" "$PREFIX/lib/libMoltenVK.a"
}

if [ "$MOLTENVK_SIMULATOR" = 1 ]; then
  build_moltenvk_from_source
else
  prepare_prebuilt
fi

install_clang_rt
write_pkgconfig
log "MoltenVK $MOLTENVK_VERSION installed in $PREFIX"
