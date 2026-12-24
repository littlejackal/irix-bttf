#!/bin/sh
# Make the testers' archives, which IRIX's own gunzip and tar can unpack too:
#   irix-bttf-sgi-VERSION.tar.gz      ready-to-run programs for the SGI
#   irix-bttf-docker-VERSION.tar.gz   what builds the container
#   irix-bttf-source-VERSION.tar.gz   the source of the SGI programs, which the GPL asks for
# usage: package/make-package.sh VERSION BIN DL OUT
# BIN is the bin folder that build-sgi.sh made on the SGI, DL the dl folder that prepare.sh made.
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 littlejackal
set -eu
here=$(cd "$(dirname "$0")" && pwd); root=$(dirname "$here")
version=$1; bin=$(cd "$2" && pwd); dl=$(cd "$3" && pwd); mkdir -p "$4"; out=$(cd "$4" && pwd)
commit=$("$here/commit")
case $commit in *+changes) echo "Commit your changes first, so that the package matches a commit" >&2; exit 1;; esac
[ "$(cat "$bin/commit")" = "$commit" ] || {
	echo "The SGI programs are from commit $(cat "$bin/commit"), but this is $commit" >&2; exit 1; }
sgi=irix-bttf-sgi-$version; docker=irix-bttf-docker-$version; source=irix-bttf-source-$version
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
cd "$t"; mkdir -p "$sgi/licences" "$docker/licences" "$docker/image/palettes" \
	"$source/licences" "$source/package" "$source/tests/display/fps" "$source/tests/native-viewer"
fill() { sed -e "s/@VERSION@/$version/g" -e "s/@SGI@/$sgi/g" -e "s/@DOCKER@/$docker/g" -e "s/@SOURCE@/$source/g" -e "s/@COMMIT@/$commit/g" "$1"; }

for l in "$sgi" "$docker" "$source"; do cp "$root/COPYING" "$l/licences/GPL-2.txt"; done
for l in "$sgi" "$source"; do
	tar xzOf "$dl/jpeg.tar.gz" jpeg-6b/README > "$l/licences/libjpeg.txt"
	tar xzOf "$dl/zlib.tar.gz" zlib-1.2.13/README > "$l/licences/zlib.txt"
done

fill "$here/README.sgi" > "$sgi/README"
fill "$here/licences/README.sgi" > "$sgi/licences/README"
cp -R "$bin/n32-mips3" "$bin/o32-mips2" "$here/machine-info" "$sgi/"
cp "$root/viewer/browser" "$sgi/n32-mips3/"; cp "$root/viewer/browser" "$sgi/o32-mips2/"
mkdir "$sgi/icon"; cp "$root/launcher/install-icon" "$root/launcher/chromium.ftr" "$root/launcher/chromium.fti" "$sgi/icon/"

fill "$here/README.docker" > "$docker/README"
fill "$here/licences/README.docker" > "$docker/licences/README"
cp "$here/licences/Apache-2.0.txt" "$docker/licences/"
cp "$root/tests/display/seccomp.json" "$here/run-browser" "$docker/"
for f in "$root"/docker/*; do [ -d "$f" ] || cp "$f" "$docker/image/"; done
cp -R "$root/docker/tigervnc" "$docker/image/"
cp "$root/docker/palettes/default.palette" "$docker/image/palettes/"

fill "$here/README.source" > "$source/README"
fill "$here/licences/README.source" > "$source/licences/README"
cp -R "$root/viewer" "$root/launcher" "$source/"
cp "$here/prepare.sh" "$here/build-sgi.sh" "$here/commit" "$here/machine-info" "$source/package/"
echo "$commit" > "$source/package/commit-id"
cp -R "$dl" "$source/dl"
cp "$root/tests/display/fps/fps.c" "$source/tests/display/fps/"
cp "$root/tests/native-viewer/pcpu.c" "$root/tests/native-viewer/win.sh" "$source/tests/native-viewer/"

find . -name .DS_Store -delete
# Nothing about the machines it was made and tested on. PRIVATE holds more words to look for.
# 192.168.1.20 is the README's example.
words="(^|[^0-9.])(10\.[0-9]+|172\.(1[6-9]|2[0-9]|3[01])|192\.168)\.[0-9]+\.[0-9]+|/Users/|/usr/people/|BEGIN [A-Z ]*PRIVATE KEY${PRIVATE:+|$PRIVATE}"
find . -type f ! -path '*/dl/*' > files
while read -r f; do
	if LC_ALL=C sed 's/192\.168\.1\.20//g' "$f" | LC_ALL=C grep -a -i -q -E "$words"; then echo "$f"; fi
done < files > found
if [ -s found ]; then cat found; echo "These files hold a private name or address" >&2; exit 1; fi
if grep -r -E -e '--no-sandbox|--privileged' "$docker"; then echo "Never use these options" >&2; exit 1; fi
for f in */README */licences/README; do
	if LC_ALL=C grep -n '[^ -~]' "$f" || awk 'length > 79' "$f" | grep . || grep '@[A-Z]*@' "$f"; then
		echo "$f must be plain ASCII, at most 79 wide and filled in" >&2; exit 1; fi
done

# Plain ustar headers, because IRIX's tar knows nothing newer, and no trace of who made it.
cat > pack.py <<'P'
import gzip, sys, tarfile, time
now = int(time.time())
def clean(i):
    i.uid = i.gid = 0; i.uname = i.gname = ""; i.mtime = now
    i.mode = 0o755 if i.isdir() or i.mode & 0o100 else 0o644
    assert (i.isdir() or i.isreg()) and len(i.name) < 100, i.name
    return i
for name in sys.argv[2:]:
    with open(f"{sys.argv[1]}/{name}.tar.gz", "wb") as f, gzip.GzipFile("", "wb", 9, f, mtime=0) as z, \
            tarfile.open(fileobj=z, mode="w", format=tarfile.USTAR_FORMAT) as t:
        t.add(name, name, filter=clean)
P
python3 -I pack.py "$out" "$sgi" "$docker" "$source"
cd "$out" && shasum -a 256 "$sgi.tar.gz" "$docker.tar.gz" "$source.tar.gz" | tee SHA256SUMS && ls -l
