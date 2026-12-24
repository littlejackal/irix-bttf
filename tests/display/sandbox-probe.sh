#!/bin/bash
id -un
chromium --headless --disable-gpu --user-data-dir=/tmp/p about:blank >/tmp/log 2>&1 &
sleep 8
echo "--- processes"
for p in $(pgrep -f chromium/chromium); do
 t=$(tr "\0" " " </proc/$p/cmdline | grep -o -- "--type=[a-z-]*" | head -1)
 echo "$p ${t:-browser} $(grep -E "^(NSpid|Seccomp|NoNewPrivs):" /proc/$p/status | tr "\n\t" "  ") $(readlink /proc/$p/ns/user) $(readlink /proc/$p/ns/net)"
 tr "\0" " " </proc/$p/cmdline | grep -o -- "--no-sandbox"
done
tail -5 /tmp/log
pkill chromium; sleep 1
echo "--- chrome://sandbox"
timeout 40 chromium --headless --disable-gpu --user-data-dir=/tmp/p2 --virtual-time-budget=3000 --dump-dom chrome://sandbox 2>/tmp/log2 | sed "s/<[^>]*>/ /g" | grep -v "^ *$" | tail -30
tail -4 /tmp/log2
