#!/bin/bash
# Runs every display test, visibly, on an X display. Hold that machine's lock first.
# Usage: ./run.sh HOST:0
cd "$(dirname "$0")"; C=${1:?usage: run.sh HOST:0}; mkdir -p out
echo "@@1 drawing"
docker run --rm -e DISPLAY=$C vnctest x11perf -time 3 -repeat 2 -putimage500 -putimage100 -copywinwin500 -copypixwin500 2>&1 | grep trep
docker run -d --rm --name cwvnc --init --shm-size=1g --security-opt seccomp=$PWD/../../../server/seccomp.json --security-opt no-new-privileges -v $PWD/start.sh:/start.sh:ro -v $PWD/anim.html:/tmp/anim.html:ro fpstest /start.sh >/dev/null
sleep 6
docker exec -d -e DISPLAY=$C cwvnc sh -c 'exec xtightvncviewer -encodings "copyrect raw" -geometry +300+40 localhost:1 >/tmp/viewer.log 2>&1'
sleep 6
V="docker exec -e DISPLAY=:1 cwvnc"
w=$(docker exec -e DISPLAY=$C cwvnc sh -c 'xwininfo -id $(xwininfo -root -tree | grep TightVNC | head -1 | awk "{print \$1}")')
X0=$(awk '/Absolute.*X/{print $NF}' <<<"$w"); Y0=$(awk '/Absolute.*Y/{print $NF}' <<<"$w"); echo "window at $X0 $Y0"
tx(){ docker exec cwvnc awk '/eth0/{sub(/.*:/,"");print $9}' /proc/net/dev; }
go(){ $V xdotool key ctrl+l; $V xdotool type --delay 5 "$1"; $V xdotool key Return; }
both(){ a=$(tx); docker exec cwvnc fps $1 ":1@$2,$3,$4,$5" "$C@$((X0+$2)),$((Y0+$3)),$4,$5"; b=$(tx); echo "sent $(( (b-a)/($1*1000000) )) MB/s"; }
echo "@@2 scroll"; $V xdotool mousemove 640 600
$V sh -c 'for i in $(seq 90); do xdotool click 5; sleep 0.1; done' & sleep 0.5; both 7 300 300 600 2; wait
echo "@@3 anim"; go "file:///tmp/anim.html"; sleep 4; both 7 600 400 40 1; $V xdotool getactivewindow getwindowname
echo "@@4 ufo"; go "https://testufo.com/"; sleep 7; $V import -silent -window root /tmp/u.png; docker exec cwvnc cat /tmp/u.png > out/u.png; both 10 0 465 1264 1
echo "@@5 motionmark"; go "https://browserbench.org/MotionMark/"; sleep 20
$V import -silent -window root /tmp/m0.png; docker exec cwvnc cat /tmp/m0.png > out/m0.png
$V xdotool mousemove 230 779 click 1; sleep 3
for i in $(seq 1 22); do echo "t=$((i*15))"; both 8 200 480 880 2; docker exec cwvnc top -bn1 | sed -n '7,9p' | awk '{print $9,$12}' | tr '\n' ' '; echo
 [ $((i%2)) = 0 ] && { $V import -silent -window root /tmp/m.png; docker exec cwvnc cat /tmp/m.png > out/m$i.png; }
 h=$($V import -silent -window root -crop 1280x870+0+87 rgb:- | md5sum); sleep 1.5; h2=$($V import -silent -window root -crop 1280x870+0+87 rgb:- | md5sum); [ $i -gt 6 ] && [ "$h" = "$h2" ] && break; sleep 3; done
$V import -silent -window root /tmp/m.png; docker exec cwvnc cat /tmp/m.png > out/mfinal.png
echo "@@DONE"
