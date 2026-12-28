#!/usr/bin/env bash
# Copyright (c) 2026 The GTK Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# Stage the fonts that are bundled into the iOS app.
#
# Fontconfig on iOS cannot rely on the system font directory: the simulator
# runtime does not expose /System/Library/Fonts to the app, and on device the
# system fonts are not guaranteed to be visible to a sandboxed process.  The
# app therefore ships its own font set:
#
#   - DejaVu Sans / Serif / Mono for Latin text and symbols
#   - WenQuanYi Micro Hei for CJK fallback
#
# Fonts are taken from, in order:
#   1. $GTK_IOS_FONTS_DIR (explicit override, copied verbatim)
#   2. A previously populated cache directory
#   3. Debian packages fetched from domestic Ubuntu mirrors
#   4. The build host's /usr/share/fonts (fallback, may lack CJK)
#
# Usage: prepare-fonts.sh <output-dir> [cache-dir]

set -euo pipefail

OUT_DIR="${1:?output directory is required}"
CACHE_DIR="${2:-$OUT_DIR/cache}"

UBUNTU_MIRRORS=(
  "https://mirrors.tencent.com/ubuntu"
  "https://mirrors.aliyun.com/ubuntu"
  "https://mirrors.tuna.tsinghua.edu.cn/ubuntu"
)
FONT_PACKAGES=(
  "pool/main/f/fonts-dejavu/fonts-dejavu-core_2.37-8_all.deb"
  "pool/universe/f/fonts-wqy-microhei/fonts-wqy-microhei_0.2.0-beta-3.1_all.deb"
)

find_fonts () {
  find "$1" -type f \
    \( -name '*.ttf' -o -name '*.ttc' -o -name '*.otf' -o -name '*.otc' \) \
    -print0 2>/dev/null
}

copy_fonts () {
  local src="$1" dst="$2" path count=0
  [ -d "$src" ] || return 1
  while IFS= read -r -d '' path; do
    cp -f "$path" "$dst/"
    count=$((count + 1))
  done < <(find_fonts "$src")
  [ "$count" -gt 0 ]
}

extract_deb () {
  local deb="$1" dst="$2" tmp rc=0
  tmp="$(mktemp -d)"
  if dpkg-deb -x "$deb" "$tmp" 2>/dev/null; then
    copy_fonts "$tmp" "$dst" || rc=1
  else
    rc=1
  fi
  rm -rf "$tmp"
  return "$rc"
}

download_fonts () {
  local dst="$1" package name mirror url deb
  command -v dpkg-deb >/dev/null 2>&1 || return 1

  mkdir -p "$dst" "$CACHE_DIR/debs"
  for package in "${FONT_PACKAGES[@]}"; do
    name="$(basename "$package")"
    deb="$CACHE_DIR/debs/$name"
    if [ ! -f "$deb" ]; then
      for mirror in "${UBUNTU_MIRRORS[@]}"; do
        url="$mirror/$package"
        if curl -fL --retry 2 --retry-delay 1 --connect-timeout 15 \
             -o "$deb.part" "$url"; then
          mv "$deb.part" "$deb"
          break
        fi
        rm -f "$deb.part"
      done
    fi
    [ -f "$deb" ] || return 1
    extract_deb "$deb" "$dst" || return 1
  done
}

count_fonts () {
  find "$OUT_DIR" -maxdepth 1 -type f \
    \( -name '*.ttf' -o -name '*.ttc' -o -name '*.otf' -o -name '*.otc' \) \
    | wc -l
}

mkdir -p "$OUT_DIR" "$CACHE_DIR"
find "$OUT_DIR" -maxdepth 1 -type f \
  \( -name '*.ttf' -o -name '*.ttc' -o -name '*.otf' -o -name '*.otc' \) \
  -delete

if [ -n "${GTK_IOS_FONTS_DIR:-}" ]; then
  copy_fonts "$GTK_IOS_FONTS_DIR" "$OUT_DIR" \
    || { echo "ERROR: no font files found in GTK_IOS_FONTS_DIR=$GTK_IOS_FONTS_DIR" >&2; exit 1; }
elif ! { [ -d "$CACHE_DIR/fonts" ] && copy_fonts "$CACHE_DIR/fonts" "$OUT_DIR"; } &&
     ! { download_fonts "$CACHE_DIR/fonts" && copy_fonts "$CACHE_DIR/fonts" "$OUT_DIR"; }; then
  if copy_fonts /usr/share/fonts/truetype/dejavu "$OUT_DIR"; then
    echo "WARNING: could not download fonts; using DejaVu fonts from the host only" >&2
  else
    echo "ERROR: could not obtain fonts; set GTK_IOS_FONTS_DIR to a font directory" >&2
    exit 1
  fi
fi

echo "==> Fonts staged: $(count_fonts) files in $OUT_DIR"
