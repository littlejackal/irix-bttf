#!/bin/bash
# Measures scrolling and video on virtual displays, without an SGI, and checks that the picture ends up exact.
# usage: tests/speed/viewer/virtual.sh BUILD [scroll|video] [MBIT] [XVNC_OPTION...]
# BUILD is made by client/viewer/fetch.sh. Needs root (for the speed cap) and the viewer-title image from tests/client/viewer-title.sh.
# Set EXACT=1 to turn JPEG off in the viewer, PAGE=URL to scroll another page.
set -eu
build=$(cd "$1" && pwd); test=${2:-scroll}; mbit=${3:-}; shift $(($# < 3 ? $# : 3)); cd "$(dirname "$0")/../../.."
name=nvvirtual$$
trap 'docker rm -f $name >/dev/null' EXIT
docker run -d --name $name --init --shm-size=1g --entrypoint sleep --security-opt seccomp="$PWD/server/seccomp.json" \
	--security-opt no-new-privileges -v "$build/tuned:/src:ro" viewer-title 600 >/dev/null
[ -z "$mbit" ] || nsenter -t "$(docker inspect -f '{{.State.Pid}}' $name)" -n tc qdisc add dev lo root tbf rate "${mbit}mbit" burst 128k latency 50ms
docker exec -i -e TEST="$test" -e EXACT="${EXACT:-}" -e PAGE="${PAGE:-https://en.wikipedia.org/wiki/Silicon_Graphics}" $name bash -s -- "$@" <<'S'
set -e
cp -r /src /tmp/src; cd /tmp/src/vncviewer
# The SGI's libjpeg is built for its pixels. libjpeg-turbo has a name for the ones used here.
sed -i 's/out_color_space = JCS_RGB/out_color_space = JCS_EXT_RGBX/' tight.c
gcc -std=gnu89 -fcommon -w -O2 -I../include -I../libvncauth -I. -o /tmp/viewer argsresources.c caps.c colour.c cursor.c \
	desktop.c dialogs.c fullscreen.c listen.c misc.c popup.c rfbproto.c selection.c shm.c sockets.c tunnel.c vncviewer.c ../libvncauth/*.c \
	-DMITSHM -lXaw -lXmu -lXt -lXext -lX11 -ljpeg -lz
set +e; cd /tmp
Xvnc :1 -geometry 1280x960 -depth 24 -SecurityTypes None -localhost -AlwaysShared -FrameRate 60 -CompareFB 1 "$@" >/tmp/xvnc.log 2>&1 &
Xvnc :2 -geometry 1300x1000 -depth 24 -pixelformat bgr888 -SecurityTypes None -localhost >/dev/null 2>&1 &
sleep 1; export DISPLAY=:1; openbox >/dev/null 2>&1 &
chromium --no-first-run --password-store=basic --disable-gpu --start-maximized --user-data-dir=/tmp/p about:blank >/dev/null 2>&1 &
sleep 5
if [ -n "$EXACT" ]; then jpeg=-nojpeg; else jpeg="-quality 2"; fi
DISPLAY=:2 /tmp/viewer -x11cursor -compresslevel 1 -encodings "copyrect tight" $jpeg -geometry +0+0 localhost:1 >/tmp/v.log 2>&1 &
sleep 2
go() { xdotool key ctrl+l; xdotool type --delay 5 "$1"; xdotool key Return; }
bytes() { awk '/lo:/{sub(/.*:/,"");print $1}' /proc/net/dev; }
wheel() { xdotool mousemove 640 600; for i in $(seq $1); do xdotool click $2; sleep 0.1; done; }
measure() { # seconds area
	a=$(bytes); fps $1 :1@$2 >/tmp/drawn & p=$!; fps $1 :2@$2 >/tmp/seen; wait $p; b=$(bytes)
	echo "$TEST: drawn $(grep -o '[0-9.]* changes/s' /tmp/drawn), seen $(grep -o '[0-9.]* changes/s' /tmp/seen), $(((b - a) / $1 / 1000)) kB/s"
}
fail=0
same() { python3 - "$1" <<'P' || fail=1
import sys
from Xlib import X, display
D = {d: display.Display(d).screen().root for d in (":1", ":2")}
W, H = 1280, 940
grab = lambda d: D[d].get_image(0, 0, W, H, X.ZPixmap, 0xffffffff).data
before, viewer, after = grab(":1"), bytearray(grab(":2")), grab(":1")
viewer[0::4], viewer[2::4] = viewer[2::4], viewer[0::4]  # BGR to RGB
pointers = [(q.root_x, q.root_y) for q in (r.query_pointer() for r in D.values())]
bad = 0
for i in range(0, len(after), 4):
    v = viewer[i:i+3]
    if v != after[i:i+3] and v != before[i:i+3]:  # ignore what was moving
        y, x = divmod(i // 4, W)
        bad += not any(abs(x - px) <= 24 and abs(y - py) <= 24 for px, py in pointers)
print(f"{sys.argv[1]}: {bad} wrong pixels")
sys.exit(bad > 200)  # small animations can change between the grabs
P
}
if [ $TEST = scroll ]; then
	go "$PAGE"; sleep 7; same "at rest"
	wheel 65 5 & w=$!; sleep 1; measure 6 300,600,600,2; wait $w; sleep 3; same "scrolled down"
	wheel 25 4; sleep 3; same "scrolled up"
else
	sed 's/<script>/<script>setTimeout(()=>v.pause(),14000);/' video.html >stops.html
	go file:///tmp/stops.html; sleep 5; measure 7 300,450,400,2; xdotool mousemove 640 30; sleep 9; same "video stopped"
fi
exit $fail
S
