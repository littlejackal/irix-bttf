#!/bin/sh
# Make the testers' archives, which IRIX's own gunzip and tar can unpack too:
#   bttf-client-VERSION.tar.gz          the client: ready-to-run programs for the SGI
#   bttf-server-VERSION.tar.gz          the server: what starts the container
#   bttf-server.sh                      the script from it alone, which needs no other file
#   bttf-client-source-VERSION.tar.gz   the client's source, which the GPL asks for
# usage: package/make-package.sh VERSION OUT [BIN]     without BIN, only the server's
# BIN is the bin folder that build-sgi.sh made on the SGI.
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 littlejackal
set -eu
here=$(cd "$(dirname "$0")" && pwd); root=$(dirname "$here")
version=$1; mkdir -p "$2"; out=$(cd "$2" && pwd)
if [ $# = 3 ]; then bin=$(cd "$3" && pwd); else bin=; fi
commit=$("$here/commit")
case $commit in *+changes) echo "Commit your changes first, so that the package matches a commit" >&2; exit 1;; esac
[ -z "$bin" ] || [ "$(cat "$bin/commit")" = "$commit" ] || {
	echo "The SGI programs are from commit $(cat "$bin/commit"), but this is $commit" >&2; exit 1; }
[ -z "$bin" ] || [ "$(cat "$bin/version")" = "$version" ] || {
	echo "The SGI programs say $(cat "$bin/version"), not $version: run prepare.sh BUILD $version and build again" >&2; exit 1; }
client=bttf-client-$version; server=bttf-server-$version; source=bttf-client-source-$version
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
cd "$t"; mkdir -p "$server/licences"
fill() { sed -e "s/@VERSION@/$version/g" -e "s/@CLIENT@/$client/g" -e "s/@SERVER@/$server/g" -e "s/@SOURCE@/$source/g" -e "s/@COMMIT@/$commit/g" "$1"; }

cp "$root/COPYING" "$server/licences/GPL-2.txt"
fill "$here/README.server" > "$server/README"
fill "$here/licences/README.server" > "$server/licences/README"
cp "$here/licences/Apache-2.0.txt" "$server/licences/"
cp "$root/server/compose.yaml" "$root/server/seccomp.json" "$server/"
awk -v profile="$root/server/seccomp.json" '
/^seccomp\(\) / {
	print "# This profile is from Playwright, by Microsoft, under the Apache License 2.0:"
	print "# https://www.apache.org/licenses/LICENSE-2.0"
	print "seccomp() { cat <<\047PROFILE\047"
	while ((getline line < profile) > 0) print line
	print "PROFILE"; print "}"; done = 1; next }
{ print }
END { exit !done }' "$root/server/bttf-server.sh" > "$server/bttf-server.sh"
chmod 755 "$server/bttf-server.sh"; sh -n "$server/bttf-server.sh"

if [ -n "$bin" ]; then
mkdir -p "$client/licences" "$source/licences" "$source/package" "$source/tests/speed/display/fps" "$source/tests/speed/viewer"
for l in "$client" "$source"; do
	cp "$root/COPYING" "$l/licences/GPL-2.txt"
	cp "$root/client/viewer/jpeg-6b/README" "$l/licences/libjpeg.txt"
	cp "$root/client/viewer/zlib-1.2.13/README" "$l/licences/zlib.txt"
	cp "$here/licences/mips-pseudo-simd.txt" "$l/licences/"
	cp "$root/server/secure/monocypher/LICENCE.md" "$l/licences/monocypher.txt"
done

fill "$here/README.client" > "$client/README"
fill "$here/licences/README.client" > "$client/licences/README"
cp -R "$bin/n32-mips3" "$bin/o32-mips2" "$here/machine-info" "$here/measure" "$client/"
mkdir "$client/icon"; cp "$root/client/icon/install-icon" "$root/client/icon/bttf.ftr" "$root/client/icon/bttf.fti" "$client/icon/"

fill "$here/README.source" > "$source/README"
fill "$here/licences/README.source" > "$source/licences/README"
cp -R "$root/client" "$source/"
mkdir "$source/server"; cp -R "$root/server/secure" "$source/server/"
cp "$here/prepare.sh" "$here/build-sgi.sh" "$here/commit" "$here/machine-info" "$here/measure" "$source/package/"
echo "$commit" > "$source/package/commit-id"
echo "$version" > "$source/package/version-id"
cp "$root/tests/speed/display/fps/fps.c" "$source/tests/speed/display/fps/"
cp "$root/tests/speed/viewer/pcpu.c" "$root/tests/speed/viewer/win.sh" "$source/tests/speed/viewer/"
fi

find . -name .DS_Store -delete
# Nothing about the machines it was made and tested on. PRIVATE holds more words to look for.
# 192.168.1.20 is the README's example.
# libjpeg and zlib are unchanged, and the data in a sample picture looks like an address.
words="(^|[^0-9.])(10\.[0-9]+|172\.(1[6-9]|2[0-9]|3[01])|192\.168)\.[0-9]+\.[0-9]+|/Users/|/usr/people/|BEGIN [A-Z ]*PRIVATE KEY${PRIVATE:+|$PRIVATE}"
find . -type f ! -path '*/viewer/jpeg-6b/*' ! -path '*/viewer/zlib-1.2.13/*' > files
while read -r f; do
	if LC_ALL=C sed 's/192\.168\.1\.20//g' "$f" | LC_ALL=C grep -a -i -q -E "$words"; then echo "$f"; fi
done < files > found
if [ -s found ]; then cat found; echo "These files hold a private name or address" >&2; exit 1; fi
if grep -r -E -e '--no-sandbox|--privileged' "$server"; then echo "Never use these options" >&2; exit 1; fi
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
set -- *-"$version"
python3 -I pack.py "$out" "$@"
cp "$server/bttf-server.sh" "$out/"
cd "$out" && { for f; do shasum -a 256 "$f.tar.gz"; done; shasum -a 256 bttf-server.sh; } | tee SHA256SUMS && ls -l
