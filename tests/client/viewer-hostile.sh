#!/bin/sh
# Lets a broken or hostile VNC server talk to the patched viewer, which must refuse without touching memory it shouldn't.
# usage: tests/client/viewer-hostile.sh BUILD     (BUILD made by client/viewer/fetch.sh; needs the image from tests/client/viewer-title.sh)
set -eu
build=$(cd "$1" && pwd)
docker run --rm -i --init --entrypoint sh -v "$build/tuned:/src:ro" viewer-title <<'S'
set -e
cp -r /src /tmp/src; cd /tmp/src/vncviewer
sed -i 's/out_color_space = JCS_RGB/out_color_space = JCS_EXT_RGBX/' tight.c
stats=; [ ! -f stats.c ] || stats=stats.c
gcc -std=gnu89 -fcommon -w -g -O1 -fsanitize=address -I../include -I../libvncauth -I. -o /tmp/viewer argsresources.c caps.c colour.c cursor.c \
	desktop.c dialogs.c fullscreen.c listen.c misc.c popup.c rfbproto.c selection.c shm.c sockets.c $stats tunnel.c vncviewer.c \
	../libvncauth/*.c -lXaw -lXmu -lXt -lXext -lX11 -ljpeg -lz
Xvnc :2 -SecurityTypes None -localhost -geometry 800x600 -depth 24 -pixelformat bgr888 >/dev/null 2>&1 & sleep 1
cat >/tmp/t.py <<'P'
import os, socket, struct, subprocess, sys, threading, time, zlib
W, H = 200, 100
def rect(x, y, w, h, enc, data=b""): return struct.pack(">BxHHHHHi", 0, 1, x, y, w, h, enc) + data
def size(w, h, screens=1, reason=0, status=0): return rect(reason, status, w, h, -308, bytes([screens, 0, 0, 0]) + struct.pack(">IHHHHI", 1, 0, 0, w, h, 0) * screens)
def compact(n): return bytes([n & 127 | 128, n >> 7 & 127 | 128, n >> 14])
def tight(x, y, w, h, raw, control=b"\0"):
    z = zlib.compress(raw); return rect(x, y, w, h, 7, control + compact(len(z)) + z)
def cut(length, data): return struct.pack(">BxxxI", 3, length) + data
fine = tight(0, 0, W, H, b"\1\2\3" * (W * H)) + rect(0, 0, 50, 50, 1, struct.pack(">HH", 150, 50)) + cut(5, b"hello")
# name: (what the server sends, screen size, length of its name, encodings to ask for, the viewer's answer; None: it carries on; True: so does it, with other messages in between)
tests = {
    "ordinary updates": (fine, (W, H), 4, "copyrect tight", None),
    "too many lines": (tight(0, 90, W, 10, b"\1\2\3" * (W * 5000)), (W, H), 4, "copyrect tight", "more lines"),
    "too many lines, in the last part": (tight(0, 0, W, 100, b"\1\2\3" * (W * 101)), (W, H), 4, "copyrect tight", "more lines"),
    "clipboard of 4 GB": (cut(0xffffffff, b"x" * 4000000), (W, H), 4, "copyrect tight", "Ignored text"),
    "clipboard of 2 MB, then more updates": (cut(2000000, b"x" * 2000000) + fine, (W, H), 4, "copyrect tight", None),
    "name of 4 GB": (b"x" * 4000000, (W, H), 0xffffffff, "copyrect tight", "name is too long"),
    "new name of 4 GB": (rect(0, 0, 0, 0, -307, struct.pack(">I", 0xffffffff) + b"x" * 4000000), (W, H), 4, "copyrect tight", "name is too long"),
    "copy from outside": (rect(0, 0, 100, 50, 1, struct.pack(">HH", 65000, 65000)), (W, H), 4, "copyrect tight", "outside the screen"),
    "encoding not asked for": (rect(0, 0, 50, 50, 4, struct.pack(">II", 1000000, 0) + b"x" * 8000000), (W, H), 4, "copyrect tight", "didn't ask"),
    "CoRRE with too many parts": (rect(0, 0, 50, 50, 4, struct.pack(">II", 1000000, 0) + b"x" * 8000000), (W, H), 4, "corre", "too many parts"),
    "wide gradient": (tight(0, 0, 8000, 9, b"\1\2\3" * 72000, b"\x40\x02"), (8000, 9), 4, "copyrect tight", "too wide"),
    "huge screen": (fine, (65535, 65535), 4, "copyrect tight", "screen size"),
    "size not asked for": (size(100, 50), (W, H), 4, "copyrect tight", "didn't ask"),
    "other sizes, and back": (size(100, 50) + size(900, 700, 255) + size(5, 5, 1, 1, 3) + size(W, H, 0) + fine, (W, H), 4, "into", True),
    "a part outside the new size": (size(100, 50) + tight(0, 0, W, H, b"\1\2\3" * (W * H)), (W, H), 4, "into", "too large"),
    "a new size after the picture": (fine + size(10, 10) + rect(0, 0, 10, 10, 1, struct.pack(">HH", 1, 0)), (W, H), 4, "into", "outside the screen"),
    "huge new size": (size(65535, 65535), (W, H), 4, "into", "screen size"),
    "no new size": (size(0, 0), (W, H), 4, "into", "screen size"),
    "huge pointer": (rect(0, 0, 40000, 40000, -240, b"x" * 6 + b"x" * 4000000), (W, H), 4, "copyrect tight", "too large"),
}
root = subprocess.run(["xwininfo", "-display", ":2", "-root"], stdout=subprocess.PIPE, text=True).stdout.split("Window id: ")[1].split()[0]
def run(name, n):
    data, size, length, encodings, answer = tests[name]
    into = ["-into", root] if encodings == "into" else []
    if into: encodings = "copyrect tight"
    s = socket.create_server(("127.0.0.1", 5950 + n))
    v = subprocess.Popen(["/tmp/viewer", "-xrm", "*useSharedMemory: False", "-x11cursor", "-encodings", encodings, *into, f"localhost::{5950 + n}"], stderr=subprocess.PIPE, stdout=subprocess.DEVNULL,
        env={"DISPLAY": ":2", "HOME": "/tmp", "PATH": "/usr/bin", "ASAN_OPTIONS": "detect_leaks=0"})
    s.settimeout(15); c, _ = s.accept(); c.settimeout(5)
    try:
        c.sendall(b"RFB 003.003\n"); c.recv(12, socket.MSG_WAITALL); c.sendall(struct.pack(">I", 1)); c.recv(1)
        c.sendall(struct.pack(">HH", *size) + struct.pack(">BBBBHHHBBBxxx", 32, 24, 0, 1, 255, 255, 255, 0, 8, 16) + struct.pack(">I", length) + b"test")
        time.sleep(1.5); c.setblocking(False); c.recv(100000); c.settimeout(5); c.sendall(data); time.sleep(1.5)
        c.setblocking(False); asked = c.recv(100000)
    except OSError: asked = b""
    # The viewer asks for more after each of the two updates in "fine", so that shows it handled both.
    if answer is True:  # Other messages come in between.
        alive = v.poll() is None and asked.endswith(struct.pack(">BBHHHH", 3, 1, 0, 0, W, H) * 2)
    else: alive = v.poll() is None and asked == struct.pack(">BBHHHH", 3, 1, 0, 0, W, H) * 2
    c.close(); s.close()
    try: err = v.communicate(timeout=10)[1].decode("latin1")
    except subprocess.TimeoutExpired: v.kill(); err = v.communicate()[1].decode("latin1") + "HUNG"
    ok = "AddressSanitizer" not in err and "HUNG" not in err and (alive if answer is None or answer is True else answer in err)
    results[name] = ok, [l for l in err.splitlines() if l.strip()][-1:] if "Sanitizer" not in err else [l for l in err.splitlines() if "ERROR" in l]
results = {}
threads = [threading.Thread(target=run, args=(t, i)) for i, t in enumerate(tests)]
for t in threads: t.start(); time.sleep(.2)
for t in threads: t.join()
for t in tests:
    ok, why = results.get(t, (False, "the test itself failed")); print("ok" if ok else "FAIL", t, "" if ok else why)
sys.exit(sum(not results.get(t, (0,))[0] for t in tests))
P
python3 /tmp/t.py
S
