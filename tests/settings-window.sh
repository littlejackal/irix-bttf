#!/bin/sh
# Fills in the settings window, then opens the browser with what it saved.
# usage: tests/settings-window.sh BUILD [PICTURES]
# With NO_BUILD=1 it tests the image that IMAGE names, as it is.
# BUILD is made by viewer/fetch.sh. Screenshots go to PICTURES. Needs Docker on Linux.
# This is Linux's Motif 2.3; the window on an SGI has to be tried there.
set -eu
build=$(cd "$1" && pwd); pictures=${2:-}; cd "$(dirname "$0")/.."; root=$PWD
[ -z "$pictures" ] || { mkdir -p "$pictures"; pictures=$(cd "$pictures" && pwd); }
image=${IMAGE:-whisperer-launcher}
[ -n "${NO_BUILD:-}" ] || docker build -q -t "$image" docker >/dev/null
docker build -q -t whisperer-sgi-motif - <<'D' >/dev/null
FROM debian:13-slim
RUN apt-get update && apt-get install -y --no-install-recommends gcc libc6-dev libmotif-dev libxaw7-dev libjpeg-dev zlib1g-dev \
	mwm xvfb xdotool xclip imagemagick x11-utils procps && rm -rf /var/lib/apt/lists/* && useradd -m sgi
USER sgi
WORKDIR /home/sgi
D
t=$(mktemp -d)
clean() { docker rm -f ws-browser ws-sgi >/dev/null 2>&1 || true; docker network rm ws-net >/dev/null 2>&1 || true; }
trap 'clean; rm -rf "$t"' EXIT
clean; docker network create ws-net >/dev/null
(umask 077; od -An -N16 -tx1 /dev/urandom | tr -d ' \n' > "$t/key"); chmod 755 "$t"
docker run -d --name ws-browser --user root --network ws-net --init --shm-size=1g \
	--security-opt seccomp="$root/docker/seccomp.json" --security-opt no-new-privileges \
	-v "$t/key:/run/secrets/browser-key:ro" "$image" 'data:text/html,<title>First page</title>one' >/dev/null
docker run -d --name ws-sgi --network ws-net --init -v "$build/tuned:/src:ro" -v "$root:/repo:ro" whisperer-sgi-motif \
	sh -c 'Xvfb :0 -screen 0 1600x1200x24 >/dev/null 2>&1 & sleep 1; exec mwm -display :0' >/dev/null

sgi() { docker exec -i -e DISPLAY=:0 ws-sgi "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok: $1"; else echo "FAIL: $1"; echo "  got:    $2"; echo "  wanted: $3"; fail=1; fi; }
shot() { [ -z "$pictures" ] || sgi import -silent -window root png:- > "$pictures/$1.png"; }
window() { sgi sh -c 'xwininfo -root -tree | sed -n "s/.*\"\(.*\)\": (\"vncviewer-tuned.*)  *\([0-9]*x[0-9]*\)+.*/\1 \2/p"'; }
press() { for k in "$@"; do sgi xdotool key "$k"; sleep 0.3; done; }

sgi sh -c 'set -e; cp -r /src w; cd w/vncviewer; sed -i "s/output_components != 4/output_components != 3/" tight.c
gcc -std=gnu89 -fcommon -w -O1 -I../include -I../libvncauth -I. -o ../vncviewer-tuned argsresources.c caps.c colour.c cursor.c \
	desktop.c dialogs.c fullscreen.c listen.c misc.c popup.c rfbproto.c selection.c shm.c sockets.c tunnel.c vncviewer.c ../libvncauth/*.c \
	-DMITSHM -lXaw -lXmu -lXt -lXext -lX11 -ljpeg -lz
cd ..; cp /repo/viewer/browser .; gcc -O1 -DSCHEMES="\"/home/sgi/schemes\"" -o chromium /repo/launcher/chromium.c -lX11
gcc -std=gnu89 -O1 -Wall -o chromium-settings /repo/launcher/chromium-settings.c -lXm -lXt -lX11
mkdir -p ../schemes/Red; echo "#define BasicBackground #c01010" > ../schemes/Red/BaseColorPalette; echo "*scheme: Red" > ../.Sgiresources'

# Two lines that this window doesn't know. The launcher saves the first one itself.
sgi sh -c 'umask 077; printf "Warned: yes\nSomething Else: 1" > .irix-bttf'
docker exec -d -e DISPLAY=:0 ws-sgi sh -c 'w/chromium-settings > settings.log 2>&1'
sleep 3
sgi xdotool type ws-browser
press Tab Tab
sgi xdotool type --file - < "$t/key"
shot typed
press Tab space Down Down Return        # the third size, 1024x768
press Tab Right space                   # the browser's own colours
press Tab space                         # no JPEG
shot filled
press alt+F4
check "closes" "$(sgi pgrep -c -f chromium-settings || true)" 0
check "saves every setting" "$(sgi grep -v -e Warned -e Something .irix-bttf | sort)" "$(printf 'Colours: no\nHost: ws-browser\nKey: %s\nSize: 1024x768\nViewer: -exact' "$(cat "$t/key")")"
check "keeps lines it doesn't know" "$(sgi grep -e Warned -e Something .irix-bttf)" "$(printf 'Warned: yes\nSomething Else: 1')"
check "only the owner can read the file" "$(sgi stat -c %a .irix-bttf)" 600

echo "--- a key pasted with more lines, and a reset"
key() { sgi sed -n 's/^Key: //p' .irix-bttf; }
sgi cp .irix-bttf good
sgi chmod 644 .irix-bttf
# mwm puts each new window a little further down; a new one starts over.
sgi sh -c 'rm -f /tmp/.X0-lock /tmp/.X11-unix/X0'; docker restart -t 1 ws-sgi >/dev/null; sleep 2
docker exec -d -e DISPLAY=:0 ws-sgi sh -c 'w/chromium-settings >> settings.log 2>&1'
sleep 3
check "makes a readable file private" "$(sgi stat -c %a .irix-bttf)" 600
shot exposed
printf 'aaaaaaaaaaaaaaaaaaaa\nHost: evil' | docker exec -i -e DISPLAY=:0 ws-sgi sh -c 'cat > p; xclip -i p'
sgi xdotool mousemove 300 187 click 2; sleep 1
press Tab
shot pasted
check "refuses the pasted key" "$(sgi cat .irix-bttf)" "$(sgi cat good)"
sgi xdotool mousemove 300 187 click 1
press End ctrl+slash BackSpace
sgi xdotool type ant-bee
field() { press ctrl+slash; sgi timeout 5 xclip -o -selection primary; press ctrl+backslash End; }
check "hides what is typed" "$(field)" "*******"
sgi xdotool mousemove 404 186 click 1; sleep 1; shot shown
check "Show shows it" "$(field)" ant-bee
sgi xdotool type -- -cow
check "and what is typed next" "$(field)" ant-bee-cow
sgi xdotool mousemove 404 186 click 1; sleep 1
check "hides it again" "$(field)" "***********"
check "has not saved it yet" "$(key)" "$(cat "$t/key")"
press Tab
check "saves another key, a short one" "$(key)" ant-bee-cow
sgi sh -c 'echo "Port: 7777" >> .irix-bttf'      # changed elsewhere meanwhile
sgi xdotool mousemove 391 327 click 1; sleep 1; shot reset
press Return
check "a reset brings back the old settings" "$(sgi sort .irix-bttf)" "$(sgi sort good)"
check "leaves no other files" "$(sgi sh -c 'ls -d .irix-bttf*')" .irix-bttf
press alt+F4

docker exec -d -e DISPLAY=:0 ws-sgi sh -c 'w/chromium > open.log 2>&1; echo "exit $?" >> open.log'
for _ in $(seq 40); do [ -z "$(window)" ] || break; sleep 1; done; sleep 3
check "the browser opens at that size" "$(window)" "First page - Chromium 1024x768"
shot open
check "the viewer was told not to use JPEG" "$(sgi ps -eo args | grep vncviewer-tuned | grep -c -v grep || true) $(sgi ps -eo args | grep vncviewer-tuned | grep -c -- -nojpeg || true)" "1 1"
check "the desktop's colours were not sent" "$(sgi sh -c "import -silent -window root -depth 8 -format %c histogram:info:- | grep -c -i '#c01010'" || true)" 0
check "no secret in the process list" "$(sgi ps -ef | grep -c -F "$(cat "$t/key")" || true)" 0
[ $fail = 0 ] || sgi sh -c 'tail -n 5 *.log'
exit $fail
