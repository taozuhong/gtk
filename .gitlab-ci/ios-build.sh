#!/usr/bin/env bash
# Copyright (c) 2026 The GTK Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# Build a GTK4 demo iOS .ipa on Linux with xtool.
#
# The script prepares the iOS toolchain (Swift / xtool / iOS SDK via x86Sim's
# dev toolchain), cross-compiles GTK4 and its runtime dependencies with Meson,
# assembles an app bundle with all runtime resources, and packs it with xtool.
#
# Overridable environment variables:
#   GTK_IOS_BUILD_DIR      work/build directory (default: <repo>/_ios_build)
#   GTK_IOS_IPA            output IPA path
#   IOS_MIN_VERSION        deployment target (default: 17.0)
#   IOS_PREFIX             install prefix for cross-built libraries
#   IOS_SDK                path to iPhoneOS.sdk
#   IOS_CC / IOS_CXX / IOS_AR / IOS_STRIP / IOS_PKG_CONFIG
#   XTOOL_BIN              path to xtool executable
#   X86SIM_APPIMAGE        path to x86Sim AppImage (used to install the toolchain)
#   XCODE_XIP              path to Xcode.xip (needed to create the iOS SDK)
#   XCODE_XIP_URL          direct URL to Xcode.xip (downloaded automatically)
#   GITCODE_TOKEN          token for the GitCode Xcode.xip mirror
#   GTK_IOS_DEPS_MIRROR    GNOME source mirror
#   GTK_IOS_GH_MIRROR      GitHub release proxy mirror
#   GTK_IOS_FONTS_DIR      extra font directory bundled into the app
#   GTK_IOS_SKIP_DEPS      set to 1 to reuse an already built dependency prefix
#   GTK_IOS_SKIP_GTK       set to 1 to reuse an already installed GTK prefix
#   GTK_IOS_VERIFY_ONLY    set to 1 to only run bundle consistency checks
#
# Usage:
#   .gitlab-ci/ios-build.sh

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
AUX_DIR="$ROOT_DIR/build-aux/ios"

BUILD_DIR="${GTK_IOS_BUILD_DIR:-$ROOT_DIR/_ios_build}"
PREFIX="${IOS_PREFIX:-$BUILD_DIR/install}"
WORK_DIR="$BUILD_DIR/deps"
GTK_BUILD_DIR="$BUILD_DIR/gtk-build"
APP_PROJECT="$BUILD_DIR/Gtk4Demo-xtool"
IPA_OUT="${GTK_IOS_IPA:-$BUILD_DIR/Gtk4Demo.ipa}"

IOS_MIN_VERSION="${IOS_MIN_VERSION:-17.0}"
IOS_MIN_VERSION_MAJOR="${IOS_MIN_VERSION%%.*}"
PRODUCT="Gtk4Demo"
BUNDLE_ID="org.gtk.Demo4"

GH_MIRROR="${GTK_IOS_GH_MIRROR:-https://gh-proxy.com/https://github.com}"
GNOME_MIRROR="${GTK_IOS_DEPS_MIRROR:-https://download.gnome.org/sources}"
X86SIM_VERSION="${X86SIM_VERSION:-0.21.0}"
X86SIM_APPIMAGE="${X86SIM_APPIMAGE:-}"
XCODE_XIP="${XCODE_XIP:-}"
XCODE_XIP_URL="${XCODE_XIP_URL:-}"
GITCODE_TOKEN="${GITCODE_TOKEN:-}"
GITCODE_XIP_REPO="${GITCODE_XIP_REPO:-taozuhong/phototice}"
GITCODE_XIP_TAG="${GITCODE_XIP_TAG:-v2.8.2}"
GITCODE_XIP_NAME="${GITCODE_XIP_NAME:-Xcode_27.1.xip}"

log () { printf '==> %s\n' "$*"; }
die () { printf 'ERROR: %s\n' "$*" >&2; exit 1; }

# ---------------------------------------------------------------------------
# 1. Toolchain: Swift / xtool / iOS SDK (via x86Sim dev setup on Linux)
# ---------------------------------------------------------------------------

ensure_tool () {
  command -v "$1" >/dev/null 2>&1
}

xcode_xip_download_url () {
  # Limit to a single byte so curl resolves the 302 to the CDN without
  # downloading the whole 2 GB xip just to read the effective URL.
  curl -fsSL --max-time 30 -r 0-0 \
    "https://api.gitcode.com/api/v5/repos/$GITCODE_XIP_REPO/releases/$GITCODE_XIP_TAG/attach_files/$GITCODE_XIP_NAME/download?access_token=$GITCODE_TOKEN" \
    -o /dev/null -w '%{url_effective}'
}

fetch_xcode_xip () {
  local target="$1"
  local url="$XCODE_XIP_URL"
  local size_before size_after

  if [ -z "$url" ] && [ -n "$GITCODE_TOKEN" ]; then
    url="$(xcode_xip_download_url)"
  fi
  [ -n "$url" ] || die "Set XCODE_XIP, XCODE_XIP_URL or GITCODE_TOKEN to obtain $GITCODE_XIP_NAME"

  # GitCode CDN pre-signed URLs expire after ~15 minutes; refresh the URL on
  # each attempt so large downloads can resume from where they stopped.
  for _ in 1 2 3 4 5 6 7 8; do
    size_before="$(stat -c %s "$target" 2>/dev/null || printf 0)"
    if curl -fL --retry 3 --retry-delay 2 -C - -o "$target" "$url"; then
      break
    fi
    size_after="$(stat -c %s "$target" 2>/dev/null || printf 0)"
    if [ "$size_after" -le "$size_before" ]; then
      die "Unable to download Xcode.xip"
    fi
    if [ -z "$XCODE_XIP_URL" ] && [ -n "$GITCODE_TOKEN" ]; then
      url="$(xcode_xip_download_url)"
    fi
  done

  [ -s "$target" ] || die "Xcode.xip download produced an empty file"
  if [ -n "${XCODE_XIP_SHA256:-}" ]; then
    printf '%s  %s\n' "$XCODE_XIP_SHA256" "$target" | sha256sum -c -
  fi
}

setup_toolchain () {
  local x86sim_cmd="${X86SIM_CMD:-}"

  if [ -z "$x86sim_cmd" ] && [ -n "$X86SIM_APPIMAGE" ]; then
    [ -f "$X86SIM_APPIMAGE" ] || die "X86SIM_APPIMAGE not found: $X86SIM_APPIMAGE"
    chmod +x "$X86SIM_APPIMAGE"
    x86sim_cmd="$X86SIM_APPIMAGE"
  fi

  if [ -z "$x86sim_cmd" ] && ensure_tool x86sim; then
    x86sim_cmd="$(command -v x86sim)"
  fi

  if [ -z "$x86sim_cmd" ]; then
    local x86sim_dir="$BUILD_DIR/tools"
    mkdir -p "$x86sim_dir"
    X86SIM_APPIMAGE="$x86sim_dir/x86sim-${X86SIM_VERSION}-x86_64.AppImage"
    if [ ! -f "$X86SIM_APPIMAGE" ]; then
      log "Downloading x86Sim $X86SIM_VERSION (from $GH_MIRROR)"
      curl -fL --retry 3 --retry-delay 2 \
        -o "$X86SIM_APPIMAGE" \
        "$GH_MIRROR/x86sim/x86sim/releases/download/v${X86SIM_VERSION}/x86sim-${X86SIM_VERSION}-x86_64.AppImage"
    fi
    chmod +x "$X86SIM_APPIMAGE"
    x86sim_cmd="$X86SIM_APPIMAGE"
  fi

  export X86SIM_CMD="$x86sim_cmd"
  export X86SIM_DATA="${X86SIM_DATA:-$BUILD_DIR/x86sim/data}"
  export X86SIM_CACHE="${X86SIM_CACHE:-$BUILD_DIR/x86sim/cache}"

  # x86Sim dev setup installs Swift, xtool and the dev bin shims into
  # ~/.local/share/x86sim-dev/bin (or $X86SIM_DEV_HOME/bin) without root.
  local dev_home="${X86SIM_DEV_HOME:-$HOME/.local/share/x86sim-dev}"
  export PATH="$HOME/.local/bin:$PATH"
  if [ -d "$dev_home/swift/usr/bin" ]; then
    export PATH="$dev_home/swift/usr/bin:$PATH"
  fi
  if [ -d "$dev_home/bin" ]; then
    export PATH="$dev_home/bin:$PATH"
  fi
  if [ -d /usr/local/lib/pkgconfig ]; then
    export PKG_CONFIG_PATH="/usr/local/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
  fi

  if ! ensure_tool xtool; then
    log "Installing the Linux iOS toolchain via x86Sim dev setup"
    "$x86sim_cmd" dev setup swift || die "Failed to install Swift toolchain"
    [ -d "$dev_home/bin" ] && export PATH="$dev_home/bin:$PATH"

    # Swift's Linux clang links against the host libstdc++ when building
    # xtool from source; make sure a matching g++ is installed.
    local swift_clangxx
    swift_clangxx="$(dirname "$(command -v swift)")/clang++"
    if [ -x "$swift_clangxx" ] &&
       ! printf '#include <memory>\nint main(){return 0;}\n' | \
         "$swift_clangxx" -x c++ - -o "$BUILD_DIR/.cxx-probe" >/dev/null 2>&1; then
      die "Swift clang++ cannot link libstdc++; install a matching g++ (e.g. g++-14 on Ubuntu 24.04)"
    fi
    rm -f "$BUILD_DIR/.cxx-probe"

    "$x86sim_cmd" dev setup toolchain || die "Failed to install xtool"
    [ -d "$dev_home/bin" ] && export PATH="$dev_home/bin:$PATH"
  fi

  ensure_tool xtool || die "xtool is not available; run '$x86sim_cmd dev setup toolchain'"

  if [ -z "$XCODE_XIP" ] || [ ! -f "$XCODE_XIP" ]; then
    if [ -n "$XCODE_XIP_URL" ] || [ -n "$GITCODE_TOKEN" ]; then
      mkdir -p "$BUILD_DIR/tools"
      XCODE_XIP="$BUILD_DIR/tools/$GITCODE_XIP_NAME"
      if [ ! -s "$XCODE_XIP" ]; then
        log "Downloading $GITCODE_XIP_NAME from the GitCode mirror"
        fetch_xcode_xip "$XCODE_XIP"
      fi
    fi
  fi

  # x86Sim builds a SwiftPM SDK bundle from Xcode.xip in full mode; xtool
  # consumes that bundle directly, while Meson needs the resolved SDK path.
  local sdk_bundle
  sdk_bundle="$(find "$HOME/.cache/xtool" "$BUILD_DIR" -maxdepth 3 \
                  -type f -name 'darwin-iPhoneOS*.xtoolsdk' -print -quit 2>/dev/null || true)"
  if [ ! -f "$HOME/.swiftpm/swift-sdks/darwin.artifactbundle/swift-sdk.json" ] &&
     [ -n "$sdk_bundle" ]; then
    log "Installing the iOS SDK bundle into SwiftPM: $sdk_bundle"
    xtool sdk install "$sdk_bundle" || die "Failed to install the iOS SDK bundle"
  fi

  if [ -z "${IOS_SDK:-}" ]; then
    if ensure_tool xcrun; then
      IOS_SDK="$(xcrun --sdk iphoneos --show-sdk-path 2>/dev/null || true)"
    fi
    if [ -z "${IOS_SDK:-}" ] || [ ! -d "${IOS_SDK:-}" ]; then
      IOS_SDK="$(find "$HOME/.swiftpm/swift-sdks" -maxdepth 7 \
                   -type d -name 'iPhoneOS.sdk' -print -quit 2>/dev/null || true)"
    fi
    if [ -z "${IOS_SDK:-}" ] || [ ! -d "${IOS_SDK:-}" ]; then
      if [ -z "${XCODE_XIP:-}" ] || [ ! -f "$XCODE_XIP" ]; then
        die "iOS SDK not found. Set XCODE_XIP to Xcode.xip (or GITCODE_TOKEN to fetch it)"
      fi
      log "Building the full iOS SDK from $XCODE_XIP"
      "$x86sim_cmd" dev setup sdk --mode full --xip "$XCODE_XIP" \
        || die "Failed to build the iOS SDK from Xcode.xip"
      IOS_SDK="$(find "$HOME/.swiftpm/swift-sdks" -maxdepth 7 \
                   -type d -name 'iPhoneOS.sdk' -print -quit 2>/dev/null || true)"
      if [ -n "$sdk_bundle" ] &&
         [ ! -f "$HOME/.swiftpm/swift-sdks/darwin.artifactbundle/swift-sdk.json" ]; then
        xtool sdk install "$sdk_bundle"
        IOS_SDK="$(find "$HOME/.swiftpm/swift-sdks" -maxdepth 7 \
                     -type d -name 'iPhoneOS.sdk' -print -quit 2>/dev/null || true)"
      fi
    fi
  fi

  if [ -z "${IOS_SDK:-}" ] || [ ! -d "${IOS_SDK:-}" ]; then
    die "iOS SDK not found. Provide XCODE_XIP (or GITCODE_TOKEN) so x86Sim can build it"
  fi
  log "iOS SDK: $IOS_SDK"

  if [ -z "${IOS_CC:-}" ]; then
    # x86Sim's xcrun shim resolves to a clang wrapper that always injects
    # -fuse-ld=... even for -c invocations, which breaks Meson's compile-only
    # checks (-Werror=unused-command-line-argument). Use the underlying
    # toolchain clang instead and let our shim add the linker flag only when
    # actually linking.
    if [ -x "$dev_home/swift/usr/bin/clang" ]; then
      IOS_CC="$dev_home/swift/usr/bin/clang"
    elif ensure_tool xcrun; then
      IOS_CC="$(xcrun --sdk iphoneos --find clang 2>/dev/null || true)"
    fi
    [ -z "$IOS_CC" ] && IOS_CC="$(command -v clang || true)"
  fi
  IOS_CC="${IOS_CC:-clang}"
  IOS_CXX="${IOS_CXX:-${IOS_CC}++}"
  [ -x "$IOS_CXX" ] || IOS_CXX="$IOS_CC"

  if [ -z "${IOS_LD64_LLD:-}" ]; then
    # Prefer x86Sim's ld64.lld wrapper in the SDK bundle (it works around
    # -dead_strip duplicate-symbol issues), not toolset/bin/orig/ld64.lld.
    IOS_LD64_LLD="$HOME/.swiftpm/swift-sdks/darwin.artifactbundle/toolset/bin/ld64.lld"
    if [ ! -f "$IOS_LD64_LLD" ]; then
      IOS_LD64_LLD="$(find "$HOME/.swiftpm/swift-sdks" "$dev_home" -maxdepth 8 \
                        -type f -path '*/toolset/bin/ld64.lld' -print -quit 2>/dev/null || true)"
    fi
  fi
  [ -n "${IOS_LD64_LLD:-}" ] || die "ld64.lld not found; run x86Sim's full SDK setup first"
  create_compiler_wrappers
  IOS_AR="${IOS_AR:-$(command -v llvm-ar || command -v ar)}"
  IOS_STRIP="${IOS_STRIP:-$(command -v llvm-strip || command -v strip)}"
  IOS_PKG_CONFIG="${IOS_PKG_CONFIG:-$(command -v pkg-config)}"

  ensure_tool meson || die "meson is required (pip3 install meson)"
  ensure_tool ninja || die "ninja is required"
  ensure_tool msgfmt || die "msgfmt is required for bundled translations (install gettext)"

  log "xtool: $(command -v xtool)"
  log "clang: $IOS_CC (ld64.lld: $IOS_LD64_LLD)"
}

# x86Sim's clang wrapper injects -fuse-ld=... on every invocation, including
# compile-only checks where Meson enables -Werror=unused-command-line-argument.
# Use the toolchain clang directly and add the Darwin linker only for links.
write_cc_shim () {
  local out="$1" backend="$2" ld="$3" target="$4"
  cat > "$out" <<SHIM
#!/bin/bash
link=1
has_target=0
for arg in "\$@"; do
  case "\$arg" in
    -c|-E|-M|-MM|-fsyntax-only) link=0 ;;
    -target|--target|-target=*|--target=*) has_target=1 ;;
  esac
done
args=()
if [ "\$link" = 1 ]; then
  if [ -f "${PREFIX}/lib/libclang_rt.ios.a" ]; then
    args+=("-L${PREFIX}/lib" "-lclang_rt.ios")
  fi
  args+=("-fuse-ld=$ld" "-mlinker-version=1200")
fi
# libtool strips -target from its link commands; restore it so clang always
# emits Mach-O link flags instead of GNU ld flags on the Linux host.
if [ "\$has_target" = 0 ]; then
  args+=("-target" "$target")
fi
args+=("\$@")
exec "$backend" "\${args[@]}"
SHIM
  chmod +x "$out"
}

create_compiler_wrappers () {
  local wrapper_dir="$BUILD_DIR/bin"
  local target="arm64-apple-ios${IOS_MIN_VERSION}"
  mkdir -p "$wrapper_dir"
  write_cc_shim "$wrapper_dir/ios-clang" "$IOS_CC" "$IOS_LD64_LLD" "$target"
  write_cc_shim "$wrapper_dir/ios-clang++" "$IOS_CXX" "$IOS_LD64_LLD" "$target"
  IOS_CC="$wrapper_dir/ios-clang"
  IOS_CXX="$wrapper_dir/ios-clang++"
}

# ---------------------------------------------------------------------------
# 2. Cross file and project templates
# ---------------------------------------------------------------------------

configure_cross_file () {
  local cross_file="$BUILD_DIR/ios-cross.txt"
  mkdir -p "$BUILD_DIR"

  sed -e "s|@IOS_CC@|$IOS_CC|g" \
      -e "s|@IOS_CXX@|$IOS_CXX|g" \
      -e "s|@IOS_AR@|$IOS_AR|g" \
      -e "s|@IOS_STRIP@|$IOS_STRIP|g" \
      -e "s|@IOS_PKG_CONFIG@|$IOS_PKG_CONFIG|g" \
      -e "s|@IOS_SDK@|$IOS_SDK|g" \
      -e "s|@IOS_CLANG_TARGET@|arm64-apple-ios${IOS_MIN_VERSION}|g" \
      -e "s|@IOS_MIN_VERSION@|$IOS_MIN_VERSION|g" \
      -e "s|@IOS_PREFIX@|$PREFIX|g" \
      "$AUX_DIR/ios-cross.txt.in" > "$cross_file"

  CROSS_FILE="$cross_file"
  log "Meson cross file: $CROSS_FILE"
}

# ---------------------------------------------------------------------------
# 3. Cross-compile dependencies and GTK4
# ---------------------------------------------------------------------------

build_dependencies () {
  [ "${GTK_IOS_SKIP_DEPS:-0}" = "1" ] && { log "Skipping dependencies"; return; }
  export GTK_IOS_DEPS_MIRROR="$GNOME_MIRROR"
  export GTK_IOS_GH_MIRROR="$GH_MIRROR"
  export IOS_SDK IOS_CC IOS_CXX IOS_AR IOS_STRIP IOS_MIN_VERSION
  export IOS_TARGET="arm64-apple-ios$IOS_MIN_VERSION"
  bash "$AUX_DIR/build-deps.sh" "$CROSS_FILE" "$PREFIX" "$WORK_DIR"
}

prepare_vulkan () {
  log "Preparing MoltenVK and Vulkan headers for iOS"
  export GTK_IOS_GH_MIRROR="$GH_MIRROR"
  export IOS_SDK IOS_CC IOS_CXX IOS_AR IOS_MIN_VERSION
  export IOS_TARGET="arm64-apple-ios$IOS_MIN_VERSION"
  bash "$AUX_DIR/prepare-vulkan.sh" "$PREFIX" "$BUILD_DIR"
}

build_gtk () {
  [ "${GTK_IOS_SKIP_GTK:-0}" = "1" ] && { log "Skipping GTK"; return; }

  local gtk_version
  gtk_version="$(sed -n "s/^[[:space:]]*version *: *'\([0-9][0-9.]*\)'.*/\1/p" "$ROOT_DIR/meson.build" | head -1)"
  [ -z "$gtk_version" ] && gtk_version="4.0.0"

  log "Configuring GTK $gtk_version for iOS (version $IOS_MIN_VERSION)"
  local setup_args=(--prefix "$PREFIX"
    --libdir lib
    --buildtype release
    -Dios-backend=true
    -Dx11-backend=false
    -Dwayland-backend=false
    -Dmacos-backend=false
    -Dbroadway-backend=false
    -Dintrospection=disabled
    -Dman-pages=false
    -Ddocumentation=false
    -Dbuild-demos=true
    -Dbuild-testsuite=false
    -Dbuild-examples=false
    -Dbuild-tests=false
    -Ddefault_library=shared
    -Dsysprof=disabled
    -Dmedia-gstreamer=disabled
    -Dvulkan=enabled)
  if [ -d "$GTK_BUILD_DIR" ]; then
    meson setup --reconfigure "$GTK_BUILD_DIR" "$ROOT_DIR" \
      --cross-file "$CROSS_FILE" "${setup_args[@]}"
  else
    meson setup "$GTK_BUILD_DIR" "$ROOT_DIR" \
      --cross-file "$CROSS_FILE" "${setup_args[@]}"
  fi

  meson compile -C "$GTK_BUILD_DIR"
  meson install -C "$GTK_BUILD_DIR" --no-rebuild

  # GTK requires glib-compile-schemas for its own gsettings schemas if present.
  if [ -d "$PREFIX/share/glib-2.0/schemas" ] && ensure_tool glib-compile-schemas &&
     compgen -G "$PREFIX/share/glib-2.0/schemas/*.gschema.xml" >/dev/null; then
    glib-compile-schemas "$PREFIX/share/glib-2.0/schemas"
  fi
}

# ---------------------------------------------------------------------------
# 4. Assemble the app bundle and verify dependencies / resources / rpath
# ---------------------------------------------------------------------------

copy_dylibs () {
  local frameworks="$APP_PROJECT/Frameworks"
  mkdir -p "$frameworks"

  # Dereference symlinks: xtool's resource copy does not preserve symlinks,
  # and GTK installs versioned sonames (libgtk-4.1.dylib) alongside unversioned
  # links (libgtk-4.dylib) that are also needed for -lgtk-4 resolution.
  local dylib
  while IFS= read -r -d '' dylib; do
    cp -L "$dylib" "$frameworks/$(basename "$dylib")"
  done < <(find "$PREFIX/lib" -maxdepth 1 \( -type f -o -type l \) -name '*.dylib' -print0)

  # gdk-pixbuf loaders live in a subfolder to match their loaders.cache entries.
  local loaders_src="$PREFIX/lib/gdk-pixbuf-2.0/2.10.0/loaders"
  if [ -d "$loaders_src" ]; then
    local loaders_dst="$frameworks/gdk-pixbuf-2.0/2.10.0/loaders"
    mkdir -p "$loaders_dst"
    cp -a "$loaders_src"/. "$loaders_dst/"
  fi

  # Some Autotools libraries (notably libtiff) bake their absolute build-time
  # prefix into LC_ID_DYLIB; consumers then inherit that absolute path in
  # LC_LOAD_DYLIB. Rewrite them to @rpath/<basename> before xtool signs the
  # bundle, otherwise dyld aborts on launch with "Library not loaded".
  python3 "$AUX_DIR/normalize-macho.py" --fix "$frameworks"
}

rewrite_pixbuf_cache () {
  local cache_src="$PREFIX/etc/gdk-pixbuf-2.0/2.10.0/loaders.cache"
  local cache_dst="$APP_PROJECT/etc/gdk-pixbuf-2.0/2.10.0/loaders.cache"
  [ -f "$cache_src" ] || cache_src="$PREFIX/share/gdk-pixbuf-2.0/2.10.0/loaders.cache"

  if [ -f "$cache_src" ]; then
    mkdir -p "$(dirname "$cache_dst")"
    # The build-time prefix does not exist on iOS; point dyld at the bundle's
    # Frameworks directory via @executable_path.
    sed -e "s|$PREFIX/lib/|@executable_path/Frameworks/|g" \
        -e "s|$PREFIX/|@executable_path/Frameworks/|g" \
        "$cache_src" > "$cache_dst"
  fi
}

collect_resources () {
  local share_dst="$APP_PROJECT/share"
  mkdir -p "$share_dst" "$APP_PROJECT/etc/fonts" "$APP_PROJECT/fonts"

  # GSettings schemas (needed by GTK settings and the demo)
  if [ -d "$PREFIX/share/glib-2.0" ]; then
    mkdir -p "$share_dst/glib-2.0"
    cp -a "$PREFIX/share/glib-2.0/." "$share_dst/glib-2.0/"
    if ensure_tool glib-compile-schemas &&
       compgen -G "$share_dst/glib-2.0/schemas/*.gschema.xml" >/dev/null; then
      glib-compile-schemas "$share_dst/glib-2.0/schemas"
    fi
  fi

  # GTK icon themes and other shared data
  for subdir in icons gtk-4.0 gdk-pixbuf-2.0; do
    if [ -d "$PREFIX/share/$subdir" ]; then
      cp -a "$PREFIX/share/$subdir" "$share_dst/"
    fi
  done

  # Internationalization: gettext uses _gtk_get_localedir() -> share/locale
  local locale_dst="$share_dst/locale"
  mkdir -p "$locale_dst"
  while IFS= read -r -d '' mo; do
    local lang
    lang="$(basename "$(dirname "$(dirname "$mo")")")"
    mkdir -p "$locale_dst/$lang/LC_MESSAGES"
    cp -a "$mo" "$locale_dst/$lang/LC_MESSAGES/"
  done < <(find "$PREFIX/share/locale" -type f -name 'gtk40.mo' -print0 2>/dev/null || true)

  if ! find "$locale_dst" -name 'gtk40.mo' | grep -q .; then
    # Tarball builds may only leave .gmo files in the meson build directory.
    while IFS= read -r -d '' gmo; do
      local lang
      lang="$(basename "$gmo" .gmo)"
      mkdir -p "$locale_dst/$lang/LC_MESSAGES"
      cp -a "$gmo" "$locale_dst/$lang/LC_MESSAGES/gtk40.mo"
    done < <(find "$GTK_BUILD_DIR/po" -maxdepth 1 -type f -name '*.gmo' -print0 2>/dev/null || true)
  fi

  # fontconfig template; gdk_iosinit.c generates an absolute-path config at
  # runtime because the bundle path is not known at build time.
  cp "$AUX_DIR/fonts.conf" "$APP_PROJECT/etc/fonts/fonts.conf"

  # Bundled fonts for fontconfig; iOS system fonts are added dynamically,
  # but the simulator runtime does not expose them to the app, so ship a
  # complete font set inside the bundle.
  local fonts_src="$BUILD_DIR/fonts"
  bash "$AUX_DIR/prepare-fonts.sh" "$fonts_src" "$BUILD_DIR/fonts-cache"
  cp -a "$fonts_src"/. "$APP_PROJECT/fonts/"

  cp "$AUX_DIR/AppIcon.png" "$APP_PROJECT/AppIcon.png"
}

write_plist_and_package () {
  local gtk_version
  gtk_version="$(sed -n "s/^[[:space:]]*version *: *'\([0-9][0-9.]*\)'.*/\1/p" "$ROOT_DIR/meson.build" | head -1)"
  [ -z "$gtk_version" ] && gtk_version="4.0.0"

  sed -e "s|@GTK_VERSION@|$gtk_version|g" \
      -e "s|@IOS_MIN_VERSION@|$IOS_MIN_VERSION|g" \
      "$AUX_DIR/Info.plist" > "$APP_PROJECT/Info.plist"

  cp "$AUX_DIR/Entitlements.plist" "$APP_PROJECT/Entitlements.plist"
  cp "$AUX_DIR/xtool.yml" "$APP_PROJECT/xtool.yml"

  # Collect every header directory exported by the cross-built dependencies.
  local -a includes=()
  local inc_dir
  includes+=("\"-I\", \"$PREFIX/include\"")
  for inc_dir in "$PREFIX/include/"*/ "$PREFIX/lib/glib-2.0/include" "$PREFIX/lib/graphene-1.0/include"; do
    [ -d "$inc_dir" ] || continue
    includes+=("\"-I\", \"${inc_dir%/}\"")
  done
  local include_flags
  include_flags="$(IFS=,; printf '%s' "${includes[*]}")"

  sed -e "s|@IOS_PREFIX@|$PREFIX|g" \
      -e "s|@IOS_MIN_VERSION_MAJOR@|$IOS_MIN_VERSION_MAJOR|g" \
      -e "s|@IOS_INCLUDE_FLAGS@|$include_flags|g" \
      "$AUX_DIR/Package.swift.in" > "$APP_PROJECT/Package.swift"

  # SwiftPM treats a C source named main.c as an executable target; xtool
  # requires a single library product, so name the launcher differently.
  mkdir -p "$APP_PROJECT/Sources/$PRODUCT/include"
  cp "$AUX_DIR/main.c" "$APP_PROJECT/Sources/$PRODUCT/launcher.c"
}

assemble_bundle () {
  rm -rf "$APP_PROJECT"
  mkdir -p "$APP_PROJECT"

  log "Collecting Frameworks, resources, locales and metadata"
  copy_dylibs
  rewrite_pixbuf_cache
  collect_resources
  write_plist_and_package

  verify_bundle
}

verify_bundle () {
  log "Verifying bundle metadata, dependencies, resources and rpath"

  [ -f "$APP_PROJECT/AppIcon.png" ] || die "AppIcon.png missing"
  [ -f "$APP_PROJECT/Info.plist" ] || die "Info.plist missing"
  [ -f "$APP_PROJECT/Entitlements.plist" ] || die "Entitlements.plist missing"
  [ -f "$APP_PROJECT/Package.swift" ] || die "Package.swift missing"
  [ -f "$APP_PROJECT/Sources/$PRODUCT/launcher.c" ] || die "launcher launcher.c missing"

  grep -q "<string>$BUNDLE_ID</string>" "$APP_PROJECT/Info.plist" \
    || die "CFBundleIdentifier mismatch in Info.plist"
  grep -q "<string>$IOS_MIN_VERSION</string>" "$APP_PROJECT/Info.plist" \
    || die "MinimumOSVersion mismatch in Info.plist"
  grep -q '@executable_path/Frameworks' "$APP_PROJECT/Package.swift" \
    || die "rpath @executable_path/Frameworks missing from Package.swift"

  [ -d "$APP_PROJECT/Frameworks" ] || die "Frameworks directory missing"
  [ -f "$APP_PROJECT/Frameworks/libgtk-4.dylib" ] \
    || die "libgtk-4.dylib missing from Frameworks"
  [ -f "$APP_PROJECT/Frameworks/libgtk4-demo.dylib" ] \
    || die "libgtk4-demo.dylib missing from Frameworks"

  local loaders_cache="$APP_PROJECT/etc/gdk-pixbuf-2.0/2.10.0/loaders.cache"
  if [ -f "$loaders_cache" ] && grep -q "$PREFIX" "$loaders_cache"; then
    die "loaders.cache still contains build-time prefix $PREFIX"
  fi

  local locale_count
  locale_count="$(find "$APP_PROJECT/share/locale" -name 'gtk40.mo' | wc -l)"
  log "Bundled gtk40.mo translations: $locale_count"
  [ "$locale_count" -gt 0 ] || die "No gtk40.mo translations bundled"

  local font_count
  font_count="$(find "$APP_PROJECT/fonts" -maxdepth 1 -type f \
    \( -name '*.ttf' -o -name '*.ttc' -o -name '*.otf' -o -name '*.otc' \) | wc -l)"
  log "Bundled font files: $font_count"
  [ "$font_count" -gt 0 ] || die "No fonts bundled in app resources"

  if [ -d "$APP_PROJECT/share/glib-2.0/schemas" ]; then
    [ -f "$APP_PROJECT/share/glib-2.0/schemas/gschemas.compiled" ] \
      || die "gschemas.compiled missing"
  fi

  # Validate every LC_ID_DYLIB / LC_LOAD_DYLIB without relying on host otool.
  python3 "$AUX_DIR/normalize-macho.py" --check "$APP_PROJECT/Frameworks" \
    || die "Non-relocatable install name or dependency in app bundle"

  log "Bundle verification passed: $APP_PROJECT"
}

pack_ipa () {
  log "Packing IPA with xtool"
  (
    cd "$APP_PROJECT"
    xtool dev build --ipa
  )

  local found_ipa
  found_ipa="$(find "$APP_PROJECT/xtool" -maxdepth 2 -type f -name '*.ipa' -print -quit 2>/dev/null || true)"
  [ -n "$found_ipa" ] || die "xtool did not produce an .ipa in $APP_PROJECT/xtool"
  local app_prefix="Payload/$PRODUCT.app"
  local ipa_entries
  ipa_entries="$(unzip -Z1 "$found_ipa")"
  grep -qx "$app_prefix/Info.plist" <<< "$ipa_entries" \
    || die "xtool bundle Info.plist missing from IPA"
  grep -qx "$app_prefix/Frameworks/libgtk-4.dylib" <<< "$ipa_entries" \
    || die "libgtk-4.dylib missing from the packed app bundle"
  cp -a "$found_ipa" "$IPA_OUT"
  log "IPA ready: $IPA_OUT ($(du -h "$IPA_OUT" | cut -f1))"
}

main () {
  mkdir -p "$BUILD_DIR" "$PREFIX"
  if [ "${GTK_IOS_VERIFY_ONLY:-0}" = "1" ]; then
    verify_bundle
    return
  fi

  setup_toolchain
  configure_cross_file
  build_dependencies
  prepare_vulkan
  build_gtk
  assemble_bundle
  pack_ipa
}

if [[ "${BASH_SOURCE[0]}" == "${0}" ]]; then
  main "$@"
fi
