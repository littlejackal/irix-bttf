#!/bin/bash
# For each link speed (full, 100 or 10 Mb) and viewer, measure scrolling, moving stripes and video.
# Hold the SGI's lock first. METHODS picks viewers, RUNON="/usr/sbin/runon 1" holds the viewer to one CPU.
# usage: C="ssh root@DOCKER_HOST" HOST=DOCKER_HOST SGI=HOST SGIUSER=NAME ./bench.sh LINK...
C=${C:?}; HOST=${HOST:?}; SGI=${SGI:?}; SGIUSER=${SGIUSER:?}; mkdir -p out; cd out
R(){ rsh -l "$SGIUSER" "$SGI" "$1" </dev/null; }
D="docker exec -e DISPLAY=:1 nvtest"
go(){ $C "$D xdotool key ctrl+l; $D xdotool type --delay 5 '$1'; $D xdotool key Return"; }
tx(){ $C "docker exec nvtest awk '/eth0/{sub(/.*:/,\"\");print \$9}' /proc/net/dev"; }
meas(){ # name secs x y w h
 R "sh -c 'DISPLAY=:0 xset s reset'"
 a=$(tx); [ $1 = scroll ] && $C "$D sh -c 'xdotool mousemove 640 600; for i in \$(seq 110); do xdotool click 5; sleep 0.1; done'" & 
 [ $1 = scroll ] && sleep 1
 a=$(tx); t0=$(python3 -c 'import time;print(time.time())')
 $C "docker exec nvtest fps $2 :1@$3,$4,$5,$6" > src.out &
 R "vncviewer-test/win.sh $2 $3 $4 $5 $6" > win.out
 b=$(tx); t1=$(python3 -c 'import time;print(time.time())'); wait
 python3 - "$L" "$M" "$1" $2 $a $b $t0 $t1 <<'P'
import sys,re
L,M,n,secs,a,b,t0,t1=sys.argv[1:]
w=open('win.out').read(); s=open('src.out').read()
f=re.search(r'([\d.]+) changes/s +longest gap (\d+)',w); g=re.search(r'([\d.]+) changes/s',s)
ca=[float(x) for x in re.search('cpu_before (.*)',w)[1].split()]; cb=[float(x) for x in re.search('cpu_after (.*)',w)[1].split()]
idle=int(w.strip().splitlines()[-1].split()[5])
S=float(secs); fps=float(f[1])
v=(cb[1]-ca[1])/S if len(ca)>1 else 0; x=(cb[0]-ca[0])/S
print(f"{L:5} {M:6} {n:7} fps {fps:5.1f} src {g[1]:>5} gap_ms {f[2]:>5} net_MB/s {(int(b)-int(a))/1e6/(float(t1)-float(t0)):6.2f} viewer_cpu {v:.2f} X_cpu {x:.2f} sgi_busy_cpus {(100-idle)/25:.2f}"+(f" viewer_ms/frame {1000*v/fps:.1f}" if fps and v else ""),flush=True)
P
}
stopv(){ R "sh -c 'test -f vncviewer-test/pid && kill \`cat vncviewer-test/pid\`; rm -f vncviewer-test/pid'"; $C 'docker exec nvtest pkill xtightvncviewer'; sleep 2; }
for L in "$@"; do
 $C bash -s <<X
P=\$(docker inspect -f '{{.State.Pid}}' nvtest); nsenter -t \$P -n tc qdisc del dev eth0 root 2>/dev/null
[ $L = full ] || nsenter -t \$P -n tc qdisc add dev eth0 root tbf rate ${L}mbit burst 64k latency 50ms
nsenter -t \$P -n tc qdisc show dev eth0
X
 for M in ${METHODS:-raw sharp fast hextile stock}; do
  case $M in tuned*|jpeg*) bin=bttf-viewer; opt="-encodings \"copyrect tight\" -quality ${Q:-6} -compresslevel 1";; sharp) bin=bttf-viewer; opt="-encodings \"copyrect tight\" -nojpeg -x11cursor -compresslevel 1";; fast) bin=bttf-viewer; opt="-encodings \"copyrect tight\" -quality 2 -x11cursor -compresslevel 1";; mid) bin=bttf-viewer; opt="-encodings \"copyrect tight\" -quality 5 -x11cursor -compresslevel 1";; stock) bin=vncviewer-stock; opt="-encodings \"copyrect tight\" -quality 6 -compresslevel 1";; hextile) bin=vncviewer-stock; opt="-encodings \"copyrect hextile\"";; nojpeg) bin=vncviewer-stock; opt="-encodings \"copyrect tight\" -nojpeg -compresslevel 1";; esac
  case $M in tuned2) opt="${opt/quality 6/quality 2}";; esac
  if [ $M = raw ]; then $C "docker exec -d -e DISPLAY=$SGI:0 nvtest xtightvncviewer -encodings 'copyrect raw' -passwd /pw -geometry +300+40 localhost:1"
  else R "sh -c 'cd vncviewer-test; DISPLAY=:0; export DISPLAY; VNCSTAT=1; export VNCSTAT; nohup $RUNON ./$bin -passwd pw $opt -geometry +300+40 $HOST::5907 > $M.log 2>&1 & echo \$! > pid'"; fi
  sleep 8
  go "https://en.wikipedia.org/wiki/Silicon_Graphics"; sleep 7; meas scroll 7 300 600 600 2
  go "file:///tmp/anim.html"; sleep 5; meas stripes 8 600 400 40 1
  go "file:///tmp/video.html"; sleep 7; meas video 10 300 450 400 2
  if [ -n "$SHOT" ]; then R "sh -c 'cd vncviewer-test; DISPLAY=:0; export DISPLAY; /usr/sbin/scrsave shot.rgb 0 1919 0 1079'"; R 'cat vncviewer-test/shot.rgb' > s-$L-$M.rgb; sips -s format png s-$L-$M.rgb --out s-$L-$M.png -Z 1000 >/dev/null; fi
  go "about:blank"; sleep 1; stopv
 done
done
