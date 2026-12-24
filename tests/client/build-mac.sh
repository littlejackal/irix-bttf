#!/bin/sh
# Build the client on a Mac, to try it in XQuartz. For testing only: it isn't a release.
# usage: tests/client/build-mac.sh VIEWER OUT
#   VIEWER is the folder "tuned" that client/viewer/fetch.sh made. OUT is a new folder.
# Needs XQuartz, and: brew install openmotif jpeg-turbo
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 littlejackal
set -eu
[ $# = 2 ] && [ -d "$1/vncviewer" ] || { sed -n 3,5p "$0" >&2; exit 1; }
[ ! -e "$2" ] || { echo "$2 exists already" >&2; exit 1; }
root=$(cd "$(dirname "$0")/../.." && pwd); brew=$(brew --prefix)
mkdir -p "$2/part"; cp -R "$1/." "$2/viewer"; cd "$2"; out=$PWD
# This libjpeg has 3 bytes a pixel, not 4.
sed -i '' 's/output_components != 4/output_components != 3/' viewer/vncviewer/tight.c
cd viewer/vncviewer
for f in argsresources caps colour cursor desktop embedded listen misc rfbproto selection shm sockets tunnel vncviewer; do set -- "$@" $f.c; done
shift 2
for f in "$@" ../libvncauth/*.c; do
	cc -std=gnu89 -fcommon -w -Wno-incompatible-function-pointer-types -O1 -DMITSHM -DBTTF_CLIENT -Dmain=viewer_main -I../include -I../libvncauth -I. -I"$brew/include" \
		-c "$f" -o "$out/part/$(basename "$f" .c).o"
done
cc -std=gnu89 -O1 -Wall -Wno-deprecated-declarations -I"$brew/include" -o "$out/bttf" "$root"/client/*.c "$out"/part/*.o \
	-L"$brew/lib" -lXm -lXmu -lXt -lXext -lX11 -ljpeg -lz -lm
echo "Built $out/bttf"
