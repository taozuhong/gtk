#!/usr/bin/env python3
# Copyright (c) 2026 The GTK Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# Install aarch64 software OpenGL/EGL and Vulkan runtimes for the harmony
# simbox harness. Packages are resolved from the Alpine aarch64 repository
# and extracted into the emulation root so that QEMU can load Mesa's
# llvmpipe/lavapipe drivers without a host aarch64 package manager.

import gzip
import io
import os
import shutil
import sys
import tarfile
import urllib.request

ROOTS = [
    "mesa-egl",
    "mesa-gles",
    "mesa-dri-gallium",
    "mesa-vulkan-swrast",
    "vulkan-loader",
    "libgcc",
    "libstdc++",
]


def load_index(mirror):
    url = f"{mirror}/latest-stable/main/aarch64/APKINDEX.tar.gz"
    with urllib.request.urlopen(url, timeout=60) as response:
        blob = response.read()
    index = {}
    providers = {}
    with tarfile.open(fileobj=io.BytesIO(blob), mode="r:gz") as outer:
        data = outer.extractfile("APKINDEX").read().decode("utf-8")
    for block in data.strip().split("\n\n"):
        fields = {}
        for line in block.splitlines():
            if ":" in line:
                key, value = line.split(":", 1)
                fields.setdefault(key, value)
        if "P" not in fields:
            continue
        name = fields["P"]
        index[name] = fields
        for provides in fields.get("p", "").split():
            providers.setdefault(provides.split("=")[0], name)
    return index, providers


def resolve(index, providers):
    needed = set(ROOTS)
    queue = list(ROOTS)
    while queue:
        name = queue.pop()
        fields = index.get(name)
        if fields is None:
            raise SystemExit(f"package not found in Alpine index: {name}")
        for dep in fields.get("D", "").split():
            if not dep.startswith("so:"):
                continue
            provider = providers.get(dep)
            if provider is None or provider in needed:
                continue
            needed.add(provider)
            queue.append(provider)
    return sorted(needed)


def install(mirror, cache_dir, target_dir, names, index):
    os.makedirs(cache_dir, exist_ok=True)
    os.makedirs(target_dir, exist_ok=True)
    for name in names:
        fields = index[name]
        filename = f"{name}-{fields['V']}.apk"
        apk = os.path.join(cache_dir, filename)
        if not os.path.isfile(apk):
            url = f"{mirror}/latest-stable/main/aarch64/{filename}"
            print(f"==> Downloading {filename}", flush=True)
            with urllib.request.urlopen(url, timeout=120) as response:
                with open(apk + ".part", "wb") as out:
                    shutil.copyfileobj(response, out)
            os.replace(apk + ".part", apk)
        with gzip.open(apk, "rb") as compressed:
            with tarfile.open(fileobj=compressed, mode="r:") as tar:
                try:
                    tar.extractall(target_dir, filter="data")
                except TypeError:
                    # Python < 3.12 has no extraction filter argument.
                    tar.extractall(target_dir)


def main():
    if len(sys.argv) != 4:
        raise SystemExit("usage: install-runtime-deps.py MIRROR CACHE_DIR TARGET_DIR")
    mirror, cache_dir, target_dir = sys.argv[1:]
    index, providers = load_index(mirror)
    names = resolve(index, providers)
    print(f"==> Installing {len(names)} aarch64 graphics runtime packages", flush=True)
    install(mirror, cache_dir, target_dir, names, index)


if __name__ == "__main__":
    main()
