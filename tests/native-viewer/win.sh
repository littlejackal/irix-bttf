#!/bin/sh
# win.sh SECS X Y W H : measures a strip of the viewer window (coordinates inside the browser desktop) plus CPU
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 littlejackal
cd $HOME/vncviewer-test; DISPLAY=:0; export DISPLAY
id=`xwininfo -root -tree | grep '"Vncviewer")' | grep 1280x960 | head -1 | awk '{print $1}'`
set -- $1 $2 $3 $4 $5 `xwininfo -id $id | awk '/Absolute.*X/{x=$NF}/Absolute.*Y/{y=$NF}END{print x,y}'`
X=`ps -e -o pid,comm | awk '$2~/Xsgi/{print $1}'`; V=`ps -e -o pid,comm | awk '$2~/vncviewer|bttf-viewer/{print $1}'`
a=`./pcpu $X $V`; sar -u $1 1 > sar.out & 
./fps $1 ":0@`expr $6 + $2`,`expr $7 + $3`,$4,$5"
wait; b=`./pcpu $X $V`
echo "cpu_before $a"; echo "cpu_after $b"; tail -2 sar.out
