#!/bin/sh
# Checks that the container stops when its own display can't start, and goes on when it can.
# usage: tests/server/start.sh [IMAGE]     (built with: docker build -t bttf-test-server server)
set -eu
image=${1:-bttf-test-server}; name=bttf-start-$$; fail=0
trap 'docker rm -f $name >/dev/null 2>&1 || true' EXIT
run() { docker run -d --name $name --init -e DISPLAY=none.invalid:0 -e GEOMETRY="$1" --entrypoint sh "$image" -c "$2" >/dev/null; }
check() { if [ "$2" = "$3" ]; then echo "ok: $1"; else echo "FAIL: $1: got '$2', wanted '$3'"; docker logs $name 2>&1 | tail -5; fail=1; fi; }

run wrong 'exec start'
n=0; while [ $n -lt 20 ] && [ "$(docker inspect -f '{{.State.Running}}' $name)" = true ]; do sleep 1; n=$((n + 1)); done
check "a wrong size stops the container" "$(docker inspect -f '{{.State.Running}} {{.State.ExitCode}}' $name)" "false 1"
check "it says why" "$(docker logs $name 2>&1 | grep -c '^start: the browser.s display could not start')" 1
docker rm -f $name >/dev/null

# A stand-in for what comes after the display, as there is no window to open here.
run 800x600 'mkdir /tmp/b; for f in openbox apply-palette; do ln -s /bin/true /tmp/b/$f; done
	printf "#!/bin/sh\nxdpyinfo | grep dimensions; sleep 1\n" >/tmp/b/show-browser
	printf "#!/bin/sh\necho opens \"\$@\"\n" >/tmp/b/start-chromium; chmod +x /tmp/b/*r /tmp/b/start-chromium; PATH=/tmp/b:$PATH; export PATH
	(start --flag); rm -f /tmp/.X1-lock; pkill Xvnc; sleep 1; exec start --flag http://page.example/'
docker wait $name >/dev/null
check "it opens the start page" "$(docker logs $name 2>&1 | grep '^opens' | head -1)" "opens --flag https://duckduckgo.com/"
check "or the page that was asked for" "$(docker logs $name 2>&1 | grep '^opens' | tail -1)" "opens --flag http://page.example/"
check "a right size goes on" "$(docker logs $name 2>&1 | grep -c '800x600 pixels')" 2
exit $fail
