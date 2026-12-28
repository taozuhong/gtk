#!/usr/bin/env python3
# Copyright (c) 2026 The GTK Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# Normalize / verify dylib install names inside an iOS app bundle.
#
# Autotools projects (e.g. libtiff) often record their absolute build-time
# install_name in LC_ID_DYLIB, and linkers may copy that absolute path into
# LC_LOAD_DYLIB of their consumers. On iOS those paths do not exist, so dyld
# aborts at launch with "Library not loaded". Rewriting them to
# @rpath/<basename> makes every bundled dylib resolve inside Frameworks/.

import os
import struct
import sys

LC_LOAD_DYLIB = 0x0C
LC_ID_DYLIB = 0x0D
LC_LOAD_WEAK_DYLIB = 0x80000018
LC_REEXPORT_DYLIB = 0x8000001F
LC_LAZY_LOAD_DYLIB = 0x20
LC_LOAD_UPWARD_DYLIB = 0x80000023
DYLIB_COMMANDS = {
    LC_LOAD_DYLIB,
    LC_ID_DYLIB,
    LC_LOAD_WEAK_DYLIB,
    LC_REEXPORT_DYLIB,
    LC_LAZY_LOAD_DYLIB,
    LC_LOAD_UPWARD_DYLIB,
}

SYSTEM_PREFIXES = ("/usr/lib/", "/System/Library/")
BUNDLE_PREFIXES = ("@rpath/", "@executable_path/", "@loader_path/")


def cstring(data, start, end):
    nul = data.find(b"\0", start, end)
    if nul < 0:
        nul = end
    return data[start:nul].decode("utf-8", "replace")


def macho_commands(data):
    """Yield (file_offset, cmd, cmdsize) for each load command in a Mach-O file."""
    if len(data) < 28:
        return
    magic = data[:4]
    if magic in (b"\xcf\xfa\xed\xfe", b"\xce\xfa\xed\xfe"):
        endian = "<"
        header_size = 32 if magic == b"\xcf\xfa\xed\xfe" else 28
    elif magic in (b"\xfe\xed\xfa\xcf", b"\xfe\xed\xfa\xce"):
        endian = ">"
        header_size = 32 if magic == b"\xfe\xed\xfa\xcf" else 28
    else:
        return

    ncmds, sizeofcmds = struct.unpack_from(endian + "II", data, 16)
    off = header_size
    limit = min(len(data), header_size + sizeofcmds)
    for _ in range(ncmds):
        if off + 8 > limit:
            break
        cmd, cmdsize = struct.unpack_from(endian + "II", data, off)
        if cmdsize < 8 or off + cmdsize > limit:
            break
        yield off, cmd, cmdsize, endian
        off += cmdsize


def dylib_name(data, off, cmd, cmdsize, endian):
    if cmd not in DYLIB_COMMANDS or cmdsize < 24:
        return None
    name_off = struct.unpack_from(endian + "I", data, off + 8)[0]
    start = off + name_off
    if name_off < 24 or start >= off + cmdsize:
        return None
    return start, off + cmdsize


def is_relocatable(name):
    return name.startswith(BUNDLE_PREFIXES) or name.startswith(SYSTEM_PREFIXES)


def process(path, fix):
    with open(path, "rb") as f:
        data = bytearray(f.read())
    changed = []
    bad = []
    for off, cmd, cmdsize, endian in macho_commands(data):
        loc = dylib_name(data, off, cmd, cmdsize, endian)
        if loc is None:
            continue
        start, end = loc
        name = cstring(data, start, end)
        if is_relocatable(name):
            continue
        replacement = "@rpath/" + os.path.basename(name)
        if fix:
            payload = replacement.encode("utf-8") + b"\0"
            if len(payload) > end - start:
                bad.append(f"{name} (cannot shorten in place: {replacement})")
                continue
            data[start:end] = payload + b"\0" * (end - start - len(payload))
            changed.append((name, replacement))
        else:
            bad.append(name)
    if fix and changed:
        with open(path, "wb") as f:
            f.write(data)
    return changed, bad


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in ("--fix", "--check"):
        sys.exit("usage: normalize-macho.py [--fix|--check] <Frameworks-dir>")
    fix = sys.argv[1] == "--fix"
    root = sys.argv[2]

    files = []
    for dirpath, _, filenames in os.walk(root):
        for name in sorted(filenames):
            path = os.path.join(dirpath, name)
            with open(path, "rb") as f:
                if f.read(4) in (b"\xcf\xfa\xed\xfe", b"\xce\xfa\xed\xfe",
                                 b"\xfe\xed\xfa\xcf", b"\xfe\xed\xfa\xce"):
                    files.append(path)

    total = 0
    errors = []
    for path in files:
        changed, bad = process(path, fix)
        rel = os.path.relpath(path, root)
        total += len(changed)
        if fix:
            for old, new in changed:
                print(f"  normalized {rel}: {old} -> {new}")
        for name in bad:
            errors.append(f"{rel}: non-relocatable dependency {name}")

    for err in errors:
        print(f"ERROR: {err}", file=sys.stderr)
    if errors:
        sys.exit(1)
    print(f"  checked {len(files)} Mach-O files, {total} names {'normalized' if fix else 'relocatable'}")


if __name__ == "__main__":
    main()
