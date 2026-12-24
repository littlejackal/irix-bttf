#!/bin/sh
# Fills in the settings window, then opens the browser with what it saved.
# usage: tests/client/settings.sh BUILD [PICTURES]
# With NO_BUILD=1 it tests the image that IMAGE names, as it is.
# BUILD is made by client/viewer/fetch.sh. Screenshots go to PICTURES. Needs Docker on Linux.
# This is Linux's Motif 2.3; the window on an SGI has to be tried there.
set -eu
build=$(cd "$1" && pwd); pictures=${2:-}; cd "$(dirname "$0")/../.."; root=$PWD
[ -z "$pictures" ] || { mkdir -p "$pictures"; pictures=$(cd "$pictures" && pwd); }
image=${IMAGE:-bttf-test-server}
[ -n "${NO_BUILD:-}" ] || docker build -q -t "$image" server >/dev/null
docker build -q -t bttf-test-sgi-motif - <<'D' >/dev/null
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
	--security-opt seccomp="$root/server/seccomp.json" --security-opt no-new-privileges \
	-v "$t/key:/run/secrets/browser-key:ro" "$image" 'data:text/html,<title>First page</title>one' >/dev/null
docker run -d --name ws-sgi --network ws-net --init -v "$build/tuned:/src:ro" -v "$root:/repo:ro" bttf-test-sgi-motif \
	sh -c 'Xvfb :0 -screen 0 1600x1200x24 >/dev/null 2>&1 & sleep 1; exec mwm -display :0' >/dev/null

sgi() { docker exec -i -e DISPLAY=:0 ws-sgi "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok: $1"; else echo "FAIL: $1"; echo "  got:    $2"; echo "  wanted: $3"; fail=1; fi; }
shot() { [ -z "$pictures" ] || sgi import -silent -window root png:- > "$pictures/$1.png"; }
window() { sgi sh -c 'xwininfo -root -tree | sed -n "s/.*\"\(.*\)\": (\"bttf-viewer.*)  *\([0-9]*x[0-9]*\)+.*/\1 \2/p" | grep -v " 1x1$"' || true; }
press() { for k in "$@"; do sgi xdotool key "$k"; sleep 0.3; done; }

sgi /repo/tests/client/build.sh
sgi sh -c 'mkdir -p schemes/Red; echo "#define BasicBackground #c01010" > schemes/Red/BaseColorPalette; echo "*scheme: Red" > .Sgiresources'

# Two lines that this window doesn't know. The launcher saves the first one itself.
sgi sh -c 'umask 077; printf "Warned: yes\nSomething Else: 1" > .bttf-client'
docker exec -d -e DISPLAY=:0 ws-sgi sh -c 'w/bttf -settings > settings.log 2>&1'
sleep 3
sgi xdotool type ws-browser
press Tab Tab
sgi xdotool type --file - < "$t/key"
shot typed
# Apply, and then back to the key.
apply() { sgi xdotool mousemove 247 421 click 1; sleep 1; sgi xdotool mousemove 300 187 click 1; sleep 0.3; }
saved() { sgi sed -n "s/^$1: //p" .bttf-client; }
press Tab space Up Up Return            # the largest size: from 1280x960 to 1024x768
check "saves nothing before Apply" "$(sgi cat .bttf-client)" "$(printf 'Warned: yes\nSomething Else: 1')"
apply
check "a smaller maximum also lowers the default" "$(saved MaxSize) $(saved Size)" "1024x768 1024x768"
press Tab space Down Return Tab space Down Return; apply
check "a larger maximum allows a larger default" "$(saved MaxSize) $(saved Size)" "1152x864 1152x864"
press Tab space Up Return Tab space; shot too-large
press Down Return; apply                      # past the larger ones, which are grey, to the first
check "a default above the maximum can't be chosen" "$(saved MaxSize) $(saved Size)" "1024x768 last"
press Tab Tab space Down Down Return; apply
check "from the last size back to a fixed one" "$(saved Size)" 1024x768
press Tab Tab Tab Right space           # the browser's own colours
press Tab Right space                   # no restart
press Tab space                         # no JPEG
press Tab space                         # no BTTF in the name
apply; shot filled
press alt+F4
check "closes" "$(sgi pgrep -c -f bttf-settings || true)" 0
check "saves every setting" "$(sgi grep -v -e Warned -e Something .bttf-client | sort)" "$(printf 'Colours: no\nHost: ws-browser\nKey: %s\nMaxSize: 1024x768\nNameBTTF: no\nRestart: no\nSize: 1024x768\nViewer: -exact' "$(cat "$t/key")")"
check "keeps lines it doesn't know" "$(sgi grep -e Warned -e Something .bttf-client)" "$(printf 'Warned: yes\nSomething Else: 1')"
check "only the owner can read the file" "$(sgi stat -c %a .bttf-client)" 600

echo "--- a key pasted with more lines, and a reset"
key() { sgi sed -n 's/^Key: //p' .bttf-client; }
sgi cp .bttf-client good
sgi chmod 644 .bttf-client
# mwm puts each new window a little further down; a new one starts over.
sgi sh -c 'rm -f /tmp/.X0-lock /tmp/.X11-unix/X0'; docker restart -t 1 ws-sgi >/dev/null; sleep 2
docker exec -d -e DISPLAY=:0 ws-sgi sh -c 'w/bttf -settings >> settings.log 2>&1'
sleep 3
check "makes a readable file private" "$(sgi stat -c %a .bttf-client)" 600
shot exposed
printf 'aaaaaaaaaaaaaaaaaaaa\nHost: evil' | docker exec -i -e DISPLAY=:0 ws-sgi sh -c 'cat > p; xclip -i p'
sgi xdotool mousemove 300 187 click 2; sleep 1
press Tab; apply
shot pasted
check "refuses the pasted key" "$(sgi cat .bttf-client)" "$(sgi cat good)"
sgi xdotool mousemove 300 187 click 1
press End ctrl+slash BackSpace
sgi xdotool type ant-bee
field() { press ctrl+slash; sgi timeout 5 xclip -o -selection primary; press ctrl+backslash End; }
check "hides what is typed" "$(field)" "*******"
sgi xdotool mousemove 423 187 click 1; sleep 1; shot shown
check "Show shows it" "$(field)" ant-bee
sgi xdotool type -- -cow
check "and what is typed next" "$(field)" ant-bee-cow
sgi xdotool mousemove 423 187 click 1; sleep 1
check "hides it again" "$(field)" "***********"
check "has not saved it yet" "$(key)" "$(cat "$t/key")"
press Tab
check "nor when leaving the field" "$(key)" "$(cat "$t/key")"
apply
check "saves another key, a short one" "$(key)" ant-bee-cow
sgi xdotool mousemove 300 187 click 1
check "the saved key is hidden" "$(field)" "***-***-***"
sgi xdotool mousemove 423 187 click 1; sleep 1; shot saved
check "Show shows the saved key" "$(field)" ant-bee-cow
apply
check "and applying it changes nothing" "$(key)" ant-bee-cow
sgi xdotool mousemove 423 187 click 1; sleep 1; sgi xdotool mousemove 300 187 click 1
check "and it can be hidden again" "$(field)" "***-***-***"
apply
check "the stars are never saved" "$(key)" ant-bee-cow
sgi xdotool mousemove 300 187 click 1; press End BackSpace
check "deleting from the stars deletes them all" "$(field)" ""
apply
check "and an empty field keeps the key" "$(key)" ant-bee-cow
sgi xdotool mousemove 300 187 click 1; press End; sgi xdotool type --delay 1 dog-elk-fox; apply
check "typing after the stars replaces the key" "$(key)" dog-elk-fox
sgi xdotool mousemove 300 187 click 1; press End; sgi xdotool type 'gnu*-hen'; apply; shot star
check "a key with a star is not saved" "$(key)" dog-elk-fox
sgi sh -c 'echo "Port: 7777" >> .bttf-client'      # changed elsewhere meanwhile
sgi xdotool mousemove 399 421 click 1; sleep 1; shot reset
press Return; apply
check "a reset brings back the old settings" "$(sgi sort .bttf-client)" "$(sgi sort good)"
check "leaves no other files" "$(sgi sh -c 'ls -d .bttf-client*')" .bttf-client
press Tab space Up Return; sgi xdotool mousemove 323 421 click 1; sleep 1
check "Cancel forgets what was not applied" "$(sgi sort .bttf-client; sgi pgrep -c -f bttf-settings || true)" "$(sgi sort good; echo 0)"

docker exec -d -e DISPLAY=:0 ws-sgi sh -c 'w/bttf > open.log 2>&1; echo "exit $?" >> open.log'
for _ in $(seq 40); do [ -z "$(window)" ] || break; sleep 1; done; sleep 3
check "the browser opens at that size" "$(window)" "First page - Chromium 1024x768"
shot open
check "the viewer was told not to use JPEG" "$(sgi ps -eo args | grep "^bttf-viewer" | grep -c . || true) $(sgi ps -eo args | grep "^bttf-viewer" | grep -c -- -nojpeg || true)" "1 1"
check "the desktop's colours were not sent" "$(sgi sh -c "import -silent -window root -depth 8 -format %c histogram:info:- | grep -c -i '#c01010'" || true)" 0
check "no secret in the process list" "$(sgi ps -ef | grep -c -F "$(cat "$t/key")" || true)" 0

echo "--- a small screen"
small() { docker exec -i -e DISPLAY=:1 -e HOME=/home/sgi/small ws-sgi "$@"; }
docker exec -d ws-sgi sh -c 'Xvfb :1 -screen 0 1024x768x8 >/dev/null 2>&1 & sleep 1; exec mwm -display :1'
sgi sh -c 'mkdir small; umask 077; printf "Host: x\nKey: ant-bee-cow\n" > small/.bttf-client'; sleep 2
docker exec -d -e DISPLAY=:1 -e HOME=/home/sgi/small ws-sgi sh -c 'w/bttf -settings > small.log 2>&1'; sleep 3
[ -z "$pictures" ] || small import -silent -window root png:- > "$pictures/small.png"
# From the preset, the largest that fits, one further down is the first entry again.
for k in Tab Tab Tab space Up Down Return; do small xdotool key $k; sleep 0.3; done
small xdotool mousemove 247 421 click 1; sleep 1; small xdotool mousemove 300 187 click 1
check "the preset is the largest size that fits" "$(small sed -n 's/^MaxSize: //p' small/.bttf-client)" 1024x768
for k in Tab space Down Return; do small xdotool key $k; sleep 0.3; done
small xdotool mousemove 247 421 click 1; sleep 1
check "and nothing larger is offered" "$(small sed -n 's/^MaxSize: //p' small/.bttf-client)" none
[ $fail = 0 ] || sgi sh -c 'tail -n 5 *.log'
exit $fail
