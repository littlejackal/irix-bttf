#!/bin/sh
# docker/start, but with the VNC server open to the network behind the password in /pw, and no viewer.
# XVNC_OPTS adds options to the server, such as -ScrollDetection=0.
sed -e 's/-localhost//' -e 's|-SecurityTypes None|-SecurityTypes VncAuth -rfbauth /pw -SendCutText=0 -AcceptCutText=0|' \
	-e 's/-CompareFB 1/& ${XVNC_OPTS:-}/' -e 's/^exec show-browser.*/exec announce-title :1/' /usr/local/bin/start >/tmp/start
DISPLAY=none exec sh /tmp/start "$@" https://en.wikipedia.org/wiki/Silicon_Graphics >/tmp/start.log 2>&1
