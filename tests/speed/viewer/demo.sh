#!/bin/bash
# Demo by eye: today's method against the viewer on the SGI, at 100 and 10 Mb, then the browser's colours.
# A box on the SGI names what is showing. Its Next button moves on, Quit ends the demo.
# usage: C="ssh root@DOCKER_HOST" SGI=HOST SGIUSER=NAME ./demo.sh ["METHOD LINK" ...]
C=${C:?}; SGI=${SGI:?}; N=${N:-nvtest}; GEO=${GEO:-+600+60}; HOST=${HOST:?address of the Docker host}
R(){ rsh -l "$SGIUSER" "$SGI" "$1" </dev/null; }
cap(){ $C "P=\$(docker inspect -f '{{.State.Pid}}' $N); nsenter -t \$P -n tc qdisc del dev eth0 root 2>/dev/null; [ $1 = full ] || nsenter -t \$P -n tc qdisc add dev eth0 root tbf rate ${1}mbit burst 64k latency 50ms"; }
stopv(){ R "sh -c 'test -f vncviewer-test/pid && kill \`cat vncviewer-test/pid\`; rm -f vncviewer-test/pid'"; $C "docker exec $N pkill xtightvncviewer"; }
content='while :; do xdotool key ctrl+l; xdotool type --delay 5 "https://en.wikipedia.org/wiki/Silicon_Graphics"; xdotool key Return; sleep 4; xdotool mousemove 640 600; for i in $(seq 60); do xdotool click 5; sleep 0.1; done; sleep 1; xdotool key ctrl+l; xdotool type --delay 5 "file:///tmp/video.html"; xdotool key Return; sleep 12; done'
stopc(){ $C "docker exec $N pkill -f [s]eq.60; docker exec -e DISPLAY=:1 $N sh -c 'sleep 1; xdotool key ctrl+l; xdotool type --delay 5 https://en.wikipedia.org/wiki/Silicon_Graphics; xdotool key Return'"; }
trap 'stopc; stopv; cap full' EXIT
[ $# -gt 0 ] || set -- "today 100" "new 100" "today 10" "new 10" "colours 100"
$C "docker exec -d -e DISPLAY=:1 $N sh -c '$content'"
n=0
for step in "$@"; do n=$((n+1)); read -r m l <<<"$step"; stopv; cap $l; sleep 1
	case $l in full) s="full speed";; *) s="$l Mb";; esac
	if [ $m = today ]; then t="TODAY plus scroll detection, no viewer on the SGI"; $C "docker exec -d $N show-browser $SGI:0 -passwd /pw -geometry $GEO"
	else
		opt="-quality 2"; case $m in
		exact) t="NEW VIEWER ON THE SGI, no JPEG"; opt=-nojpeg;;
		colours) t="NEW VIEWER ON THE SGI, IRIX-style grey"; s="Nothing moves by itself: try the menus and the scroll bar"; stopc;;
		*) t="NEW VIEWER ON THE SGI";;
		esac
		R "sh -c 'cd vncviewer-test; DISPLAY=:0; export DISPLAY; nohup ./bttf-viewer -title %s -x11cursor -encodings \"copyrect tight\" -compresslevel 1 $opt -geometry $GEO -passwd pw $HOST::5907 > demo.log 2>&1 & echo \$! > pid'"; fi
	a=$(R "sh -c 'DISPLAY=:0; export DISPLAY; xset s reset; /usr/bin/X11/xconfirm -geometry +20+500 -header \"Browser demo $n of $#\" -t \"$t\" -t \"$s\" -b Next -b Quit'")
	[ "$a" = Quit ] && break
done
