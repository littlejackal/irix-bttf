#!/bin/sh
# Build the SGI programs for the tester package. Runs on IRIX 6.5 with MIPSpro,
# in the folder that prepare.sh made. The results go to bin/, the logs to work/.
# usage: ./build-sgi.sh [n32-mips3|o32-mips2]    without a name, both, as a release needs
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 littlejackal
wanted=${*:-"n32-mips3 o32-mips2"}
rm -rf bin work
mkdir bin work || exit 1

build() {       # NAME ABI XAW
	set -e
	mkdir bin/$1
	cp -r viewer work/$1
	(cd work/$1 && ABI="$2" XAW="$3" ./build-irix.sh)
	cp -r client work/$1/client
	(cd work/$1/client && make clean && make CFLAGS="$2 -O1" VIEWER=..)
	cp work/$1/client/bttf bin/$1
	strip bin/$1/*
	echo "=== $1 is built"
}
# IRIX 6.5 keeps libXaw.so.1 for programs from older releases, which are not likely to have .so.2.
# Each in a shell of its own, at the same time.
for b in $wanted; do
	case $b in
	n32-mips3) (build $b "-n32 -mips3" -lXaw) > work/$b.log 2>&1 & ;;
	o32-mips2) (build $b "-32 -mips2" /usr/lib/libXaw.so.1) > work/$b.log 2>&1 & ;;
	*) echo "There is no build $b."; exit 1 ;;
	esac
done
wait

for b in $wanted; do
	tail -12 work/$b.log
	grep "=== $b is built" work/$b.log > /dev/null || { echo "$b failed: see work/$b.log"; exit 1; }
done
cp commit version bin
file bin/*/*
