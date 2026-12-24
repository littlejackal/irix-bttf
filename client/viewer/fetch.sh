#!/bin/sh
# Download the sources, check them, and lay out a build folder: fetch.sh DIR
# VIEWERS="stock tuned" adds the original viewer, for speed comparisons.
# Copy DIR to the SGI and run ./build-irix.sh there.
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 littlejackal
set -eu
here=$(cd "$(dirname "$0")" && pwd); mkdir -p "$1"; cd "$1"; mkdir -p dl dep
get() { [ -f "dl/$1" ] || curl -fsSL -o "dl/$1" "$2"; echo "$3  dl/$1" | shasum -a 256 -c; }
get tightvnc.tar.bz2 https://www.tightvnc.com/download/1.3.10/tightvnc-1.3.10_unixsrc.tar.bz2 f48c70fea08d03744ae18df6b1499976362f16934eda3275cead87baad585c0d
get jpeg.tar.gz https://www.ijg.org/files/jpegsrc.v6b.tar.gz 75c3ec241e9996504fe02a9ed4d12f16b74ade713972f3db9e65ce95cd27e35d
get zlib.tar.gz https://github.com/madler/zlib/releases/download/v1.2.13/zlib-1.2.13.tar.gz b3a24de97a8fdbc835b9833169501030b8977031bcb54b3b3ac13740f846ab30
tar xzf dl/jpeg.tar.gz -C dep; tar xzf dl/zlib.tar.gz -C dep
for v in ${VIEWERS:-tuned}; do
	rm -rf "$v"; tar xjf dl/tightvnc.tar.bz2; mv vnc_unixsrc "$v"; rm -rf "$v/Xvnc" "$v/classes"
	patch -s -p1 -d "$v" < "$here/$v.patch"
done
patch -s -p1 -d tuned < "$here/frame.patch"	# show the picture in bttf's window
cp "$here/embedded.c" tuned/vncviewer/
cp "$here/build-irix.sh" "$here/selftest.c" "$here/../../tests/speed/viewer/pcpu.c" "$here/../../tests/speed/viewer/win.sh" "$here/../../tests/speed/display/fps/fps.c" .
