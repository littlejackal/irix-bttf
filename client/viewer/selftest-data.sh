#!/bin/sh
# Makes the known answers for selftest.c with other programs than the ones it tests. Needs python3, openssl and djpeg from jpeg-6b.
# usage: client/viewer/selftest-data.sh OUT JPEG_FILE DJPEG
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 littlejackal
set -eu
out=$1; mkdir -p "$out"; cp "$2" "$out/jpg"
python3 - "$out" <<'P'
import random, sys, zlib
o = sys.argv[1] + "/"; r = random.Random(1); words = [bytes(r.choices(range(97, 123), k=r.randint(2, 9))) for _ in range(3000)]
raw = b"".join(r.choice([lambda: b" ".join(r.choices(words, k=60)), lambda: r.randbytes(900), lambda: bytes([r.randrange(256)]) * r.randint(1, 5000),
    lambda: r.randbytes(r.randint(1, 9)) * r.randint(1, 400)])() for _ in range(2500))
open(o + "raw", "wb").write(raw)
for n, l, s in (("z1", 1, 0), ("z6", 6, 0), ("z9", 9, 0), ("zfixed", 6, zlib.Z_FIXED)):
    c = zlib.compressobj(l, zlib.DEFLATED, 15, 8, s); d = b""
    for i in range(0, len(raw), 40000): d += c.compress(raw[i:i+40000]) + c.flush(zlib.Z_SYNC_FLUSH)  # as the VNC server does
    open(o + n, "wb").write(d + c.flush())
P
# VNC's password check is DES with the bits of each password byte reversed.
key=$(python3 -c 'print("".join("%02x" % int(f"{b:08b}"[::-1], 2) for b in b"Test-pw1"))')
python3 -c 'import sys; sys.stdout.buffer.write(bytes(i * 17 for i in range(16)))' |
	openssl enc -des-ecb -nopad -K "$key" -provider legacy -provider default >"$out/auth"
"$3" -dct fast -nosmooth -ppm "$out/jpg" | python3 -c '
import sys
d = sys.stdin.buffer.read().split(b"\n", 3)[3]; o = bytearray(len(d) // 3 * 4)  # pad, blue, green, red
o[1::4], o[2::4], o[3::4] = d[2::3], d[1::3], d[0::3]; sys.stdout.buffer.write(o)' >"$out/jpg.raw"
ls -l "$out"
