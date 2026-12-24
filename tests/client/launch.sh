#!/bin/sh
# Opens the browser through the launcher, with a second container as the SGI.
# usage: tests/client/launch.sh BUILD [PICTURES]
# With NO_BUILD=1 it tests the image that IMAGE names, as it is.
# BUILD is made by client/viewer/fetch.sh. Screenshots go to PICTURES. Needs Docker on Linux.
set -eu
build=$(cd "$1" && pwd); pictures=${2:-}; cd "$(dirname "$0")/../.."; root=$PWD
[ -z "$pictures" ] || { mkdir -p "$pictures"; pictures=$(cd "$pictures" && pwd); }
image=${IMAGE:-bttf-test-server}
[ -n "${NO_BUILD:-}" ] || docker build -q -t "$image" server >/dev/null
docker build -q -t bttf-test-sgi - <<'D' >/dev/null
FROM debian:13-slim
RUN apt-get update && apt-get install -y --no-install-recommends gcc libc6-dev libmotif-dev libxaw7-dev libjpeg-dev zlib1g-dev \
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
	--security-opt seccomp="$root/server/seccomp.json" --security-opt no-new-privileges \
	-e PASSWORD_SECONDS=15 "$image" 'data:text/html,<title>First page</title><body bgcolor=3a7bd5>one' >/dev/null
docker run -d --name wl-sgi --network wl-net --init -v "$build/tuned:/src:ro" -v "$root:/repo:ro" bttf-test-sgi \
	sh -c 'Xvfb :0 -screen 0 1600x1200x24 >/dev/null 2>&1 & sleep 1; exec mwm -display :0' >/dev/null

sgi() { docker exec -i -e DISPLAY=:0 wl-sgi "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok: $1"; else echo "FAIL: $1"; echo "  got:    $2"; echo "  wanted: $3"; fail=1; fi; }
shot() { [ -z "$pictures" ] || sgi import -silent -window root png:- > "$pictures/$1.png"; }
window() { sgi sh -c 'xwininfo -root -tree | sed -n "s/.*\"\(.*\)\": (\"bttf-viewer.*)  *\([0-9]*x[0-9]*\)+.*/\1 \2/p" | grep -v " 1x1$"' || true; }
wait_window() { for _ in $(seq 60); do w=$(window); [ -z "$w" ] || break; sleep 1; done; sleep 3; window; }
colour() { sgi sh -c "import -silent -window root -depth 8 -format %c histogram:info:- | sed -n 's/^ *\([0-9]*\):.*$1.*/\1/Ip' | head -1"; }
scheme() { sgi sh -c "mkdir -p schemes/$1; cat > schemes/$1/BaseColorPalette; printf '*scheme: $1\n' > .Sgiresources"; }

sgi /repo/tests/client/build.sh

for _ in 1 2 3 4 5 6 7 8 9 10; do docker exec wl-browser show-key > "$t/key" 2>/dev/null && break; sleep 1; done
check "makes a key of its own" "$(grep -c -x '[a-z]\{3,9\}-[a-z]\{3,9\}-[a-z]\{3,9\}' "$t/key")" 1
docker restart -t 2 wl-browser >/dev/null; sleep 2
check "keeps it after a restart" "$(docker exec wl-browser show-key)" "$(cat "$t/key")"
check "only root can read it" "$(docker exec wl-browser stat -c '%U %a' /var/lib/bttf-server /var/lib/bttf-server/key | tr '\n' ' ')" "root 700 root 600 "

scheme One <<'P'
#ifdef GAMMA_1_0
#define BasicBackground #a0b8a0
#define TextFieldBackground #e0d0b0
#endif
#ifdef GAMMA_2_4
#define BasicBackground #204020
#endif
P
sgi w/bttf -setup wl-browser < "$t/key" >/dev/null
docker exec -d -e DISPLAY=:0 wl-sgi sh -c 'w/bttf > first.log 2>&1; echo "exit $?" >> first.log'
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
browser_pid() { docker top wl-browser -eo pid,args | awk '/chromium/ && !/--type=/ && !/serve-client|crashpad|awk/ {print $1; exit}'; }
old=$(browser_pid)
scheme Two <<'P'
#define BasicBackground #303048
#define TextForeground #ffffff
P
named() { docker exec wl-browser sh -c 'for p in /proc/[0-9]*; do tr "\\0" "\\n" < $p/cmdline; done 2>/dev/null | grep -c "^--user-agent=Mozilla.*Chrome/[1-9][0-9]*\.0\.0\.0 .*BTTF"' | sed 's/^[1-9].*/yes/' || true; }
check "names BTTF to websites" "$(named)" yes
sgi sh -c 'printf "Size: 1024x768\nNameBTTF: no\n" >> .bttf-client'
docker exec -d -e DISPLAY=:0 wl-sgi sh -c 'w/bttf > second.log 2>&1; echo "exit $?" >> second.log'
sleep 6
check "replaces the first window, resized" "$(wait_window)" "First page - Chromium 1024x768"
shot two
check "changes to the new colours" "$([ "0$(colour '#303048')" -gt 10000 ] && echo yes)" yes
check "restarts the browser for the new scrollbars" "$([ -n "$old" ] && [ "$(browser_pid)" != "$old" ] && echo yes)" yes
check "and no longer names BTTF, as the settings say" "$(named)" 0
check "warned once about the network" "$(sgi grep -c unencrypted dialogs)" 1
check "the first launcher ended quietly" "$(sgi tail -1 first.log)" "exit 0"

echo "--- what it refuses"
check "a wrong key" "$(sgi sh -c 'mkdir -p other; echo 00000000000000000000 | HOME=$PWD/other w/bttf -setup wl-browser >/dev/null; HOME=$PWD/other timeout 6 w/bttf 2>&1 | grep ^bttf')" \
	"bttf: The server refused: The key or the message was not accepted."
check "the viewer without the launcher" "$(sgi sh -c 'echo password | timeout 20 w/bttf-viewer -autopass wl-browser::5901 2>&1 | grep -c -i "authentication fail"' || true)" 1
check "the window is still there" "$(window)" "First page - Chromium 1024x768"

check "the browser's user can't read the key" "$(docker exec -u browser wl-browser sh -c 'show-key; cat /var/lib/bttf-server/key /proc/[0-9]*/fd/0 2>/dev/null' < /dev/null | grep -c -F "$(cat "$t/key")" || true)" 0
check "nothing runs as root but Docker's init" "$(docker exec -u browser wl-browser sh -c 'for p in /proc/[0-9]*; do [ "$(sed -n "s/^Uid:.\([0-9]*\).*/\1/p" $p/status 2>/dev/null)" != 0 ] || cat $p/comm; done')" docker-init
# Real, effective, saved and file system ids, then the groups, capability sets and the lock against new rights.
check "root can't be regained" "$(docker exec wl-browser sh -c 'for p in /proc/[0-9]*; do grep -q "serve-[c]lient" $p/cmdline && cat $p/status; done' \
	| grep -E '^(Uid|Gid|Groups|Cap...|NoNewPrivs):' | tr -s '\t ' ' ' | sort -u | tr '\n' ';')" \
	"CapAmb: 0000000000000000;CapBnd: 0000000000000000;CapEff: 0000000000000000;CapInh: 0000000000000000;CapPrm: 0000000000000000;Gid: 1000 1000 1000 1000;Groups: 1000 ;NoNewPrivs: 1;Uid: 1000 1000 1000 1000;"

echo "--- closing and reopening"
running() { docker exec wl-browser sh -c 'cat /proc/[0-9]*/comm 2>/dev/null | grep -c "^chromium$"' | sed 's/^[1-9].*/running/'; }
start() { docker exec -d -e DISPLAY=:0 wl-sgi sh -c "w/bttf > $1.log 2>&1; echo \"exit \$?\" >> $1.log"; }
# A site that shows whether it knows us. It sets a cookie with an end, as a login does.
docker exec -d -u browser wl-browser python3 -c '
from http.server import *
class H(BaseHTTPRequestHandler):
    def do_GET(self):
        known = "login=1" in (self.headers["Cookie"] or "")
        self.send_response(200)
        self.send_header("Content-Type", "text/html")
        self.send_header("Set-Cookie", "login=1; Max-Age=99999")
        self.end_headers()
        self.wfile.write(b"<title>%s</title>" % (b"known" if known else b"stranger"))
HTTPServer(("127.0.0.1", 8000), H).serve_forever()'
visit() { sgi xdotool key ctrl+l; sleep 0.5; sgi xdotool type http://127.0.0.1:8000/; sgi xdotool key Return; sleep 3; }
visit
check "a site doesn't know us yet" "$(window)" "stranger - Chromium 1024x768"
sgi pkill -KILL -f '^bttf|w/bttf'; sleep 3
check "a client that disappears leaves the browser running" "$(running)" running
same=$(browser_pid); start third
check "and its pages are still there" "$(wait_window)" "stranger - Chromium 1024x768"
check "in the same browser" "$(browser_pid)" "$same"
sleep 2; sgi xdotool key ctrl+q; sleep 4
check "closing the window closes the browser" "$(running)" 0
start fourth
check "the next start is a fresh one" "$(wait_window)" "First page - Chromium 1024x768"
sleep 2; sgi xdotool key alt+Left; sleep 2
check "without a history" "$(window)" "First page - Chromium 1024x768"
visit
check "but with the cookies" "$(window)" "known - Chromium 1024x768"
sgi xdotool key ctrl+q; sleep 0.3; start fifth; sleep 4
check "reopening at once works too" "$(wait_window)" "First page - Chromium 1024x768"
sleep 4
check "and the new browser stays" "$(running) $(window)" "running First page - Chromium 1024x768"
docker exec wl-browser sh -c 'pkill -TERM -o -x chromium 2>/dev/null || kill $(grep -lx chromium /proc/[0-9]*/comm | head -1 | cut -d/ -f3)'
sleep 5
check "quitting the browser closes the window" "$(window)" ""
docker exec -d -e DISPLAY=:0 wl-sgi sh -c 'w/bttf > sixth.log 2>&1; echo "exit $?" >> sixth.log'
check "starts the browser again" "$(wait_window | sed 's/.* //')" "1024x768"
docker logs wl-browser 2>&1 | grep serve-client
check "no secret in the container's log" "$(docker logs wl-browser 2>&1 | grep -c -F "$(cat "$t/key")" || true)" 0
[ $fail = 0 ] || sgi sh -c 'for f in *.log; do echo "$f"; tail -n 5 $f; done'
exit $fail
