#!/bin/sh
# Checks without an SGI that the patched viewer shows one pointer, in the browser's shape, with no dot on top.
# usage: tests/client/viewer-pointer.sh BUILD [XTIGERVNC]     (BUILD made by client/viewer/fetch.sh; needs the image from tests/client/viewer-title.sh)
set -eu
build=$(cd "$1" && pwd); server=${2:+-v $(realpath "$2"):/usr/bin/Xtigervnc:ro}; cd "$(dirname "$0")/../.."
# shellcheck disable=SC2086
docker run --rm -i --init --entrypoint sh $server -v "$build/tuned:/src:ro" viewer-title <<'S'
set -e
mkdir /tmp/w; cp -r /src /tmp/w/; cd /tmp/w/src/vncviewer
sed -i 's/out_color_space = JCS_RGB/out_color_space = JCS_EXT_RGBX/' tight.c
gcc -std=gnu89 -fcommon -w -O1 -I../include -I../libvncauth -I. -o ../../bttf-viewer argsresources.c caps.c colour.c cursor.c \
	desktop.c dialogs.c fullscreen.c listen.c misc.c popup.c rfbproto.c selection.c shm.c sockets.c tunnel.c vncviewer.c ../libvncauth/*.c \
	-DMITSHM -lXaw -lXmu -lXt -lXext -lX11 -ljpeg -lz
Xvnc :1 -SecurityTypes None -localhost -geometry 800x600 -depth 24 -CompareFB 1 >/dev/null 2>&1 &
Xvnc :2 -SecurityTypes None -localhost -geometry 800x600 -depth 24 -pixelformat bgr888 >/dev/null 2>&1 &
Xvnc :3 -SecurityTypes None -localhost -geometry 800x600 -depth 24 -pixelformat bgr888 >/dev/null 2>&1 &
Xvnc :4 -SecurityTypes None -localhost -geometry 800x600 -depth 24 -pixelformat bgr888 >/dev/null 2>&1 &
cat >/tmp/root.py <<'P'
import sys
from Xlib import display
d = display.Display(":1"); r = d.screen().root; f = d.open_font("cursor"); n = int(sys.argv[1])
r.change_attributes(background_pixel=0x808080, cursor=f.create_glyph_cursor(f, n, n + 1, (0, 0, 0), (65535, 65535, 65535)))
r.clear_area(); d.set_close_down_mode(1); d.sync()
P
# A black square with a white edge and a faint shadow around it, like Chromium's pointers.
cat >/tmp/soft.py <<'P'
import ctypes, sys
x, c = ctypes.CDLL("libX11.so.6"), ctypes.CDLL("libXcursor.so.1")
class Image(ctypes.Structure):
    _fields_ = [(n, ctypes.c_uint) for n in ("version", "size", "width", "height", "xhot", "yhot", "delay")] + [
        ("pixels", ctypes.POINTER(ctypes.c_uint))]
x.XOpenDisplay.restype = ctypes.c_void_p; x.XDefaultRootWindow.restype = ctypes.c_ulong
c.XcursorImageCreate.restype = ctypes.POINTER(Image); c.XcursorImageLoadCursor.restype = ctypes.c_ulong
d = ctypes.c_void_p(x.XOpenDisplay(b":1")); i = c.XcursorImageCreate(20, 20); i[0].xhot = i[0].yhot = 5
faint = int(sys.argv[1])
blend = (faint * 150 // 255 << 24) + faint * 98 // 255 * 0x10101    # the edge and the shadow in one pixel
for p in range(400):
    a, b = p % 20, p // 20; e = min(a, b, 19 - a, 19 - b)
    i[0].pixels[p] = 0 if e < 2 else 0x30000000 if e < 4 else blend if e == 4 else faint * 0x1010101 if e == 5 else faint << 24
x.XDefineCursor(d, ctypes.c_ulong(x.XDefaultRootWindow(d)), ctypes.c_ulong(c.XcursorImageLoadCursor(d, i)))
x.XSetCloseDownMode(d, 1); x.XSync(d, 0)
P
sleep 1; python3 /tmp/root.py 68 # left_ptr
DISPLAY=:2 /tmp/w/bttf-viewer -title %s -x11cursor -encodings "copyrect tight" -compresslevel 1 -quality 2 -geometry +0+0 localhost:1 >/tmp/v.log 2>&1 & sleep 2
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
for name, solid in ("a soft shadow", "255"), ("a pointer that is faint all over", "120"):
    subprocess.run(["python3", "/tmp/soft.py", solid]); time.sleep(1)
    s = shape(":2")
    check(f"{name} leaves no loose dots: {sum(s[4])} pixels", sum(s[4]) == 100)
subprocess.run(["python3", "/tmp/root.py", "152"]); time.sleep(1)
# The desktop's colours in place of the browser's black and white: inside red, edge yellow.
def colours(d):
    i = (c := display.Display(d)).xfixes_query_version() and c.xfixes_get_cursor_image(c.screen().root)
    return {"%06x" % (p & 0xffffff) for p in i.cursor_image if p >> 24 > 127}
check(f"without the desktop's colours, it keeps the browser's {sorted(colours(':2'))}", colours(":2") == {"000000", "ffffff"})
for name, given, want in (("the desktop's colours", "#ffff00000000 #ffffffff0000", {"ff0000", "ffff00"}), ("colours that can't be read", "nonsense red", {"000000", "ffffff"}), ("an empty setting", "", {"000000", "ffffff"})):
    w = subprocess.Popen(["/tmp/w/bttf-viewer", "-x11cursor", "-encodings", "copyrect tight", "-geometry", "+0+0", "localhost:1"], env={"DISPLAY": ":4", "PATH": "/usr/bin", "BTTF_POINTER": given}, stdout=-3, stderr=-3)
    time.sleep(1.5); move(":4", 200, 200); move(":4", 300, 300)
    check(f"{name}: {sorted(colours(':4'))}", colours(":4") == want)
    w.kill(); w.wait()
move(":2", 305, 305)
move(":1", 100, 100)
check("own pointer hidden while something else moves the browser's", sum(shape(":2")[4]) == 0 and painted(":2") > 10)
move(":2", 310, 310)
check("own pointer back after a move", sum(shape(":2")[4]) > 10 and painted(":2") == 0)
# On a display of its own: covering the first viewer would make that one park the browser's pointer in the corner.
v = subprocess.Popen(["/tmp/w/bttf-viewer", "-viewonly", "-x11cursor", "-encodings", "copyrect tight", "-geometry", "+0+0", "localhost:1"], env={"DISPLAY": ":3", "PATH": "/usr/bin"}, stdout=-3, stderr=-3)
time.sleep(2)
move(":1", 50, 60); move(":3", 200, 200); move(":3", 300, 250)
at = subprocess.run(["xdotool", "getmouselocation"], env={"DISPLAY": ":1", "PATH": "/usr/bin"}, capture_output=True).stdout
check(f"a viewer that only watches leaves the pointer alone {at.decode().split()[:2]}", v.poll() is None and at.startswith(b"x:50 y:60 "))
v.kill()
sys.exit(bad)
P
python3 /tmp/check.py || { cat /tmp/v.log; exit 1; }
S
