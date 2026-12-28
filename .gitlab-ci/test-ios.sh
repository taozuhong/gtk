#!/usr/bin/env bash
# Copyright (c) 2026 The GTK Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# Verify a GTK4 demo iOS .ipa on Linux using the latest x86Sim release.
#
# The GSK renderer is parameterized via GSK_RENDERER (or --renderer), and is
# passed into the iOS app through x86sim launch --env. The script installs the
# IPA, launches the demo, collects its console/os_log/crash reports, takes a
# screenshot, and writes a verification report for confirmation.
#
# Usage:
#   GSK_RENDERER=cairo .gitlab-ci/test-ios.sh
#   .gitlab-ci/test-ios.sh --renderer cairo --ipa /path/to/Gtk4Demo.ipa
#
# Overridable environment variables:
#   GSK_RENDERER             GSK backend to test (default: cairo; e.g. cairo, ngl)
#   GTK_IOS_IPA              IPA to install
#   BUNDLE_ID                app bundle identifier (default: org.gtk.Demo4)
#   X86SIM_VERSION           x86Sim release version (default: 0.21.0)
#   X86SIM_RUNTIME           iOS runtime build (default: 24B8117, iOS 27.2)
#   X86SIM_MODEL             simulated device model (default: iPhone 17 Pro)
#   X86SIM_DEVICE            device name (default: gtk-ios-verify)
#   X86SIM_DATA / X86SIM_CACHE   x86Sim data/cache directories
#   X86SIM_BOOT_SECS         boot timeout (default: 900)
#   GTK_IOS_RUN_SECONDS      seconds before GTK_IOS_AUTOQUIT fires (default: 20)
#   GTK_IOS_GSK_DEBUG        optional GSK_DEBUG value passed to the app
#   GTK_IOS_TEST_RESULT_DIR  directory for logs, screenshots and report

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
BUILD_DIR="${GTK_IOS_BUILD_DIR:-$ROOT_DIR/_ios_build}"

GSK_RENDERER="${GSK_RENDERER:-cairo}"
IPA_PATH="${GTK_IOS_IPA:-$BUILD_DIR/Gtk4Demo.ipa}"
BUNDLE_ID="${BUNDLE_ID:-org.gtk.Demo4}"
X86SIM_VERSION="${X86SIM_VERSION:-0.21.0}"
X86SIM_RUNTIME="${X86SIM_RUNTIME:-24B8117}"
X86SIM_MODEL="${X86SIM_MODEL:-iPhone 17 Pro}"
X86SIM_DEVICE="${X86SIM_DEVICE:-gtk-ios-verify}"
X86SIM_BOOT_SECS="${X86SIM_BOOT_SECS:-900}"
RUN_SECONDS="${GTK_IOS_RUN_SECONDS:-20}"
RESULT_DIR="${GTK_IOS_TEST_RESULT_DIR:-$BUILD_DIR/test-results}"
GH_MIRROR="${GTK_IOS_GH_MIRROR:-https://gh-proxy.com/https://github.com}"

report_file="$RESULT_DIR/ios-verify-$GSK_RENDERER.report"
console_log="$RESULT_DIR/console-$GSK_RENDERER.log"
device_log="$RESULT_DIR/logs-$GSK_RENDERER.log"
state_log="$RESULT_DIR/app-state-$GSK_RENDERER.log"
screenshot="$RESULT_DIR/screenshot-$GSK_RENDERER.png"
junit_file="$RESULT_DIR/ios-verify-$GSK_RENDERER.junit.xml"

log () { printf '==> %s\n' "$*"; }

xml_escape () {
  printf '%s' "$1" | sed -e 's/&/\&amp;/g' -e 's/</\&lt;/g' \
    -e 's/>/\&gt;/g' -e 's/"/\&quot;/g'
}

# Emit a JUnit report so GitLab surfaces the verification in the Test tab.
write_junit () {
  local status="$1" message="${2:-}" duration="$SECONDS"
  local failures=1 escaped
  if [ "$status" = "PASS" ]; then failures=0; fi
  escaped="$(xml_escape "$message")"
  {
    echo '<?xml version="1.0" encoding="UTF-8"?>'
    printf '<testsuite name="ios-verify-%s" tests="1" failures="%s" errors="0" time="%s">\n' \
      "$GSK_RENDERER" "$failures" "$duration"
    if [ "$status" = "PASS" ]; then
      printf '  <testcase classname="%s" name="GSK_RENDERER=%s" time="%s"/>\n' \
        "$BUNDLE_ID" "$GSK_RENDERER" "$duration"
    else
      printf '  <testcase classname="%s" name="GSK_RENDERER=%s" time="%s">\n' \
        "$BUNDLE_ID" "$GSK_RENDERER" "$duration"
      printf '    <failure message="%s">%s</failure>\n' "$escaped" "$escaped"
      echo '  </testcase>'
    fi
    echo '</testsuite>'
  } > "$junit_file"
}

die () {
  printf 'ERROR: %s\n' "$*" >&2
  if [ -n "${report_file:-}" ] && [ -f "$report_file" ]; then
    {
      echo "Status: BLOCKED"
      echo "Reason: $*"
    } >> "$report_file"
  fi
  if [ -d "$RESULT_DIR" ] && [ -n "${junit_file:-}" ]; then
    write_junit "FAIL" "$*" || true
  fi
  exit 1
}

usage () {
  cat <<EOF
Usage: $0 [--renderer RENDERER] [--ipa PATH] [--bundle-id ID] [--device NAME]

  --renderer RENDERER   GSK_RENDERER value (default: cairo)
  --ipa PATH            GTK4 demo iOS .ipa (default: $IPA_PATH)
  --bundle-id ID        bundle identifier (default: $BUNDLE_ID)
  --device NAME         x86Sim device name (default: $X86SIM_DEVICE)
  --help                show this help
EOF
}

while [ "$#" -gt 0 ]; do
  case "$1" in
    --renderer) GSK_RENDERER="${2:?}"; shift 2 ;;
    --ipa) IPA_PATH="${2:?}"; shift 2 ;;
    --bundle-id) BUNDLE_ID="${2:?}"; shift 2 ;;
    --device) X86SIM_DEVICE="${2:?}"; shift 2 ;;
    -h|--help) usage; exit 0 ;;
    *) die "Unknown argument: $1" ;;
  esac
done

# --renderer may have changed GSK_RENDERER after the paths were initialized.
report_file="$RESULT_DIR/ios-verify-$GSK_RENDERER.report"
console_log="$RESULT_DIR/console-$GSK_RENDERER.log"
device_log="$RESULT_DIR/logs-$GSK_RENDERER.log"
state_log="$RESULT_DIR/app-state-$GSK_RENDERER.log"
screenshot="$RESULT_DIR/screenshot-$GSK_RENDERER.png"
junit_file="$RESULT_DIR/ios-verify-$GSK_RENDERER.junit.xml"

mkdir -p "$RESULT_DIR"

# ---------------------------------------------------------------------------
# 1. Acquire x86Sim (latest release by default)
# ---------------------------------------------------------------------------

get_x86sim () {
  if [ -n "${X86SIM_CMD:-}" ]; then
    printf '%s\n' "$X86SIM_CMD"
    return
  fi
  if command -v x86sim >/dev/null 2>&1; then
    command -v x86sim
    return
  fi

  local bin_dir="$RESULT_DIR/bin"
  mkdir -p "$bin_dir"
  if [ -x "$bin_dir/x86sim" ]; then
    printf '%s\n' "$bin_dir/x86sim"
    return
  fi

  local appimage="$RESULT_DIR/x86sim-${X86SIM_VERSION}-x86_64.AppImage"
  if [ -n "${X86SIM_APPIMAGE:-}" ]; then
    appimage="$X86SIM_APPIMAGE"
  fi

  if [ ! -f "$appimage" ]; then
    mkdir -p "$(dirname "$appimage")"
    log "Downloading x86Sim $X86SIM_VERSION from $GH_MIRROR"
    curl -fL --retry 3 --retry-delay 2 -o "$appimage" \
      "$GH_MIRROR/x86sim/x86sim/releases/download/v${X86SIM_VERSION}/x86sim-${X86SIM_VERSION}-x86_64.AppImage"
    curl -fL --retry 3 -o "$RESULT_DIR/SHA256SUMS" \
      "$GH_MIRROR/x86sim/x86sim/releases/download/v${X86SIM_VERSION}/SHA256SUMS"
    (cd "$RESULT_DIR" && grep 'x86sim-.*-x86_64.AppImage$' SHA256SUMS | sha256sum -c -)
  fi
  chmod +x "$appimage"
  ln -sf "$appimage" "$bin_dir/x86sim"
  printf '%s\n' "$bin_dir/x86sim"
}

X86SIM="$(get_x86sim)"
export X86SIM_DATA="${X86SIM_DATA:-${XDG_DATA_HOME:-$HOME/.local/share}/x86sim}"
export X86SIM_CACHE="${X86SIM_CACHE:-${XDG_CACHE_HOME:-$HOME/.cache}/x86sim}"

# ---------------------------------------------------------------------------
# 2. Prepare the iOS simulator runtime and boot a device
# ---------------------------------------------------------------------------

{
  echo "GTK4 Demo iOS verification report"
  echo "Date: $(date -u +%Y-%m-%dT%H:%M:%SZ)"
  echo "IPA: $IPA_PATH"
  echo "Bundle ID: $BUNDLE_ID"
  echo "GSK_RENDERER: $GSK_RENDERER"
  echo "x86Sim version: $("$X86SIM" --version | head -1)"
} > "$report_file"

[ -f "$IPA_PATH" ] || die "IPA not found: $IPA_PATH (run .gitlab-ci/ios-build.sh first)"

# Text rendering needs fontconfig to find at least one font inside the bundle.
ipa_entries="$(unzip -Z1 "$IPA_PATH")"
font_count="$(grep -Eic '^Payload/[^/]+\.app/fonts/[^/]+\.(ttf|ttc|otf|otc)$' <<< "$ipa_entries" || true)"
[ "$font_count" -gt 0 ] || die "IPA has no bundled fonts (text would render blank): $IPA_PATH"
echo "Bundled fonts: $font_count" >> "$report_file"

log "Checking host requirements"
"$X86SIM" aot setup check | tee "$RESULT_DIR/setup-check.log"

log "Ensuring iOS runtime $X86SIM_RUNTIME"
runtime_downloaded () {
  "$X86SIM" runtime list --json | python3 -c '
import json, sys
try:
    data = json.load(sys.stdin)
except Exception:
    sys.exit(1)
sys.exit(0 if any(r.get("build") == sys.argv[1] and r.get("downloaded")
                  for r in data.get("runtimes", [])) else 1)
' "$X86SIM_RUNTIME"
}
if ! runtime_downloaded; then
  for attempt in 1 2 3; do
    if "$X86SIM" runtime fetch "$X86SIM_RUNTIME"; then
      break
    fi
    [ "$attempt" -lt 3 ] || die "Failed to fetch iOS runtime $X86SIM_RUNTIME"
    log "Retrying runtime fetch ($attempt/3)"
  done
fi
"$X86SIM" aot update || die "Failed to update the x86Sim AOT cache"

if ! "$X86SIM" device list | grep -qw "$X86SIM_DEVICE"; then
  log "Creating device $X86SIM_DEVICE ($X86SIM_MODEL)"
  "$X86SIM" device create --model "$X86SIM_MODEL" "$X86SIM_DEVICE" \
    || die "Failed to create device $X86SIM_DEVICE"
fi

log "Booting device $X86SIM_DEVICE if needed"
# An app left in the foreground hides the home screen, so leave it first.
if ! "$X86SIM" --phone "$X86SIM_DEVICE" wait home 5 >/dev/null 2>&1; then
  timeout 15 "$X86SIM" --phone "$X86SIM_DEVICE" press home >/dev/null 2>&1 || true
fi
if "$X86SIM" --phone "$X86SIM_DEVICE" wait home 5 >/dev/null 2>&1; then
  log "Device $X86SIM_DEVICE is already booted"
else
  if ! "$X86SIM" start "$X86SIM_DEVICE" --wait 120; then
    die "Failed to start device $X86SIM_DEVICE"
  fi
  if ! "$X86SIM" --phone "$X86SIM_DEVICE" wait home "$X86SIM_BOOT_SECS"; then
    # A stalled cold boot is usually cleared by restarting the device.
    log "Device $X86SIM_DEVICE did not finish booting; restarting it"
    "$X86SIM" stop "$X86SIM_DEVICE" >/dev/null 2>&1 || true
    if ! "$X86SIM" start "$X86SIM_DEVICE" --wait 120; then
      die "Failed to restart device $X86SIM_DEVICE"
    fi
    if ! "$X86SIM" --phone "$X86SIM_DEVICE" wait home "$X86SIM_BOOT_SECS"; then
      die "Device $X86SIM_DEVICE did not finish booting within ${X86SIM_BOOT_SECS}s"
    fi
  fi
fi

# ---------------------------------------------------------------------------
# 3. Install and launch with GSK_RENDERER parameterized
# ---------------------------------------------------------------------------

log "Installing $IPA_PATH"
"$X86SIM" --phone "$X86SIM_DEVICE" install "$IPA_PATH"

log "Launching $BUNDLE_ID with GSK_RENDERER=$GSK_RENDERER"
launch_env=(--env "GSK_RENDERER=$GSK_RENDERER"
            --env "GTK_IOS_AUTOQUIT=$RUN_SECONDS")
if [ -n "${GTK_IOS_GSK_DEBUG:-}" ]; then
  launch_env+=(--env "GSK_DEBUG=$GTK_IOS_GSK_DEBUG")
fi

set +e
timeout "$((RUN_SECONDS + 45))" \
  "$X86SIM" --phone "$X86SIM_DEVICE" launch \
    --console \
    "${launch_env[@]}" \
    --terminate-running-process \
    "$BUNDLE_ID" > "$console_log" 2>&1
launch_status=$?
set -e

# Give the app a moment to finish drawing before collecting state and logs.
# The first frame can appear before delayed glyph, icon and texture uploads
# complete, so wait for the framebuffer to stand still before screenshotting.
"$X86SIM" --phone "$X86SIM_DEVICE" wait still 10 >/dev/null 2>&1 || true
"$X86SIM" --phone "$X86SIM_DEVICE" app-state "$BUNDLE_ID" > "$state_log" 2>&1 || true
"$X86SIM" --phone "$X86SIM_DEVICE" logs "$BUNDLE_ID" > "$device_log" 2>&1 || true
"$X86SIM" --phone "$X86SIM_DEVICE" screenshot "$screenshot" > "$RESULT_DIR/screenshot-$GSK_RENDERER.log" 2>&1 || true

# Leave the device on the home screen so the next run can start immediately.
"$X86SIM" --phone "$X86SIM_DEVICE" terminate "$BUNDLE_ID" >/dev/null 2>&1 || true
"$X86SIM" --phone "$X86SIM_DEVICE" press home >/dev/null 2>&1 || true

# ---------------------------------------------------------------------------
# 4. Evaluate the result and write a confirmation report
# ---------------------------------------------------------------------------

status="PASS"
reasons=()

if [ "$launch_status" -ne 0 ] && [ "$launch_status" -ne 124 ]; then
  status="FAIL"
  reasons+=("launch command failed with exit code $launch_status")
fi

# GTK_IOS_AUTOQUIT should terminate the app cleanly; accept either a clean
# exit or a still-running foreground app (the device may lag on slow hosts).
if ! grep -qi "$BUNDLE_ID" "$state_log"; then
  status="FAIL"
  reasons+=("app not present in app-state output")
fi

# x86Sim keeps crash reports from previous launches in `logs`, so restrict the
# crash check to the PID launched in this pass (read from `launch --console`).
app_pid="$(sed -n "s/^$BUNDLE_ID: \([0-9][0-9]*\).*/\1/p" "$console_log" | head -1 || true)"
current_crash_log="$RESULT_DIR/crash-current-$GSK_RENDERER.log"
: > "$current_crash_log"
if [ -n "$app_pid" ]; then
  awk -v pid="$app_pid" '
    /^== crash of / { in_block = ($0 ~ "pid " pid "(,| |$)") }
    in_block { print }
  ' "$device_log" > "$current_crash_log"
fi

if grep -q '^== crash of ' "$current_crash_log" || \
   grep -Eqi 'SIGSEGV|SIGABRT|SIGBUS|SIGILL|FATAL|abort_with_payload|Library not loaded|gdk_backend.*failed|cannot open display' \
     "$console_log" "$current_crash_log"; then
  status="FAIL"
  reasons+=("crash or fatal error found in console/os_log")
fi

if [ ! -s "$screenshot" ]; then
  status="FAIL"
  reasons+=("screenshot was not produced")
fi

{
  echo "Status: $status"
  echo "GSK_RENDERER: $GSK_RENDERER"
  echo "Duration: ${SECONDS}s"
  echo "Launch exit code: $launch_status"
  echo "Launched PID: ${app_pid:-unknown}"
  echo "Console log: $console_log"
  echo "Device logs: $device_log"
  echo "App state: $state_log"
  echo "Screenshot: $screenshot"
  if [ "${#reasons[@]}" -gt 0 ]; then
    echo "Failure reasons:"
    for reason in "${reasons[@]}"; do
      echo "  - $reason"
    done
  fi
  echo ""
  echo "--- app-state ---"
  cat "$state_log"
  echo ""
  echo "--- console (last 80 lines) ---"
  tail -n 80 "$console_log"
  echo ""
  echo "--- device logs (last 80 lines) ---"
  tail -n 80 "$device_log"
} >> "$report_file"

write_junit "$status" "${reasons[*]:-}"

log "Verification result: $status (GSK_RENDERER=$GSK_RENDERER)"
log "Report: $report_file"
log "JUnit: $junit_file"

if [ "$status" != "PASS" ]; then
  for reason in "${reasons[@]}"; do
    printf '  - %s\n' "$reason" >&2
  done
  exit 1
fi
