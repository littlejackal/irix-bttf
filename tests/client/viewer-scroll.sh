#!/bin/sh
# Checks without an SGI that the picture stays exact through fast random scrolling, while other windows move over it.
# The viewer lets X move the picture, and X can't move what is covered.
# usage: [TURNS=N] tests/client/viewer-scroll.sh BUILD [XTIGERVNC]     (BUILD made by client/viewer/fetch.sh; needs the image from tests/client/viewer-title.sh)
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 littlejackal
set -eu
build=$(cd "$1" && pwd); server=${2:+-v $(realpath "$2"):/usr/bin/Xtigervnc:ro}; cd "$(dirname "$0")/../.."
# shellcheck disable=SC2086
docker run --rm -i --init --shm-size=1g --entrypoint sh -e TURNS --security-opt seccomp="$PWD/server/seccomp.json" --security-opt no-new-privileges \
	$server -v "$build/tuned:/src:ro" viewer-title <<'S'
set -e
cp -r /src /tmp/src; cd /tmp/src/vncviewer
sed -i 's/out_color_space = JCS_RGB/out_color_space = JCS_EXT_RGBX/' tight.c
gcc -std=gnu89 -fcommon -w -O2 -I../include -I../libvncauth -I. -o /tmp/viewer argsresources.c caps.c colour.c cursor.c \
	desktop.c dialogs.c fullscreen.c listen.c misc.c popup.c rfbproto.c selection.c shm.c sockets.c tunnel.c vncviewer.c ../libvncauth/*.c \
	-DMITSHM -lXaw -lXmu -lXt -lXext -lX11 -ljpeg -lz
python3 - <<'P'
import random
random.seed(1)
words = "the picture of every line has to be right after it moved up or down again".split()
with open("/tmp/page.html", "w") as f:
    f.write("<title>page</title><body style='font:15px serif'>")
    for n in range(900):
        f.write(f"<p style='margin:3px;background:#{random.randrange(0xc00000, 0xffffff):06x}'>{n} " + " ".join(random.choices(words, k=18)))
P
Xvnc :1 -geometry 1000x700 -depth 24 -SecurityTypes None -localhost -AlwaysShared -FrameRate 60 -CompareFB 1 >/dev/null 2>&1 &
sleep 1; DISPLAY=:1 openbox >/dev/null 2>&1 &
DISPLAY=:1 chromium --no-first-run --password-store=basic --disable-gpu --start-maximized --user-data-dir=/tmp/p file:///tmp/page.html >/dev/null 2>&1 &
sleep 5
# A slow connection, so that the page scrolls on before a lost part comes back.
cat > /tmp/slow.py <<'P'
import queue, socket, threading, time
def carry(a, b):
    q = queue.Queue()
    def give():
        while True:
            at, data = q.get()
            time.sleep(max(0, at - time.time()))
            b.sendall(data)
    threading.Thread(target=give, daemon=True).start()
    while data := a.recv(65536):
        q.put((time.time() + 0.04, data))
s = socket.create_server(("127.0.0.1", 5950))
while True:
    a = s.accept()[0]; b = socket.create_connection(("127.0.0.1", 5901))
    for x, y in ((a, b), (b, a)): threading.Thread(target=carry, args=(x, y), daemon=True).start()
P
python3 /tmp/slow.py & sleep .5
# Without backing store, as on many SGIs, so covered parts are lost.
for n in 2 3 4 5; do
	Xvnc :$n -bs -geometry 1000x700 -depth 24 -pixelformat bgr888 -SecurityTypes None -localhost >/dev/null 2>&1 &
	sleep .5; [ $n = 4 ] && how=-nojpeg || how="-quality 2"
	[ $n = 5 ] && shm=False || shm=True
	[ $n = 2 ] && to=localhost:1 || to=localhost::5950
	DISPLAY=:$n /tmp/viewer -xrm "*useSharedMemory: $shm" -x11cursor -compresslevel 1 -encodings "copyrect tight" $how -geometry +0+0 $to >/tmp/v$n.log 2>&1 &
done
sleep 2; grep -c "shared memory" /tmp/v?.log || true; python3 -u - ${TURNS:-14} <<'P'
import random, sys, time
from Xlib import X, display
from Xlib.ext import xtest
random.seed()
D = {n: display.Display(f":{n}") for n in range(1, 6)}
def grab(n):
    data = bytearray(D[n].screen().root.get_image(0, 30, 1000, 670, X.ZPixmap, 0xffffffff).data)
    if n > 1: data[0::4], data[2::4] = data[2::4], data[0::4]  # BGR to RGB
    data[3::4] = bytes(len(data) // 4); return data
covers = {}  # none on display 2
for n in (3, 4, 5):
    s = D[n].screen()
    covers[n] = [s.root.create_window(0, 0, w, h, 0, s.root_depth, background_pixel=0xff00ff, override_redirect=True)
                 for w, h in ((260, 180), (90, 420), (500, 30))]
wrong = moved = 0
last = None
for turn in range(int(sys.argv[1])):
    for c in covers.values():
        for w in c: w.map()
    end = time.time() + 1.5
    down = 0
    while time.time() < end:
        b = random.choice((4, 5, 5))
        xtest.fake_input(D[1], X.MotionNotify, x=500, y=400)  # a viewer parks it when a cover takes the pointer
        for _ in range(random.randrange(1, 5)):
            xtest.fake_input(D[1], X.ButtonPress, b); xtest.fake_input(D[1], X.ButtonRelease, b)
        D[1].sync()
        for n, c in covers.items():
            w = random.choice(c); w.configure(x=random.randrange(-50, 900), y=random.randrange(60, 650)); D[n].sync()
        time.sleep(random.random() * 0.03)
    for n, c in covers.items():
        for w in c: w.unmap()
        D[n].sync()
    xtest.fake_input(D[1], X.MotionNotify, x=999, y=0); D[1].sync()  # out of the picture that is compared
    time.sleep(2)
    want = grab(1)
    moved += want != last; last = want
    for n in range(2, 6):
        got = grab(n)
        bad = sum(want[i:i+4] != got[i:i+4] for i in range(0, len(want), 4)) if got != want else 0
        if bad:
            at = [i // 4 for i in range(0, len(want), 4) if want[i:i+4] != got[i:i+4]]
            xs, ys = [i % 1000 for i in at], [i // 1000 for i in at]
            print(f"  turn {turn}, viewer {n}: {bad} wrong pixels in {min(xs)},{min(ys)} to {max(xs)},{max(ys)}")
        wrong += bad > 0
turns = turn + 1
print("ok" if moved > turns * 0.7 else "FAIL", f"the page scrolled in {moved} of {turns} turns")
print("FAIL" if wrong else "ok", f"the picture was wrong {wrong} times out of {turns * 4}")
sys.exit(wrong > 0 or moved <= turns * 0.7)
P
S
