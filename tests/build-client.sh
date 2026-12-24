#!/bin/sh
# Build the client on Linux, for the tests. Runs in their stand-in SGI, which has the viewer's
# sources in /src and this repo in /repo. Makes w/bttf-client, and w/bttf-viewer with its script.
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 littlejackal
set -e
cp -r /src w; cd w/vncviewer
# Linux's libjpeg has 3 bytes a pixel, not 4.
sed -i "s/output_components != 4/output_components != 3/" tight.c
common="argsresources.c caps.c colour.c cursor.c desktop.c listen.c misc.c rfbproto.c selection.c shm.c sockets.c tunnel.c vncviewer.c ../libvncauth/*.c"
flags="-std=gnu89 -fcommon -w -O1 -DMITSHM -I../include -I../libvncauth -I."
gcc $flags -o ../bttf-viewer $common dialogs.c fullscreen.c popup.c -lXaw -lXmu -lXt -lXext -lX11 -ljpeg -lz &
mkdir ../part; (cd ../part; for f in $common embedded.c; do case $f in ../*) f=../libvncauth/${f##*/};; *) f=../vncviewer/$f;; esac
	gcc $flags -I../vncviewer -DBTTF_CLIENT -Dmain=viewer_main -c $f; done)
wait
cd ..; cp /repo/viewer/browser .
gcc -std=gnu89 -O1 -Wall -DSCHEMES="\"$HOME/schemes\"" -o bttf-client /repo/launcher/*.c part/*.o -lXm -lXmu -lXt -lXext -lX11 -ljpeg -lz -lm
