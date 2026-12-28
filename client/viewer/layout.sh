#!/bin/sh
# Lay out a build folder with the viewer's sources, all from this repo: layout.sh DIR
# Copy DIR to the SGI and run ./build-irix.sh there.
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 littlejackal
set -eu
here=$(cd "$(dirname "$0")" && pwd); mkdir -p "$1"; cd "$1"
rm -rf tuned dep; mkdir dep
cp -R "$here/tightvnc" tuned
cp -R "$here/jpeg-6b" "$here/zlib-1.2.13" dep/; cp "$here/jdswar.c" "$here/mips-pseudo-simd/pseudo_simd.h" "$here/mips-pseudo-simd/version.h" dep/jpeg-6b/
cp "$here/build-irix.sh" "$here/selftest.c" "$here/../../tests/speed/viewer/pcpu.c" "$here/../../tests/speed/viewer/win.sh" "$here/../../tests/speed/display/fps/fps.c" .
