#!/bin/sh
# Opens the browser through the launcher, with a second container as the SGI.
# usage: tests/launcher-e2e.sh BUILD [PICTURES]
# With NO_BUILD=1 it tests the image that IMAGE names, as it is.
# BUILD is made by viewer/fetch.sh. Screenshots go to PICTURES. Needs Docker on Linux.
set -eu
build=$(cd "$1" && pwd); pictures=${2:-}; cd "$(dirname "$0")/.."; root=$PWD
[ -z "$pictures" ] || { mkdir -p "$pictures"; pictures=$(cd "$pictures" && pwd); }
image=${IMAGE:-whisperer-launcher}
[ -n "${NO_BUILD:-}" ] || docker build -q -t "$image" docker >/dev/null
docker build -q -t whisperer-sgi - <<'D' >/dev/null
FROM debian:13-slim
RUN apt-get update && apt-get install -y --no-install-recommends gcc libc6-dev libxaw7-dev libjpeg-dev zlib1g-dev \
	mwm xvfb xdotool imagemagick x11-utils x11-apps procps && rm -rf /var/lib/apt/lists/* && useradd -m sgi
# A stand-in for IRIX's dialog: it presses Continue, and prints errors as in a shell.
RUN mkdir -p /usr/bin/X11 && printf '%s\n' '#!/bin/sh' 'echo "$*" >> /home/sgi/dialogs' 'case "$*" in *"-icon error"*) exit 0;; esac' 'echo Continue' > /usr/bin/X11/xconfirm && chmod 755 /usr/bin/X11/xconfirm
USER sgi
WORKDIR /home/sgi
D
t=$(mktemp -d)
clean() { docker rm -f wl-browser wl-sgi >/dev/null 2>&1 || true; docker network rm wl-net >/dev/null 2>&1 || true; }
trap 'clean; rm -rf "$t"' EXIT
clean; docker network create wl-net >/dev/null
docker run -d --name wl-browser --user root --network wl-net --init --shm-size=1g \
	--security-opt seccomp="$root/docker/seccomp.json" --security-opt no-new-privileges \
	-e PASSWORD_SECONDS=15 "$image" 'data:text/html,<title>First page</title><body bgcolor=3a7bd5>one' >/dev/null
docker run -d --name wl-sgi --network wl-net --init -v "$build/tuned:/src:ro" -v "$root:/repo:ro" whisperer-sgi \
	sh -c 'Xvfb :0 -screen 0 1600x1200x24 >/dev/null 2>&1 & sleep 1; exec mwm -display :0' >/dev/null

sgi() { docker exec -i -e DISPLAY=:0 wl-sgi "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok: $1"; else echo "FAIL: $1"; echo "  got:    $2"; echo "  wanted: $3"; fail=1; fi; }
shot() { [ -z "$pictures" ] || sgi import -silent -window root png:- > "$pictures/$1.png"; }
window() { sgi sh -c 'xwininfo -root -tree | sed -n "s/.*\"\(.*\)\": (\"vncviewer-tuned.*)  *\([0-9]*x[0-9]*\)+.*/\1 \2/p"'; }
wait_window() { for _ in $(seq 60); do w=$(window); [ -z "$w" ] || break; sleep 1; done; sleep 3; window; }
colour() { sgi sh -c "import -silent -window root -depth 8 -format %c histogram:info:- | sed -n 's/^ *\([0-9]*\):.*$1.*/\1/Ip' | head -1"; }
scheme() { sgi sh -c "mkdir -p schemes/$1; cat > schemes/$1/BaseColorPalette; printf '*scheme: $1\n' > .Sgiresources"; }

sgi sh -c 'set -e; cp -r /src w; cd w/vncviewer; sed -i "s/output_components != 4/output_components != 3/" tight.c
gcc -std=gnu89 -fcommon -w -O1 -I../include -I../libvncauth -I. -o ../vncviewer-tuned argsresources.c caps.c colour.c cursor.c \
	desktop.c dialogs.c fullscreen.c listen.c misc.c popup.c rfbproto.c selection.c shm.c sockets.c tunnel.c vncviewer.c ../libvncauth/*.c \
	-DMITSHM -lXaw -lXmu -lXt -lXext -lX11 -ljpeg -lz
cd ..; cp /repo/viewer/browser .; gcc -O1 -DSCHEMES="\"/home/sgi/schemes\"" -o chromium /repo/launcher/chromium.c -lX11'

for _ in 1 2 3 4 5 6 7 8 9 10; do docker exec wl-browser show-key > "$t/key" 2>/dev/null && break; sleep 1; done
check "makes a key of its own" "$(grep -c -x '[a-z]\{3,9\}-[a-z]\{3,9\}-[a-z]\{3,9\}' "$t/key")" 1
docker restart -t 2 wl-browser >/dev/null; sleep 2
check "keeps it after a restart" "$(docker exec wl-browser show-key)" "$(cat "$t/key")"
check "only root can read it" "$(docker exec wl-browser stat -c '%U %a' /var/lib/irix-bttf /var/lib/irix-bttf/key | tr '\n' ' ')" "root 700 root 600 "

scheme One <<'P'
#ifdef GAMMA_1_0
#define BasicBackground #a0b8a0
#define TextFieldBackground #e0d0b0
#endif
#ifdef GAMMA_2_4
#define BasicBackground #204020
#endif
P
sgi w/chromium -setup wl-browser < "$t/key" >/dev/null
docker exec -d -e DISPLAY=:0 wl-sgi sh -c 'w/chromium > first.log 2>&1; echo "exit $?" >> first.log'
check "opens with the page's title, at the default size" "$(wait_window)" "First page - Chromium 1280x960"
shot one
check "uses the SGI's colours" "$([ "0$(colour '#a0b8a0')" -gt 10000 ] && echo yes)" yes
check "draws the page" "$([ "0$(colour '#3a7bd5')" -gt 100000 ] && echo yes)" yes
# The host's view: a sandboxed page has its own user namespace.
check "Chromium's sandbox is on" "$(
	set -- $(docker top wl-browser -eo pid,args | awk '/--type=renderer/ {print $1}')
	[ $# -gt 0 ] || echo "no page process"
	for p; do [ "$(readlink "/proc/$p/ns/user")" != "$(readlink /proc/self/ns/user)" ] || echo "page process without"; done
	docker top wl-browser -eo pid,args | grep -o -e --no-sandbox | head -1)" ""
check "no secret in the process list" "$(sgi ps -ef | grep -c -F "$(cat "$t/key")" || true)" 0
before=$(docker exec wl-browser cksum /home/browser/.config/vnc-password); sleep 12
check "the VNC password is replaced once its time is up" "$([ "$before" != "$(docker exec wl-browser cksum /home/browser/.config/vnc-password)" ] && echo yes)" yes

echo "--- a second launch, with another scheme and size"
scheme Two <<'P'
#define BasicBackground #303048
#define TextForeground #ffffff
P
sgi sh -c 'echo "Size: 1024x768" >> .irix-bttf'
docker exec -d -e DISPLAY=:0 wl-sgi sh -c 'w/chromium > second.log 2>&1; echo "exit $?" >> second.log'
sleep 6
check "replaces the first window, resized" "$(wait_window)" "First page - Chromium 1024x768"
shot two
check "changes to the new colours" "$([ "0$(colour '#303048')" -gt 10000 ] && echo yes)" yes
check "warned once about the network" "$(sgi grep -c unencrypted dialogs)" 1
check "the first launcher ended quietly" "$(sgi tail -1 first.log)" "exit 0"

echo "--- what it refuses"
check "a wrong key" "$(sgi sh -c 'mkdir -p other; echo 00000000000000000000 | HOME=$PWD/other w/chromium -setup wl-browser >/dev/null; HOME=$PWD/other w/chromium 2>&1')" \
	"chromium: The container refused: The key or the message was not accepted."
check "the viewer without the launcher" "$(sgi sh -c 'echo password | timeout 20 w/browser wl-browser::5901 -autopass 2>&1 | grep -c -i "authentication fail"' || true)" 1
check "the window is still there" "$(window)" "First page - Chromium 1024x768"

check "the browser's user can't read the key" "$(docker exec -u browser wl-browser sh -c 'show-key; cat /var/lib/irix-bttf/key /proc/[0-9]*/fd/0 2>/dev/null' < /dev/null | grep -c -F "$(cat "$t/key")" || true)" 0
check "nothing runs as root but Docker's init" "$(docker exec -u browser wl-browser sh -c 'for p in /proc/[0-9]*; do [ "$(sed -n "s/^Uid:.\([0-9]*\).*/\1/p" $p/status 2>/dev/null)" != 0 ] || cat $p/comm; done')" docker-init
# Real, effective, saved and file system ids, then the groups, capability sets and the lock against new rights.
check "root can't be regained" "$(docker exec wl-browser sh -c 'for p in /proc/[0-9]*; do grep -q "serve-[l]auncher" $p/cmdline && cat $p/status; done' \
	| grep -E '^(Uid|Gid|Groups|Cap...|NoNewPrivs):' | tr -s '\t ' ' ' | sort -u | tr '\n' ';')" \
	"CapAmb: 0000000000000000;CapBnd: 0000000000000000;CapEff: 0000000000000000;CapInh: 0000000000000000;CapPrm: 0000000000000000;Gid: 1000 1000 1000 1000;Groups: 1000 ;NoNewPrivs: 1;Uid: 1000 1000 1000 1000;"

echo "--- closing and reopening"
sgi sh -c 'xdotool search --class vncviewer-tuned windowkill' >/dev/null 2>&1 || true
sleep 1
check "closing the window keeps the browser" "$(docker exec wl-browser sh -c 'cat /proc/[0-9]*/comm 2>/dev/null | grep -c "^chromium$"' | sed 's/^[1-9].*/running/')" running
docker exec -d -e DISPLAY=:0 wl-sgi sh -c 'w/chromium > third.log 2>&1; echo "exit $?" >> third.log'
check "opens again" "$(wait_window)" "First page - Chromium 1024x768"
docker exec wl-browser sh -c 'pkill -TERM -o -x chromium 2>/dev/null || kill $(grep -lx chromium /proc/[0-9]*/comm | head -1 | cut -d/ -f3)'
sleep 5
check "quitting the browser closes the window" "$(window)" ""
docker exec -d -e DISPLAY=:0 wl-sgi sh -c 'w/chromium > fourth.log 2>&1; echo "exit $?" >> fourth.log'
check "starts the browser again" "$(wait_window | sed 's/.* //')" "1024x768"
docker logs wl-browser 2>&1 | grep serve-launcher
check "no secret in the container's log" "$(docker logs wl-browser 2>&1 | grep -c -F "$(cat "$t/key")" || true)" 0
[ $fail = 0 ] || sgi sh -c 'for f in *.log; do echo "$f"; tail -n 5 $f; done'
exit $fail
