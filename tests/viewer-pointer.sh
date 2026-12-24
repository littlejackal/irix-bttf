#!/bin/sh
# Checks without an SGI that the patched viewer shows one pointer, in the browser's shape, with no dot on top.
# usage: tests/viewer-pointer.sh BUILD     (BUILD made by viewer/fetch.sh; needs the image from tests/viewer-title.sh)
set -eu
build=$(cd "$1" && pwd); cd "$(dirname "$0")/.."
docker run --rm -i --init --entrypoint sh -v "$build/tuned:/src:ro" -v "$PWD/viewer/browser:/browser:ro" viewer-title <<'S'
set -e
mkdir /tmp/w; cp -r /src /tmp/w/; cp /browser /tmp/w/; cd /tmp/w/src/vncviewer
sed -i 's/out_color_space = JCS_RGB/out_color_space = JCS_EXT_RGBX/' tight.c
gcc -std=gnu89 -fcommon -w -O1 -I../include -I../libvncauth -I. -o ../../vncviewer-tuned argsresources.c caps.c colour.c cursor.c \
	desktop.c dialogs.c fullscreen.c listen.c misc.c popup.c rfbproto.c selection.c shm.c sockets.c tunnel.c vncviewer.c ../libvncauth/*.c \
	-DMITSHM -lXaw -lXmu -lXt -lXext -lX11 -ljpeg -lz
Xvnc :1 -SecurityTypes None -localhost -geometry 800x600 -depth 24 -CompareFB 1 >/dev/null 2>&1 &
Xvnc :2 -SecurityTypes None -localhost -geometry 800x600 -depth 24 -pixelformat bgr888 >/dev/null 2>&1 &
cat >/tmp/root.py <<'P'
import sys
from Xlib import display
d = display.Display(":1"); r = d.screen().root; f = d.open_font("cursor"); n = int(sys.argv[1])
r.change_attributes(background_pixel=0x808080, cursor=f.create_glyph_cursor(f, n, n + 1, (0, 0, 0), (65535, 65535, 65535)))
r.clear_area(); d.set_close_down_mode(1); d.sync()
P
sleep 1; python3 /tmp/root.py 68 # left_ptr
DISPLAY=:2 /tmp/w/browser localhost:1 -geometry +0+0 >/tmp/v.log 2>&1 & sleep 2
cat >/tmp/check.py <<'P'
import subprocess, sys, time
from Xlib import X, display
from Xlib.ext import xfixes
def move(d, x, y):
    subprocess.run(["xdotool", "mousemove", str(x), str(y)], env={"DISPLAY": d, "PATH": "/usr/bin"}, check=True); time.sleep(1)
def shape(d):
    c = display.Display(d); c.xfixes_query_version(); i = c.xfixes_get_cursor_image(c.screen().root)
    return i.width, i.height, i.xhot, i.yhot, [p >> 24 > 127 for p in i.cursor_image]
def painted(d):  # pixels in the picture that aren't the plain background
    data = display.Display(d).screen().root.get_image(0, 0, 800, 600, X.ZPixmap, 0xffffffff).data
    return sum(data[i:i+3] != b"\x80\x80\x80" for i in range(0, len(data), 4))
bad = 0
def check(name, ok):
    global bad; print("ok" if ok else "FAIL", name); bad += not ok
check("no second pointer before the mouse moves", painted(":2") == 0)
move(":2", 300, 300)
a, b = shape(":1"), shape(":2")
check(f"own pointer has the browser's shape {b[:4]}, {sum(b[4])} pixels", sum(b[4]) > 20 and sum(b[4]) == sum(a[4]))
check("nothing painted in the picture", painted(":2") == 0)
subprocess.run(["python3", "/tmp/root.py", "152"]); time.sleep(1)  # xterm
c = shape(":2")
check("shape changes with the browser's", c[4] != b[4] and sum(c[4]) > 10)
move(":1", 100, 100)
check("own pointer hidden while something else moves the browser's", sum(shape(":2")[4]) == 0 and painted(":2") > 10)
move(":2", 310, 310)
check("own pointer back after a move", sum(shape(":2")[4]) > 10 and painted(":2") == 0)
move(":1", 50, 60)
v = subprocess.Popen(["/tmp/w/vncviewer-tuned", "-viewonly", "-x11cursor", "-encodings", "copyrect tight", "localhost:1"], env={"DISPLAY": ":2", "PATH": "/usr/bin"}, stdout=-3, stderr=-3)
time.sleep(2)
at = subprocess.run(["xdotool", "getmouselocation"], env={"DISPLAY": ":1", "PATH": "/usr/bin"}, capture_output=True).stdout
check("a viewer that only watches leaves the pointer alone", v.poll() is None and at.startswith(b"x:50 y:60 "))
v.kill()
sys.exit(bad)
P
python3 /tmp/check.py || { cat /tmp/v.log; exit 1; }
S
