#!/bin/sh
# Lay out what the SGI needs to build the tester package's programs.
# usage: package/prepare.sh BUILD [VERSION]     then copy BUILD to the SGI and run ./build-sgi.sh there
# Give VERSION for a release, such as 0.5.0. The client shows it in Help > Product Information.
# Needs a C compiler, python3 and openssl, for the self-test's known answers.
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 littlejackal
set -eu
here=$(cd "$(dirname "$0")" && pwd); root=$(dirname "$here")
mkdir "$1"; build=$(cd "$1" && pwd)
"$here/commit" > "$build/commit"
if [ $# -gt 1 ]; then version=$2; elif [ -f "$here/version-id" ]; then version=$(cat "$here/version-id"); else version="development version"; fi
echo "$version" > "$build/version"
# The source archive has the originals with it.
if [ -d "$root/dl" ]; then mkdir "$build/viewer"; cp -R "$root/dl" "$build/viewer/dl"; fi
"$root/client/viewer/fetch.sh" "$build/viewer"
mv "$build/viewer/dl" "$build/dl"
mkdir "$build/client"; cp "$root"/client/*.[ch] "$root/client/Makefile" "$build/client/"
sed -e "s/^\(#define VERSION\).*/\1 \"$version\"/" \
	-e "s/^\(#define COMMIT\).*/\1 \"$(sed 's/^\([0-9a-f]\{10\}\)[0-9a-f]*/\1/' "$build/commit")\"/" \
	"$root/client/version.h" > "$build/client/version.h"
cp "$here/build-sgi.sh" "$build"

# The known answers come from an unpatched djpeg, built here.
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
tar xzf "$build/dl/jpeg.tar.gz" -C "$t"
(cd "$t/jpeg-6b" && cat > jconfig.h <<'C'
#define HAVE_PROTOTYPES
#define HAVE_UNSIGNED_CHAR
#define HAVE_UNSIGNED_SHORT
#define HAVE_STDDEF_H
#define HAVE_STDLIB_H
#define BMP_SUPPORTED
#define GIF_SUPPORTED
#define PPM_SUPPORTED
#define TARGA_SUPPORTED
C
cc -w -std=gnu89 -O1 -o djpeg djpeg.c cdjpeg.c rdcolmap.c wrbmp.c wrgif.c wrppm.c wrrle.c wrtarga.c jcomapi.c jutils.c \
	jerror.c jmemmgr.c jmemnobs.c jdapimin.c jdapistd.c jdatasrc.c jdmaster.c jdinput.c jdmarker.c jdhuff.c jdphuff.c \
	jdmainct.c jdcoefct.c jdpostct.c jddctmgr.c jidctfst.c jidctflt.c jidctint.c jidctred.c jdsample.c jdcolor.c \
	jquant1.c jquant2.c jdmerge.c)
"$root/client/viewer/selftest-data.sh" "$build/viewer/selftest-data" "$t/jpeg-6b/testimg.jpg" "$t/jpeg-6b/djpeg"
echo "Ready: $build, $version, from commit $(cat "$build/commit")"
