#!/bin/sh
# Checks without an SGI that the viewer shows the right picture on displays from 8 to 24 bits, at rest and
# after scrolling and a video.
# usage: tests/client/viewer-displays.sh BUILD [XTIGERVNC]     (BUILD made by client/viewer/fetch.sh; needs the image from tests/client/viewer-title.sh)
set -eu
build=$(cd "$1" && pwd); server=${2:+-v $(realpath "$2"):/usr/bin/Xtigervnc:ro}; cd "$(dirname "$0")/../.."
docker build -q -t viewer-displays - <<'D' >/dev/null
FROM viewer-title
USER root
RUN apt-get update && apt-get install -y --no-install-recommends xvfb python3-pil && rm -rf /var/lib/apt/lists/*
USER browser
D
# shellcheck disable=SC2086
docker run --rm -i --init --shm-size=1g --entrypoint sh --security-opt seccomp="$PWD/server/seccomp.json" --security-opt no-new-privileges \
	$server -v "$build/tuned:/src:ro" -v "$PWD/tests/speed/viewer/video.html:/video.html:ro" viewer-displays <<'S'
set -e
cp -r /src /tmp/src; cd /tmp/src/vncviewer
sed -i 's/out_color_space = JCS_RGB/out_color_space = JCS_EXT_RGBX/' tight.c
gcc -std=gnu89 -fcommon -w -O2 -I../include -I../libvncauth -I. -o /tmp/viewer argsresources.c caps.c colour.c cursor.c \
	desktop.c dialogs.c fullscreen.c listen.c misc.c popup.c rfbproto.c selection.c shm.c sockets.c tunnel.c vncviewer.c ../libvncauth/*.c \
	-DMITSHM -lXaw -lXmu -lXt -lXext -lX11 -ljpeg -lz
cat >/tmp/text.html <<'P'
<title>text</title><body style="margin:0;font:16px sans-serif"><div style="background:#aaa;padding:20px">Text on a plain grey</div><script>
for(let i=0;i<120;i++)document.write(`<div style="height:60px;background:hsl(${i*37},60%,${30+i%5*15}%)">Line ${i} on a colour</div><p>Line ${i} on white, with a <a href=#>link</a></p><div style="height:50px;background:linear-gradient(90deg,#000,hsl(${i*53},90%,50%),#fff)"></div>`)</script>
P
sed 's/<script>/<script>setTimeout(()=>v.pause(),9000);/' /video.html >/tmp/clip.html
Xvnc :1 -geometry 1000x700 -depth 24 -SecurityTypes None -localhost -AlwaysShared -FrameRate 60 -CompareFB 1 >/dev/null 2>&1 &
sleep 1; DISPLAY=:1 openbox >/dev/null 2>&1 &
DISPLAY=:1 chromium --no-first-run --password-store=basic --disable-gpu --start-maximized --user-data-dir=/tmp/p file:///tmp/text.html >/dev/null 2>&1 &
sleep 5
cat >/tmp/check.py <<'P'
import subprocess as S, sys, time
from PIL import Image, ImageChops, ImageFilter
from Xlib import X, display

# name, depth, Xvfb options, colour cells taken by other programs, worst mean colour error allowed
MODES = [("24-bit", 24, [], 0, 0.1), ("16-bit", 16, [], 0, 1), ("15-bit", 15, [], 0, 1), ("12-bit", 12, ["-pixdepths", "12"], 0, 2),
         ("8-bit colormap", 8, ["-cc", "3"], 0, 3), ("8-bit colormap, all taken", 8, ["-cc", "3", "-extension", "RENDER"], 400, 3),
         ("8-bit fixed", 8, ["-cc", "4"], 0, 3)]
env = lambda d: {"DISPLAY": d, "PATH": "/usr/bin:/bin"}
def run(d, *a): S.run(a, env=env(d), check=True)
def go(url): run(":1", "xdotool", "key", "ctrl+l"); run(":1", "xdotool", "type", "--delay", "5", url); run(":1", "xdotool", "key", "Return")
def wheel(n, b):
    run(":1", "xdotool", "mousemove", "500", "400")
    for _ in range(n): run(":1", "xdotool", "click", str(b)); time.sleep(.06)
def shot(d):
    w = S.run(["xdotool", "search", "--onlyvisible", "--class", "Vncviewer"], env=env(d), stdout=-1, text=True).stdout.split()
    w = "root" if d == ":1" or not w else w[0]  # the window's own colormap may differ from the root's
    p = S.run(["import", "-window", w, "-depth", "8", "ppm:-"], env=env(d), stdout=-1, check=True).stdout
    open("/tmp/s.ppm", "wb").write(p); return Image.open("/tmp/s.ppm").convert("RGB").crop((0, 0, 1000, 640))
def viewer(d):
    # Only watching, as a viewer that closes would move the browser's pointer into the others' pictures.
    return S.Popen(["/tmp/viewer", "-viewonly", "-x11cursor", "-compresslevel", "1", "-encodings", "copyrect tight", "-quality", "2", "-geometry", "+0+0",
                    "localhost:1"], env=env(d), stdout=-3, stderr=open("/tmp/v" + d, "w"))
def blur(i): return i.filter(ImageFilter.BoxBlur(4)).crop((10, 10, 990, 630))
def flat(i, least):
    r, g, b = i.split()
    return ImageChops.lighter(ImageChops.lighter(r, g), b).point(lambda p: 255 if p > least else 0)
def count(i, least): return flat(i, least).histogram()[255]
def changes(i): return flat(ImageChops.difference(i.crop((0, 0, 1000, 636)), i.crop((0, 4, 1000, 640))), 0)
tests, bad = [], 0
def check(ok, text):
    global bad; print("ok" if ok else "FAIL", text, flush=True); bad += not ok
for n, (name, depth, opts, taken, limit) in enumerate(MODES):
    d = ":%d" % (10 + n)
    x = S.Popen(["Xvfb", d, "-screen", "0", "1000x700x%d" % depth, "-nolisten", "tcp"] + opts, stdout=-3, stderr=open("/tmp/x" + d, "w")); time.sleep(.5)
    if x.poll() is not None:
        if depth == 12: print("skipped", name + ": Xvfb has no such display")
        else: check(False, name + ": the virtual display didn't start")
        continue
    keep = display.Display(d); cm = keep.screen().default_colormap
    for i in range(taken):
        try: cm.alloc_color(i * 160, i * 7919 % 65536, i * 104729 % 65536)
        except Exception: pass
    if taken: S.Popen(["openbox"], env=env(d), stdout=-3, stderr=-3)  # it installs the viewer's own colormap
    tests.append([name, d, limit, viewer(d), keep])
time.sleep(2)
def step(what):
    shot_of_browser = shot(":1"); src = blur(shot_of_browser)
    seen = {t[1]: shot(t[1]) for t in tests}
    for t in tests: t[3].terminate(); t[3].wait()
    time.sleep(.5)
    for t in tests: t[3] = viewer(t[1])
    time.sleep(2)
    for name, d, limit, v, _ in tests:
        fresh = shot(d); h = ImageChops.difference(src, blur(seen[d])).convert("L").histogram()
        err = sum(i * c for i, c in enumerate(h)) / sum(h)
        # Dots can move with the page, so below 24 bits compare squares of 8 pixels, which hold whole patterns.
        size = 1 if name == "24-bit" else 8
        diff = count(ImageChops.difference(seen[d].reduce(size), fresh.reduce(size)), 0 if size == 1 else 40)
        # Equal colours 4 rows apart have equal dots, unless there is a seam between them.
        seams = ImageChops.subtract(changes(seen[d]), changes(shot_of_browser)).histogram()[255]
        check(v.poll() is None and err <= limit and diff <= (200 if size == 1 else 10) and (size == 1 or seams <= 250),
              f"{what}, {name}: colour error {err:.2f}, {diff} {'pixels' if size == 1 else 'squares'} differ from a fresh picture, {seams} pixels at seams")
step("at rest")
wheel(40, 5); wheel(15, 4); time.sleep(2)
# Below the part that is compared: a viewer that has just started doesn't show the browser's pointer yet.
run(":1", "xdotool", "mousemove", "500", "690"); time.sleep(1); step("after scrolling")
go("file:///tmp/clip.html"); time.sleep(5); a = shot(":1"); one = {t[1]: shot(t[1]) for t in tests}; time.sleep(9)
check(ImageChops.difference(a, shot(":1")).getbbox() is not None, "the video played"); step("after a video")
for t in tests: print(t[0] + ":", open("/tmp/v" + t[1]).read().split("Display: ")[1].split("\n")[0])
for t in tests: one[t[1]].save("/tmp/during%s.png" % t[1])
sys.exit(bad)
P
python3 /tmp/check.py
S
