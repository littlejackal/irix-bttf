#!/bin/sh
# Opens the browser in its window with menus and a status bar, and uses both.
# usage: tests/window.sh BUILD [PICTURES]
# BUILD is made by viewer/fetch.sh. Screenshots go to PICTURES. Needs Docker on Linux.
# This is Linux's Motif 2.3; the window on an SGI has to be tried there.
# KEEP=1 leaves the containers running. SCREEN=1024x768x8 tries an Indy's screen;
# with NAME=other, that can run at the same time.
set -eu
build=$(cd "$1" && pwd); pictures=${2:-}; cd "$(dirname "$0")/.."; root=$PWD
[ -z "$pictures" ] || { mkdir -p "$pictures"; pictures=$(cd "$pictures" && pwd); }
n=${NAME:-mw}; image=${IMAGE:-mw-browser}; screen=${SCREEN:-1600x1200x24}
[ -n "${IMAGE:-}" ] || docker build -q -t "$image" docker >/dev/null
docker build -q -t mw-sgi - <<'D' >/dev/null
FROM debian:13-slim
RUN apt-get update && apt-get install -y --no-install-recommends gcc libc6-dev libmotif-dev libxaw7-dev libjpeg-dev zlib1g-dev \
	mwm xvfb xdotool imagemagick x11-utils procps && rm -rf /var/lib/apt/lists/* && useradd -m sgi
USER sgi
WORKDIR /home/sgi
D
t=$(mktemp -d)
clean() { docker rm -f $n-browser $n-sgi >/dev/null 2>&1 || true; docker network rm $n-net >/dev/null 2>&1 || true; }
trap '[ -n "${KEEP:-}" ] || clean; rm -rf "$t"' EXIT
clean; docker network create $n-net >/dev/null
(umask 077; od -An -N16 -tx1 /dev/urandom | tr -d ' \n' > "$t/key"); chmod 755 "$t"
page='data:text/html,<title>First page</title><body onkeydown="document.title=event.key+(event.ctrlKey?1:0);if(event.key==`y`){p=open(``,`p`,`width=400,height=300`);p.document.title=`Popup`;p.setTimeout(`opener.document.title=1984`,3000)}"><h1>one</h1>'
docker run -d --name $n-browser --user root --network $n-net --init --shm-size=1g \
	--security-opt seccomp="$root/docker/seccomp.json" --security-opt no-new-privileges \
	-v "$t/key:/run/secrets/browser-key:ro" "$image" "$page" >/dev/null
docker run -d --name $n-sgi --network $n-net --init -v "$build/tuned:/src:ro" -v "$root:/repo:ro" mw-sgi \
	sh -c "Xvfb :0 -screen 0 $screen >/dev/null 2>&1 & sleep 1; exec mwm -display :0" >/dev/null

sgi() { docker exec -i -e DISPLAY=:0 $n-sgi "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok: $1"; else echo "FAIL: $1"; echo "  got:    $2"; echo "  wanted: $3"; fail=1; fi; }
shot() { [ -z "$pictures" ] || sgi import -silent -window root png:- > "$pictures/$1.png"; }
window() { sgi sh -c 'xwininfo -root -tree | sed -n "s/.*\"\(.*\)\": (\"'"$1"'\".*)  *\([0-9]*x[0-9]*\)+.*/\1 \2/p" | grep -v " 1x1$"'; }
title() { window bttf-client | sed -n '1s/ [0-9x]*$//p'; }
height() { window bttf-client | sed -n '1s/.*x//p'; }
press() { for k in "$@"; do sgi xdotool key "$k"; sleep 0.5; done; }
# Motif closes a menu again when Alt goes up too soon after the letter.
alt() { sgi sh -c "xdotool keydown alt; sleep 0.2; xdotool keydown $1; sleep 0.2; xdotool keyup $1; sleep 0.2; xdotool keyup alt; sleep 0.3"; }
errors() { sgi sh -c 'xwininfo -root -tree | grep -c "BTTF : Error"' || true; }
start() { docker exec -d -e DISPLAY=:0 $n-sgi sh -c "w/bttf-client ${2:-} > $1.log 2>&1; echo \"exit \$?\" >> $1.log"
	for _ in $(seq 60); do [ -z "$(window bttf-viewer || true)" ] && [ "$(errors)" = 0 ] || break; sleep 1; done; sleep 3; }

sgi /repo/tests/build-client.sh
check "it doesn't use the Athena widgets" "$(sgi sh -c 'ldd w/bttf-client | grep -c Xaw' || true)" 0
sgi w/bttf-client -setup $n-browser < "$t/key" >/dev/null
sgi sh -c 'printf "Warned: yes\nOther: kept\n" >> .bttf-client'

start first
check "the page's title is the window's" "$(title)" "First page - BTTF"
[ "${screen%x*}" != 1600x1200 ] || check "the picture has its full size" "$(window bttf-viewer)" "First page - Chromium 1280x960"
sgi xdotool mousemove --sync $(sgi sh -c 'xdotool search --class bttf-viewer getwindowgeometry | sed -n "s/.*Position: \([0-9]*\),\([0-9]*\).*/\1 \2/p" | head -1' | awk '{print $1+300, $2+400}') click 1
sleep 3; shot connected
press a
check "typing over the picture reaches the page" "$(title)" "a0 - BTTF"
sgi xdotool mousemove 2 2; sleep 0.5
sgi sh -c 'xdotool windowfocus $(xdotool search --name "a0 - BTTF" | head -1)'; sleep 0.5
press b
check "so does typing with the mouse elsewhere" "$(title)" "b0 - BTTF"

echo "--- the pointer leaves the picture"
# Where the browser's pointer is, and whether it is over the browser.
there() { docker exec -i -u browser $n-browser python3 - <<'P'
from Xlib import display
p = display.Display(":1").screen().root.query_pointer()
print(p.root_x, p.root_y, "outside" if p.child and p.child.get_geometry().width == 1 else "inside")
P
}
corner=$(window bttf-viewer | sed 's/.* \([0-9]*\)x.*/\1/' | awk '{print $1 - 1}')
# The last column is its place on the screen. The viewer also has a hidden window of 1x1.
at=$(sgi sh -c 'xwininfo -root -tree | grep "\"bttf-viewer\"" | grep -v " 1x1+" | sed "s/.*+\([0-9]*\)+\([0-9]*\)$/\1 \2/"')
over() { sgi xdotool mousemove $(echo $at | awk -v x=$1 -v y=$2 '{print $1+x, $2+y}'); sleep 0.5; }
over 310 410
check "over the picture, both are in the same place" "$(there)" "310 410 inside"
sgi xdotool mousemove 2 2; sleep 0.5
check "elsewhere, the browser's is outside" "$(there)" "$corner 0 outside"
over 310 410; sgi xdotool mousedown 1; sgi xdotool mousemove 2 2; sleep 0.5
check "but not while a button is down" "$(there)" "0 0 inside"
sgi xdotool mouseup 1; sleep 0.5
check "and again when it is let go" "$(there)" "$corner 0 outside"
over 310 410; press F10; sleep 0.3; press Escape Escape; over 60 20; alt g; sleep 1.5; shot go-menu; press Escape Escape
sgi xdotool mousemove 2 2

echo "--- one window"
windows() { docker exec -i -u browser $n-browser python3 - <<'P'
from Xlib import display
d = display.Display(":1")
print(len(d.screen().root.get_full_property(d.intern_atom("_NET_CLIENT_LIST"), 0).value))
P
}
over 310 410; press ctrl+n; sleep 2
check "Ctrl+N opens a tab instead" "$(windows), $([ "$(title)" != "Control1 - BTTF" ] && echo another page)" "1, another page"
press ctrl+w; sleep 1
# The page saw Ctrl go down.
check "and closing it goes back" "$(title)" "Control1 - BTTF"
press ctrl+shift+n; sleep 2
check "there are no incognito windows" "$(windows), $(title)" "1, N1 - BTTF"
over 310 410; sgi xdotool click 1; press y; sleep 2; shot popup
check "a pop-up is a tab" "$(windows), $(title)" "1, Popup - BTTF"
sleep 2; press ctrl+w; sleep 1
check "and can still talk to its page" "$(title)" "1984 - BTTF"
sgi xdotool mousemove 2 2

echo "--- menus"
press F10; shot file-menu; press Escape Escape
before=$(height); picture=$(window bttf-viewer | sed 's/.* //'); alt v; shot view-menu
press s; sleep 1
after=$(height); shot no-bar
check "View > Status Bar hides it, and the window shrinks" "$([ "$after" -lt "$before" ] && echo yes)" yes
check "the picture keeps its size" "$(window bttf-viewer | sed 's/.* //')" "$picture"
check "the choice is saved" "$(sgi grep -c '^StatusBar: no$' .bttf-client || true)" 1
alt e; press a; sleep 1
check "a menu entry reaches the page as a shortcut" "$(title)" "a1 - BTTF"
for e in "e u z1" "e t x1" "e c c1" "e p v1" "v i =1" "v o -1" "v n 01"; do
	set -- $e; alt "$1"; press "$2"; sleep 0.5
	check "menu $1, entry $2" "$(title)" "$3 - BTTF"
done
sgi xdotool mousemove 400 500; sleep 0.3; alt h; shot help-menu
press p; sleep 1; shot product
check "Alt works with the mouse over the picture, and Help answers" "$(sgi sh -c 'xwininfo -root -tree | grep -c "BTTF : Product"')" 1
press Return; sleep 0.5; sgi xdotool mousemove 400 500; press F8; sleep 0.5
check "F8 goes to the page too" "$(title)" "F80 - BTTF"
press ctrl+q; sleep 2
check "Ctrl+Q closes the window" "$(window bttf-client || true)" ""
check "and the launcher ends well" "$(sgi tail -1 first.log)" "exit 0"
check "nothing is left running" "$(sgi sh -c 'pgrep -c "bttf"' || true)" 0

start hanging "-geometry +30+40"
check "-geometry chooses the place" "$(sgi sh -c 'xwininfo -id $(xdotool search --class BttfClient | tail -1) | sed -n "s/.*-geometry [0-9x]*//p"')" "+30+40"
sgi pkill -STOP -f "^bttf-viewer"; press ctrl+q; sleep 4
check "a viewer that hangs ends with the window" "$(sgi pgrep -c bttf || true)" 0

start second
check "it opens without the status bar" "$(height)" "$after"
alt v; press s; sleep 1
check "the bar comes back" "$(height)" "$before"
check "other lines of the settings are kept" "$(sgi sh -c 'grep -c "^StatusBar" .bttf-client; tail -1 .bttf-client; stat -c %a .bttf-client' | tr '\n' ' ')" "0 Other: kept 600 "
alt o; press s; sleep 2; shot settings
check "Options opens the settings" "$(sgi pgrep -c -f bttf-settings || true)" 1
sgi pkill -f bttf-settings || true
docker stop -t 2 $n-browser >/dev/null; sleep 6; shot lost
check "losing the server is shown, and the window stays" "$(errors) $(window bttf-client | wc -l | tr -d ' ')" "1 1"
sgi pkill bttf-client || true; sleep 1
start third; sleep 2; shot error
check "so is a server that isn't there" "$(errors)" 1
[ $fail = 0 ] || sgi sh -c 'tail -n 8 *.log'
exit $fail
