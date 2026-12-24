#!/bin/bash
Xvnc :1 -geometry 1280x960 -depth 24 -localhost -SecurityTypes None -AlwaysShared -FrameRate 60 >/tmp/xvnc.log 2>&1 &
sleep 1
export DISPLAY=:1
openbox >/dev/null 2>&1 &
exec chromium --no-first-run --no-default-browser-check --password-store=basic --disable-gpu --start-maximized --user-data-dir=/tmp/prof https://en.wikipedia.org/wiki/Silicon_Graphics >/tmp/chromium.log 2>&1
