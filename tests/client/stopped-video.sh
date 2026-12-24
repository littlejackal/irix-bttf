#!/bin/sh
# Checks without an SGI that a video turns exact each time it stops, by stopping it many times with several viewers.
# A high frame rate makes the moment that once went wrong much more likely.
# usage: tests/client/stopped-video.sh BUILD [XTIGERVNC]     (BUILD made by client/viewer/fetch.sh; needs the image from tests/client/viewer-title.sh)
set -eu
build=$(cd "$1" && pwd); server=${2:+-v $(realpath "$2"):/usr/bin/Xtigervnc:ro}; cd "$(dirname "$0")/../.."
# shellcheck disable=SC2086
docker run --rm -i --init --shm-size=1g --entrypoint sh --security-opt seccomp="$PWD/server/seccomp.json" --security-opt no-new-privileges \
	$server -v "$build/tuned:/src:ro" -v "$PWD/tests/speed/viewer/video.html:/video.html:ro" viewer-title <<'S'
set -e
cp -r /src /tmp/src; cd /tmp/src/vncviewer
sed -i 's/out_color_space = JCS_RGB/out_color_space = JCS_EXT_RGBX/' tight.c
gcc -std=gnu89 -fcommon -w -O2 -I../include -I../libvncauth -I. -o /tmp/viewer argsresources.c caps.c colour.c cursor.c \
	desktop.c dialogs.c fullscreen.c listen.c misc.c popup.c rfbproto.c selection.c shm.c sockets.c tunnel.c vncviewer.c ../libvncauth/*.c \
	-DMITSHM -lXaw -lXmu -lXt -lXext -lX11 -ljpeg -lz
cat >/tmp/clip.js <<'J'
// Plays and stops again and again. Something small keeps changing for a bit after each stop: the server once lost the exact
// copy when that ended just before a new frame was due. Then nothing may change, as any change also repairs a blurry picture.
const dot = document.body.appendChild(document.createElement("div")), sleep = ms => new Promise(r => setTimeout(r, ms));
dot.style = "position:absolute;left:20px;top:20px;width:10px;height:10px";
v.autoplay = false; document.title = "loading";
(async () => {
	for (let n = 1; ; n++) {
		const from = v.getVideoPlaybackQuality().totalVideoFrames, start = Date.now();
		await v.play();
		while (v.getVideoPlaybackQuality().totalVideoFrames < from + 15) {
			if (v.error || Date.now() > start + 15000) throw 0;
			await sleep(10);
		}
		v.pause(); document.title = "stop " + n;
		const end = Date.now() + 900 + Math.random() * 100;
		while (Date.now() < end) { dot.style.background = dot.style.background == "red" ? "blue" : "red"; await sleep(15); }
		await sleep(2200);
	}
})().catch(() => document.title = "clip failed");
J
# The clip's own script would change the title.
{ sed 's/<script>.*//' /video.html; echo '<script>'; cat /tmp/clip.js; echo '</script>'; } >/tmp/clip.html
Xvnc :1 -geometry 1000x700 -depth 24 -SecurityTypes None -localhost -AlwaysShared -FrameRate 400 -CompareFB 1 >/dev/null 2>&1 &
sleep 1; DISPLAY=:1 openbox >/dev/null 2>&1 &
DISPLAY=:1 chromium --no-first-run --password-store=basic --disable-gpu --start-maximized --user-data-dir=/tmp/p about:blank >/dev/null 2>&1 &
sleep 5
for n in 2 3 4 5 6 7; do
	Xvnc :$n -geometry 1000x700 -depth 24 -pixelformat bgr888 -SecurityTypes None -localhost >/dev/null 2>&1 &
	sleep .5; DISPLAY=:$n /tmp/viewer -x11cursor -compresslevel 1 -encodings "copyrect tight" -quality 2 -geometry +0+0 localhost:1 >/dev/null 2>&1 &
done
sleep 1; python3 - <<'P'
import subprocess, sys, time
from Xlib import X, display
D = {n: display.Display(":%d" % n).screen().root for n in range(1, 8)}
def grab(n):
    data = bytearray(D[n].get_image(0, 0, 1000, 640, X.ZPixmap, 0xffffffff).data)
    if n > 1: data[0::4], data[2::4] = data[2::4], data[0::4]  # BGR to RGB
    data[3::4] = bytes(len(data) // 4); return data
def do(*a): subprocess.run(["xdotool", *a], env={"DISPLAY": ":1", "PATH": "/usr/bin"}, check=True)
def title():
    r = subprocess.run(["xdotool", "getactivewindow", "getwindowname"], env={"DISPLAY": ":1", "PATH": "/usr/bin"}, capture_output=True, text=True)
    return r.stdout.strip()
def until(text):
    end = time.time() + 20
    while text not in title():
        if "clip failed" in title() or time.time() > end: sys.exit(f"FAIL the video didn't play and stop: {title()}")
        time.sleep(.1)
do("key", "ctrl+l"); do("type", "--delay", "5", "file:///tmp/clip.html"); do("key", "Return")
blurry = seen = 0
for stop in range(1, 21):
    until("stop %d " % stop); time.sleep(2)
    want, *shown = [grab(n) for n in range(1, 8)]
    for got in shown:
        seen += 1  # pointers may differ
        blurry += want != got and sum(want[i:i+4] != got[i:i+4] for i in range(0, len(want), 4)) > 2000
print("FAIL" if blurry else "ok", f"video still blurry {blurry} times out of {seen}")
sys.exit(blurry > 0)
P
S
