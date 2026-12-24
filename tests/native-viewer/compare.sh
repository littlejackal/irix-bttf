#!/bin/bash
# Switch between the exact and JPEG settings of the viewer on the SGI, replaying the same video clip each time.
# usage: C="ssh root@DOCKER_HOST" HOST=DOCKER_HOST SGI=HOST SGIUSER=NAME ./compare.sh [LINK]
C=${C:?}; SGI=${SGI:?}; N=${N:-nvtest}; HOST=${HOST:?}; GEO=${GEO:-+600+60}; L=${1:-100}
R(){ rsh -l "$SGIUSER" "$SGI" "$1" </dev/null; }
cap(){ $C "P=\$(docker inspect -f '{{.State.Pid}}' $N); nsenter -t \$P -n tc qdisc del dev eth0 root 2>/dev/null; [ $1 = full ] || nsenter -t \$P -n tc qdisc add dev eth0 root tbf rate ${1}mbit burst 64k latency 50ms"; }
stopv(){ R "sh -c 'test -f vncviewer-test/pid && kill \`cat vncviewer-test/pid\`; rm -f vncviewer-test/pid'"; }
trap 'stopv; cap full' EXIT
stopv; cap $L; m=exact
while :; do
	if [ $m = exact ]; then t="EXACT PICTURE (step 5)"; opt=-nojpeg; else t="JPEG PICTURE (step 6)"; opt="-quality 2"; fi
	$C "docker exec -e DISPLAY=:1 $N sh -c 'xdotool key ctrl+l; xdotool type --delay 2 file:///tmp/video.html; xdotool key Return'" &
	R "sh -c 'cd vncviewer-test; DISPLAY=:0; export DISPLAY; nohup ./vncviewer-tuned -x11cursor -geometry $GEO -title \"Viewer on the SGI\" -passwd pw -encodings \"copyrect tight\" $opt -compresslevel 1 $HOST::5907 > demo.log 2>&1 & echo \$! > pid'"
	a=$(R "sh -c 'DISPLAY=:0; export DISPLAY; xset s reset; /usr/bin/X11/xconfirm -geometry +20+500 -header \"Video at $L Mb\" -t \"$t\" -b Switch -b Done'")
	case $a in Switch*) ;; *) break;; esac
	stopv; [ $m = exact ] && m=jpeg || m=exact
done
