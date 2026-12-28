#!/usr/bin/env bash
# Copyright (c) 2026 The GTK Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# Cross-compile GTK4's runtime dependencies for iOS using a Meson cross file.
# Each tarball is built with Meson, Autotools or CMake depending on what the
# upstream release provides. Download mirrors can be overridden with
# GTK_IOS_DEPS_MIRROR / GTK_IOS_GH_MIRROR.

set -euo pipefail

CROSS_FILE="$1"
PREFIX="$2"
WORK_DIR="${3:-$(pwd)/_ios_build/deps}"

: "${IOS_SDK:?IOS_SDK is required}"
: "${IOS_CC:?IOS_CC is required}"

GNOME_MIRROR="${GTK_IOS_DEPS_MIRROR:-https://download.gnome.org/sources}"
GH_MIRROR="${GTK_IOS_GH_MIRROR:-https://gh-proxy.com/https://github.com}"
IOS_MIN_VERSION="${IOS_MIN_VERSION:-17.0}"
IOS_TARGET="${IOS_TARGET:-arm64-apple-ios$IOS_MIN_VERSION}"
IOS_CFLAGS="-isysroot $IOS_SDK -target $IOS_TARGET -miphoneos-version-min=$IOS_MIN_VERSION"
IOS_LDFLAGS="$IOS_CFLAGS -Wl,-rpath,@executable_path/Frameworks"
IOS_HOST="${IOS_AUTOTOOLS_HOST:-aarch64-apple-darwin}"

mkdir -p "$WORK_DIR" "$PREFIX"
export PKG_CONFIG_LIBDIR="$PREFIX/lib/pkgconfig:$PREFIX/share/pkgconfig"
export PKG_CONFIG_PATH="$PKG_CONFIG_LIBDIR"

fetch_tarball () {
  local url="$1" file="$2"
  if [ ! -f "$WORK_DIR/$file" ] || ! tar -tf "$WORK_DIR/$file" >/dev/null 2>&1; then
    echo "Downloading $url"
    curl -fL --retry 3 --retry-delay 2 -o "$WORK_DIR/$file" "$url"
    tar -tf "$WORK_DIR/$file" >/dev/null
  fi
}

# build_tarball NAME VERSION URL PC_NAME [EXT] [SRC_DIR]
build_tarball () {
  local name="$1" version="$2" url="$3" pc="$4" ext="${5:-tar.xz}"
  local src="$WORK_DIR/${6:-$name-$version}"
  local build="$WORK_DIR/build-$name"

  if [ -f "$PREFIX/lib/pkgconfig/$pc.pc" ]; then
    echo "==> $name already installed"
    return
  fi

  fetch_tarball "$url" "$name-$version.$ext"
  rm -rf "$src" "$build"
  tar -xf "$WORK_DIR/$name-$version.$ext" -C "$WORK_DIR"

  echo "==> Building $name $version for iOS"
  if [ -f "$src/meson.build" ]; then
    build_with_meson "$name" "$src" "$build"
  elif [ -f "$src/configure" ] || [ -f "$src/autogen.sh" ]; then
    build_with_autotools "$name" "$src" "$build"
  elif [ -f "$src/CMakeLists.txt" ]; then
    build_with_cmake "$name" "$src" "$build"
  else
    echo "ERROR: no supported build system in $src" >&2
    return 1
  fi

  [ -f "$PREFIX/lib/pkgconfig/$pc.pc" ] || \
    echo "WARNING: $pc.pc was not installed by $name"
}

# Meson feature options take "disabled" while boolean options take "false".
# Option declarations often span multiple lines, so parse the whole option(...)
# block rather than a single line.
meson_disable_option () {
  python3 - "$1" "$2" <<'PY'
import re
import sys

with open(sys.argv[1], encoding="utf-8") as f:
    text = f.read()
match = re.search(r"option\(\s*['\"]" + re.escape(sys.argv[2]) +
                  r"['\"](.*?)(?=\n\s*option\(|\Z)", text, re.S)
if not match:
    sys.exit(1)
body = match.group(1)
if re.search(r"type\s*:\s*'feature'", body):
    print("disabled")
elif re.search(r"type\s*:\s*'boolean'", body):
    print("false")
else:
    sys.exit(1)
PY
}

build_with_meson () {
  local name="$1" src="$2" build="$3"
  local -a extra_args=(-Ddefault_library=shared)
  local option_file opt value
  for option_file in "$src/meson.options" "$src/meson_options.txt"; do
    [ -f "$option_file" ] || continue
    # gdk-pixbuf's GIO MIME sniffing requires desktop shared-mime-info data,
    # which iOS does not use.
    for opt in tests examples docs doc introspection gio_sniffing; do
      value="$(meson_disable_option "$option_file" "$opt")" || continue
      extra_args+=("-D$opt=$value")
    done
    break
  done
  if [ "$name" = "libepoxy" ]; then
    extra_args+=(-Dglx=no -Degl=no -Dx11=false)
  fi

  meson setup "$build" "$src" \
    --cross-file "$CROSS_FILE" \
    --prefix "$PREFIX" \
    --libdir lib \
    --buildtype release \
    "${extra_args[@]}"
  meson compile -C "$build"
  meson install -C "$build" --no-rebuild
}

build_with_autotools () {
  local name="$1" src="$2" build="$3"
  if [ ! -x "$src/configure" ] && [ -x "$src/autogen.sh" ]; then
    (cd "$src" && ./autogen.sh >/dev/null)
  fi
  local -a args=(--prefix="$PREFIX" --libdir="$PREFIX/lib")

  # zlib's configure is a bespoke script: it reads CC/CFLAGS/LDFLAGS from the
  # environment and does not accept --host or VAR=VALUE arguments.
  if [ "$name" = "zlib" ]; then
    args+=(--shared)
    mkdir -p "$build"
    (
      cd "$build"
      CC="$IOS_CC" CFLAGS="$IOS_CFLAGS" LDFLAGS="$IOS_LDFLAGS" \
        "$src/configure" "${args[@]}"
      make -j"$(nproc)"
      make install
    )
    return
  fi

  args+=(
    "--host=$IOS_HOST"
    --enable-shared
    --disable-static
    "CC=$IOS_CC"
    "CXX=$IOS_CXX"
    "CFLAGS=$IOS_CFLAGS"
    "CXXFLAGS=$IOS_CFLAGS"
    "LDFLAGS=$IOS_LDFLAGS"
    # libtool probes "$LD -v" for "GNU ld"; pointing LD at the cross compiler
    # prevents it from choosing GNU link flags on Darwin targets.
    "LD=$IOS_CC"
  )

  local -a env_vars=()
  case "$name" in
    # gdk-pixbuf only uses the C API; libtiffxx's -r partial link is not
    # supported by ld64.lld's trampoline on Linux.
    libtiff) args+=(--without-x --disable-cxx) ;;
    libpng) args+=(--disable-static) ;;
    libffi)
      # LLVM's integrated assembler rejects libffi's parenthesised CFI
      # expressions; disable the CFI pseudo-op macros during cross builds.
      # GNU symbol version scripts and -soname are unsupported by ld64.lld, so
      # build libffi as a PIC static archive that glib links into its dylib.
      env_vars+=(gcc_cv_as_cfi_pseudo_op=no)
      args+=(--disable-symvers --disable-shared --enable-static)
      ;;
  esac

  mkdir -p "$build"
  (
    cd "$build"
    env "${env_vars[@]}" "$src/configure" "${args[@]}"
    make -j"$(nproc)"
    make install
  )
}

build_with_cmake () {
  local name="$1" src="$2" build="$3"
  local toolchain="$WORK_DIR/cmake-$name-ios.txt"

  cat > "$toolchain" <<EOF
set(CMAKE_SYSTEM_NAME iOS)
set(CMAKE_SYSTEM_PROCESSOR arm64)
set(CMAKE_OSX_SYSROOT "$IOS_SDK")
set(CMAKE_OSX_ARCHITECTURES arm64)
set(CMAKE_C_COMPILER "$IOS_CC")
set(CMAKE_C_FLAGS "$IOS_CFLAGS" CACHE STRING "" FORCE)
set(CMAKE_EXE_LINKER_FLAGS "$IOS_LDFLAGS" CACHE STRING "" FORCE)
set(CMAKE_SHARED_LINKER_FLAGS "$IOS_LDFLAGS" CACHE STRING "" FORCE)
set(CMAKE_INSTALL_PREFIX "$PREFIX" CACHE PATH "" FORCE)
set(CMAKE_INSTALL_LIBDIR lib CACHE STRING "" FORCE)
set(BUILD_SHARED_LIBS ON CACHE BOOL "" FORCE)
EOF

  cmake -S "$src" -B "$build" \
    -DCMAKE_TOOLCHAIN_FILE="$toolchain" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$PREFIX" \
    -DENABLE_STATIC=OFF \
    -DENABLE_SHARED=ON
  cmake --build "$build" -j"$(nproc)"
  cmake --install "$build"
}

# zlib (needed by libpng and glib)
build_tarball zlib 1.3.1 \
  "$GH_MIRROR/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.xz" zlib

# libffi (needed by glib)
build_tarball libffi 3.4.8 \
  "$GH_MIRROR/libffi/libffi/archive/refs/tags/v3.4.8.tar.gz" libffi tar.gz

# glib
GLIB_VERSION="${GLIB_VERSION:-2.90.0}"
GLIB_MINOR="$(echo "$GLIB_VERSION" | cut -d. -f1,2)"
build_tarball glib "$GLIB_VERSION" \
  "$GNOME_MIRROR/glib/$GLIB_MINOR/glib-$GLIB_VERSION.tar.xz" glib-2.0

# freetype + fontconfig
build_tarball freetype 2.13.3 \
  "https://download.savannah.gnu.org/releases/freetype/freetype-2.13.3.tar.xz" freetype2
build_tarball fontconfig 2.17.1 \
  "https://gitlab.freedesktop.org/fontconfig/fontconfig/-/archive/2.17.1/fontconfig-2.17.1.tar.gz" fontconfig tar.gz

# image loaders
build_tarball libpng 1.6.47 \
  "https://downloads.sourceforge.net/project/libpng/libpng16/1.6.47/libpng-1.6.47.tar.xz" libpng
build_tarball libjpeg-turbo 3.1.0 \
  "$GH_MIRROR/libjpeg-turbo/libjpeg-turbo/releases/download/3.1.0/libjpeg-turbo-3.1.0.tar.gz" libjpeg tar.gz
build_tarball libtiff 4.7.0 \
  "https://download.osgeo.org/libtiff/tiff-4.7.0.tar.xz" libtiff-4 tar.xz tiff-4.7.0

# cairo stack
build_tarball pixman 0.44.2 \
  "https://cairographics.org/releases/pixman-0.44.2.tar.gz" pixman-1 tar.gz
build_tarball cairo 1.18.4 \
  "https://gitlab.freedesktop.org/cairo/cairo/-/archive/1.18.4/cairo-1.18.4.tar.gz" cairo tar.gz

# text stack
build_tarball fribidi 1.0.16 \
  "$GH_MIRROR/fribidi/fribidi/releases/download/v1.0.16/fribidi-1.0.16.tar.xz" fribidi
build_tarball harfbuzz 11.0.0 \
  "$GH_MIRROR/harfbuzz/harfbuzz/releases/download/11.0.0/harfbuzz-11.0.0.tar.xz" harfbuzz
build_tarball gdk-pixbuf 2.42.12 \
  "$GNOME_MIRROR/gdk-pixbuf/2.42/gdk-pixbuf-2.42.12.tar.xz" gdk-pixbuf-2.0
build_tarball graphene 1.10.8 \
  "$GNOME_MIRROR/graphene/1.10/graphene-1.10.8.tar.xz" graphene-1.0
build_tarball libepoxy 1.5.10 \
  "$GH_MIRROR/anholt/libepoxy/archive/refs/tags/1.5.10.tar.gz" epoxy tar.gz
build_tarball pango 1.59.0 \
  "$GNOME_MIRROR/pango/1.59/pango-1.59.0.tar.xz" pango

echo "==> iOS dependencies installed in $PREFIX"
