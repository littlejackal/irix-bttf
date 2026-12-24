#!/bin/bash
# Measures the browser image at several CPU and memory limits, and prints a
# results table for docs/hardware-requirements.md.
#
# usage: bench.sh [-d HOST:0] [-s "CPUS:MEMORY ..."] [-q]
#   -d  draw on this X display. Default: a stand-in display on this machine,
#       which needs no SGI but takes some CPU time of its own.
#   -s  limits to test, such as "1:1g 2:2g". Default: those that fit this machine.
#   -q  quick: skip Speedometer, which takes a few minutes per limit.
#
# Needs only bash, and Docker with cgroup v2. About 80 seconds per limit, plus Speedometer.
set -u
cd "$(dirname "$0")" || exit 1
display= specs= quick=
while getopts d:s:q o; do
	case $o in d) display=$OPTARG ;; s) specs=$OPTARG ;; q) quick=1 ;; *) exit 2 ;; esac
done

[ "$(docker info -f '{{.CgroupVersion}}')" = 2 ] || { echo "This needs a Docker host with cgroup v2" >&2; exit 1; }

id=cwbench$$
article=https://en.wikipedia.org/wiki/Silicon_Graphics
sites="https://github.com/torvalds/linux https://www.bbc.com/news https://www.youtube.com/ https://www.openstreetmap.org/"
mkdir -p out
results=out/$(date +%Y%m%d-%H%M%S)-$(hostname -s 2>/dev/null || uname -n).md

cleanup() {
	docker rm -f $id-browser $id-driver $id-screen >/dev/null 2>&1
	docker network rm $id >/dev/null 2>&1
}
trap cleanup EXIT
trap 'exit 130' INT TERM

echo "Building images" >&2
docker build -q -t bttf-test-server ../../../server >/dev/null &&
	docker build -q -t bttf-test-bench -f Dockerfile .. >/dev/null || exit 1

cores=$(docker info -f '{{.NCPU}}')
mem=$(docker info -f '{{.MemTotal}}')
if [ -z "$specs" ]; then
	for s in 1:1 1:2 2:2 2:4 4:4 4:8; do
		# Machines sold as "4 GB" report a little less, so allow for that.
		[ "${s%:*}" -le "$cores" ] && [ $((${s#*:} * 900000000)) -le "$mem" ] && specs="$specs ${s}g"
	done
fi
[ "$(docker info -f '{{.MemoryLimit}}')" = true ] || echo "Memory limits are off in this kernel, so the memory column means nothing." >&2
[ -n "$specs" ] || { echo "No default limit fits this machine; use -s" >&2; exit 1; }

machine() {
	. /etc/os-release
	model=$( (tr -d '\0' </proc/device-tree/model || cat /sys/class/dmi/id/product_name) 2>/dev/null)
	cpu=$(LC_ALL=C lscpu | sed -n 's/^Model name: *//p' | head -1)
	speed=$(cat /sys/class/net/e*/speed 2>/dev/null | sort -n | tail -1)
	echo "- Machine: ${model:-unknown}"
	echo "- CPU: ${cpu:-unknown}, $cores cores"
	echo "- Memory: $(awk "BEGIN{printf \"%.1f\", $mem/2^30}") GiB"
	echo "- OS: $PRETTY_NAME, kernel $(uname -r), $(uname -m), $(getconf PAGESIZE)-byte pages"
	echo "- Docker $(docker version -f '{{.Server.Version}}'), $(docker run --rm --entrypoint chromium bttf-test-server --version 2>/dev/null)"
	echo "- Ethernet link: ${speed:-unknown} Mb/s"
	echo "- Display: ${display:-stand-in on the same machine}"
	echo "- Date: $(date +%F)"
}

browser() { docker exec $id-browser "$@"; }
driver() { docker exec $id-driver "$@"; }
cpu_us() { browser awk '/^usage_usec/{print $2}' /sys/fs/cgroup/cpu.stat; }
sent() { browser awk '/eth0/{sub(/.*:/,""); print $9}' /proc/net/dev; }
open_page() { driver drive load "$1" 2>>out/errors.log; }
calc() { awk "BEGIN{printf \"$1\", $2}"; }
kills() { browser awk '/^oom_kill /{print $2}' /sys/fs/cgroup/memory.events 2>/dev/null || echo 0; }

# measure SECONDS WIDTH: watches a strip that wide in the middle of the window. In a wide one,
# a frame that arrives in pieces can count twice; a narrow one misses frames that look alike there.
# Sets $fps (frames reaching the display), $used (cores), $rate (MB/s)
measure() {
	local c0 c1 b0 b1 t0 t1 line
	t0=$(date +%s%N) c0=$(cpu_us) b0=$(sent)
	line=$(driver fps "$1" "$screen@$((X + 340)),$((Y + 500)),$2,1")
	c1=$(cpu_us) b1=$(sent) t1=$(date +%s%N)
	fps=$(awk '{printf "%.0f", $2}' <<<"$line")
	used=$(calc %.2f "($c1-$c0)*1000/($t1-$t0)")
	rate=$(calc %.0f "($b1-$b0)*1000/($t1-$t0)")
}

run_spec() {
	local cpus=${1%:*} memory=${1#*:} t0 start idle load score="-" scroll=failed anim=failed video=failed tabs note=
	cleanup
	docker network create $id >/dev/null || return 1
	if [ -n "$display" ]; then
		screen=$display
	else
		screen=screen:9
		docker run -d --init --name $id-screen --network $id --network-alias screen bttf-test-bench \
			Xvfb :9 -screen 0 1400x1100x24 -listen tcp -ac >/dev/null || return 1
		for _ in $(seq 60); do
			docker exec $id-screen xdpyinfo -display :9 >/dev/null 2>&1 && break
			sleep 0.5
		done
	fi

	t0=$(date +%s%N)
	docker run -d --init --name $id-browser --network $id --shm-size=1g \
		--cpus "$cpus" --memory "$memory" --memory-swap "$memory" \
		--security-opt seccomp="$PWD/../../../server/seccomp.json" --security-opt no-new-privileges \
		-e DISPLAY=$screen bttf-test-server \
		--remote-debugging-port=9222 --user-data-dir=/tmp/profile "$article" >/dev/null || return 1
	# Shares the browser's network, so it can reach the debugging port and serve test pages.
	docker run -d --init --name $id-driver --network container:$id-browser bttf-test-bench \
		python3 -m http.server -d /pages 8000 >/dev/null || return 1
	for _ in $(seq 240); do
		window=$(driver xwininfo -display $screen -root -tree 2>/dev/null | awk '/"bttf-/{print $1; exit}')
		[ -n "$window" ] && break
		sleep 0.25
	done
	if [ -z "$window" ] || ! driver drive wait 2>>out/errors.log; then
		docker logs $id-browser >>out/errors.log 2>&1
		echo "| $cpus | $memory | did not start | | | | | | | | |"
		return
	fi
	start=$(calc %.0f "($(date +%s%N)-$t0)/1e9")
	read -r X Y < <(driver xwininfo -display $screen -id "$window" |
		awk '/Absolute.*X/{x=$NF} /Absolute.*Y/{y=$NF} END{print x, y}')

	sleep 10
	measure 10 40; idle=$used
	if load=$(open_page "$article"); then
		load="$load s"
		sleep 3
		docker exec -d $id-driver drive scroll 10; sleep 1
		measure 8 40; scroll="$fps ($used, $rate MB/s)"
		sleep 2
	else
		load=failed
	fi
	if open_page http://localhost:8000/anim.html >/dev/null; then
		sleep 4; measure 10 40; anim="$fps ($used, $rate MB/s)"
	fi
	if open_page http://localhost:8000/video.html >/dev/null; then
		sleep 4; measure 10 600; video="$fps ($used)"
	fi
	if [ -z "$quick" ]; then
		score=$(driver drive speedometer 2>>out/errors.log) || score=failed
	fi
	open_page "$article" >/dev/null && driver drive tabs $sites 2>>out/errors.log || note=" (a page failed)"
	sleep 8
	# What the browser itself holds; the kernel can drop the rest, which is file cache.
	tabs=$(browser awk '/^(anon|shmem|kernel) /{s+=$2} END{if(s) printf "%.1f GB", s/1e9}' /sys/fs/cgroup/memory.stat 2>/dev/null)
	[ "$(kills)" -gt 0 ] && note="$note (ran out: $(kills) killed)"
	echo "| $cpus | $memory | $start s | $idle | $load | $scroll | $anim | $video | $score | ${tabs:-n/a}$note |"
}

{
	machine
	echo
	echo "| Cores | Memory | Start | Idle cores | Page load | Scroll fps (cores, network) | Full-page animation fps (cores, network) | 720p30 video fps (cores) | Speedometer 3.1 | Memory with 5 tabs |"
	echo "|---|---|---|---|---|---|---|---|---|---|"
	for spec in $specs; do
		echo "Testing $spec" >&2
		run_spec "$spec"
	done
} | tee "$results"
echo "Saved to tests/speed/limits/$results" >&2
