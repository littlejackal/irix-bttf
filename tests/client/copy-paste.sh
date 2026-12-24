#!/bin/sh
# Copies and pastes between the browser and other programs, in both directions.
# usage: tests/client/copy-paste.sh BUILD [XTIGERVNC]
# BUILD is made by client/viewer/fetch.sh. XTIGERVNC replaces the image's VNC server, to try a change quickly.
# IMAGE names an image to test, instead of building one. Needs Docker on Linux.
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 littlejackal
set -eu
build=$(cd "$1" && pwd); server=${2:+$(realpath "$2")}; cd "$(dirname "$0")/../.."; root=$PWD
n=${NAME:-cp}; image=${IMAGE:-bttf-test-server}
[ -n "${IMAGE:-}" ] || docker build -q -t "$image" server >/dev/null
docker build -q -t cp-sgi - <<'D' >/dev/null
FROM debian:13-slim
RUN apt-get update && apt-get install -y --no-install-recommends gcc libc6-dev libmotif-dev libxaw7-dev libjpeg-dev zlib1g-dev \
	mwm xvfb xdotool xclip x11-utils procps && rm -rf /var/lib/apt/lists/* && useradd -m sgi
USER sgi
WORKDIR /home/sgi
D
t=$(mktemp -d)
clean() { docker rm -f $n-browser $n-sgi >/dev/null 2>&1 || true; docker network rm $n-net >/dev/null 2>&1 || true; }
trap 'clean; rm -rf "$t"' EXIT
clean; docker network create $n-net >/dev/null
echo ant-bee-cat > "$t/key"; chmod 755 "$t"; chmod 644 "$t/key"
# Two words to copy, a button that only copies, and a box whose text becomes the title.
page='data:text/html,<title>ready</title><body style="margin:0;font:40px monospace"><div>alpha</div><div>bravo</div><button style="font:40px monospace" onclick="t=document.createElement(`textarea`);t.value=`button`;document.body.append(t);t.select();document.execCommand(`copy`);t.remove()">copy</button><br><textarea style="font:40px monospace;width:900px;height:200px" oninput="document.title=value.replaceAll(`\n`,`_`)+`.`" onclick="value=``"></textarea>'
docker run -d --name $n-browser --user root --network $n-net --init --shm-size=1g ${server:+-v "$server:/usr/bin/Xtigervnc:ro"} \
	--security-opt seccomp="$root/server/seccomp.json" --security-opt no-new-privileges \
	-v "$t/key:/run/secrets/browser-key:ro" "$image" "$page" >/dev/null
docker run -d --name $n-sgi --network $n-net --init -v "$build/tuned:/src:ro" -v "$root:/repo:ro" cp-sgi \
	sh -c 'Xvfb :0 -screen 0 1600x1200x24 >/dev/null 2>&1 & sleep 1; exec mwm -display :0' >/dev/null
sgi() { docker exec -i -e DISPLAY=:0 $n-sgi "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok: $1"; else echo "FAIL: $1"; echo "  got:    $2"; echo "  wanted: $3"; fail=1; fi; }
title() { sgi xdotool search --onlyvisible --class BttfClient getwindowname 2>/dev/null | head -1 | sed 's/ - BTTF$//'; }

# pasted NAME TEXT: the page puts what is in its box in the title, which takes a moment to arrive.
pasted() {
	i=0; while [ "$(title)" != "$2." ] && [ $i -lt 15 ]; do sleep 0.2; i=$((i + 1)); done
	check "$1" "$(title)" "$2."
}

sgi /repo/tests/client/build.sh
# Another program that offers TEXT in SELECTION, until somebody else does.
sgi sh -c 'cat > own.c; gcc -w -o own own.c -lXt -lX11' <<'C'
#include <X11/Intrinsic.h>
#include <X11/StringDefs.h>
#include <X11/Xatom.h>
#include <stdlib.h>
#include <string.h>
static Display *d; static char *text; static Atom place;
static Boolean convert(Widget w, Atom *s, Atom *target, Atom *type, XtPointer *v, unsigned long *n, int *f)
{
    if (*target != XA_STRING) return False;
    *type = XA_STRING; *n = strlen(text); *f = 8; *v = XtNewString(text); return True;
}
static void lose(Widget w, Atom *s) { exit(0); }
int main(int c, char **v)
{
    XtAppContext app; XEvent e;
    Widget w = XtVaAppInitialize(&app, "Own", NULL, 0, &c, v, NULL, XtNwidth, 9, XtNheight, 9, XtNmappedWhenManaged, False, NULL);
    d = XtDisplay(w); text = v[2]; place = XInternAtom(d, strcmp(v[1], "primary") ? "CLIPBOARD" : "PRIMARY", False);
    XtRealizeWidget(w); XSelectInput(d, XtWindow(w), PropertyChangeMask);
    XChangeProperty(d, XtWindow(w), XA_WM_COMMAND, XA_STRING, 8, PropModeReplace, "", 0);
    XWindowEvent(d, XtWindow(w), PropertyChangeMask, &e);
    XtOwnSelection(w, place, e.xproperty.time, convert, lose, NULL);
    XtAppMainLoop(app);
}
C
sgi w/bttf -setup $n-browser < "$t/key" >/dev/null
sgi sh -c 'echo "Warned: yes" >> .bttf-client'
docker exec -d -e DISPLAY=:0 $n-sgi sh -c 'w/bttf -geometry +0+0 > log 2>&1'
for _ in $(seq 40); do [ "$(title)" != ready ] || break; sleep 1; done; sleep 2
# Where the page begins on the screen. The browser's own bars are above it.
top=$(sgi sh -c 'xwininfo -root -tree | grep "\"bttf-viewer\"" | grep -v " 1x1+" | sed "s/.*+\([0-9]*\)+\([0-9]*\)$/\2/"' | head -1)
y() { echo $((top + ${BARS:-88} + $1)); }
out() { sgi xdotool mousemove 1500 1150; sleep 0.4; }
word() { sgi xdotool mousemove 60 "$(y $1)"; sleep 0.2; sgi xdotool click --repeat 2 --delay 60 1; sleep 0.4; }
key() { sgi xdotool key "$@"; sleep 0.4; }
menu() { sgi sh -c "xdotool keydown alt; sleep 0.2; xdotool keydown e; sleep 0.2; xdotool keyup e; sleep 0.2; xdotool keyup alt; sleep 0.3; xdotool key $1; sleep 0.4"; }
get() { sgi timeout 3 xclip -o -selection "$1" 2>/dev/null || true; }
both() { echo "$(get primary) $(get clipboard)"; }
put() { docker exec -d -e DISPLAY=:0 $n-sgi ./own "$1" "$(printf %b "$2")"; sleep 0.5; }
box() { sgi xdotool mousemove 400 "$(y 250)"; sleep 0.4; sgi xdotool click 1; sleep 0.2; }

echo "--- from the browser"
put clipboard old
word 24; out
check "selected text is there for the middle button" "$(get primary)" alpha
check "but doesn't replace the clipboard" "$(get clipboard)" old
word 24; key ctrl+c; out
check "copied text is in both" "$(both)" "alpha alpha"
sgi xdotool mousemove 600 "$(y 400)"; sleep 0.4; out
check "and still there after another visit to the page" "$(both)" "alpha alpha"
word 72; key ctrl+c
check "it is there while the mouse is still on the page" "$(both)" "bravo bravo"
word 24; sgi xdotool mousemove 900 20; sleep 0.4; menu c
check "Edit > Copy, with the mouse outside the page" "$(both)" "alpha alpha"
sgi xdotool mousemove 60 "$(y 125)" click 1; sleep 0.5; out
check "a page's own copy button" "$(both)" "button button"

echo "--- into the browser"
put primary 'one\ntwo'; box; key ctrl+v
pasted "text selected elsewhere, with Ctrl+V" one_two
out; put clipboard three; box; key ctrl+v
pasted "text copied elsewhere, with Ctrl+V" three
out; put primary four; sgi xdotool mousemove 400 "$(y 250)"; sleep 0.4; sgi xdotool click 1 click 2; sleep 0.4
pasted "with the middle button" four
out; box; sgi xdotool mousemove 1500 1150; put primary five; sgi xdotool mousemove 900 20; sleep 0.4; menu p
pasted "Edit > Paste, with the mouse outside the page" five
out; put primary "caf\\0303\\0251"; put clipboard 'plain'; box; key ctrl+v
pasted "the newest one wins" plain
out; put clipboard six; put primary seven; box; key ctrl+v
pasted "either way round" seven
word 24; key ctrl+c; out; box; key ctrl+v
pasted "from the page to the page" alpha
exit $fail
