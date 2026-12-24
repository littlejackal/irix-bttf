#!/bin/sh
# Checks the title path without an SGI: builds the patched viewer on Linux and reads its window title.
# usage: tests/client/viewer-title.sh BUILD     (BUILD made by client/viewer/fetch.sh; needs the nvdemo image)
set -eu
build=$(cd "$1" && pwd); cd "$(dirname "$0")/../.."
docker build -q -t viewer-title - <<'D' >/dev/null
FROM nvdemo
USER root
RUN apt-get update && apt-get install -y --no-install-recommends gcc libc6-dev libxaw7-dev libjpeg-dev zlib1g-dev && rm -rf /var/lib/apt/lists/*
USER browser
D
docker run --rm -i --init --shm-size=1g --entrypoint sh --security-opt seccomp="$PWD/server/seccomp.json" --security-opt no-new-privileges \
	-v "$build/tuned:/src:ro" -v "$PWD/server:/server:ro" viewer-title <<'S'
set -e
mkdir /tmp/w; cp -r /src /tmp/w/; cd /tmp/w/src/vncviewer
sed -i 's/output_components != 4/output_components != 3/' tight.c
gcc -std=gnu89 -fcommon -w -O1 -I../include -I../libvncauth -I. -o ../../bttf-viewer argsresources.c caps.c colour.c cursor.c \
	desktop.c dialogs.c fullscreen.c listen.c misc.c popup.c rfbproto.c selection.c shm.c sockets.c tunnel.c vncviewer.c ../libvncauth/*.c \
	-DMITSHM -lXaw -lXmu -lXt -lXext -lX11 -ljpeg -lz
Xvnc :1 -SecurityTypes None -localhost -geometry 800x600 -depth 24 >/dev/null 2>&1 &
Xvnc :2 -SecurityTypes None -localhost -geometry 1280x1024 -depth 24 >/dev/null 2>&1 &
sleep 1; DISPLAY=:1 openbox >/dev/null 2>&1 &
printf '<title>First page</title>one' >/tmp/a.html; printf '<meta charset=utf-8><title>Caf\303\251 \342\200\223 two</title>two' >/tmp/b.html
DISPLAY=:1 chromium --no-first-run --password-store=basic --disable-gpu --user-data-dir=/tmp/p file:///tmp/a.html >/dev/null 2>&1 &
sleep 5; /server/announce-title :1 & sleep 1
DISPLAY=:2 /tmp/w/bttf-viewer -title %s -x11cursor -encodings "copyrect tight" -compresslevel 1 -quality 2 localhost:1 >/tmp/v.log 2>&1 & sleep 2
title() { DISPLAY=:2 xwininfo -root -tree | iconv -f latin1 -t utf-8 | sed -n 's/.*"\(.*\)": ("bttf-viewer.*/\1/p'; }
fail=0; check() { got=$(title); if [ "$got" = "$1" ]; then echo "ok: $got"; else echo "FAIL: got '$got', wanted '$1'"; fail=1; fi; }
check "First page - Chromium"
export DISPLAY=:1; xdotool key ctrl+l; xdotool type file:///tmp/b.html; xdotool key Return; sleep 3
check "Café - two - Chromium"
[ $fail = 0 ] || tail -5 /tmp/v.log; exit $fail
S
