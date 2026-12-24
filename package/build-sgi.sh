#!/bin/sh
# Build the SGI programs for the tester package. Runs on IRIX 6.5 with MIPSpro,
# in the folder that prepare.sh made. The results go to bin/, the logs to work/.
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 littlejackal
rm -rf bin work
mkdir bin work || exit 1

build() {       # NAME ABI XAW
	set -e
	mkdir bin/$1
	cp -r viewer work/$1
	(cd work/$1 && ABI="$2" XAW="$3" VIEWERS=tuned ./build-irix.sh)
	cp -r launcher work/$1/launcher
	(cd work/$1/launcher && make clean && make CFLAGS="$2 -O1")
	cp work/$1/vncviewer-tuned work/$1/launcher/chromium work/$1/launcher/chromium-settings bin/$1
	strip bin/$1/*
	echo "=== $1 is built"
}
# IRIX 6.5 keeps libXaw.so.1 for programs from older releases, which are not likely to have .so.2.
# Each in a shell of its own, at the same time.
(build n32-mips3 "-n32 -mips3" -lXaw) > work/n32-mips3.log 2>&1 &
(build o32-mips2 "-32 -mips2" /usr/lib/libXaw.so.1) > work/o32-mips2.log 2>&1 &
wait

for b in n32-mips3 o32-mips2; do
	tail -12 work/$b.log
	grep "=== $b is built" work/$b.log > /dev/null || { echo "$b failed: see work/$b.log"; exit 1; }
done
cp commit bin/commit
file bin/*/*
