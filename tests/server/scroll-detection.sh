#!/bin/sh
# Builds the patched VNC server and checks that a client's picture stays exact through random scrolls.
set -eu
cd "$(dirname "$0")/../.."
docker build -q --target vnc -t vnc-build server >/dev/null
docker run --rm -i vnc-build sh -c 'cat >/t.cxx; cd /build/tigervnc-*/obj-*/
g++ -O1 -DHAVE_CONFIG_H -I. -I../common -isystem /usr/include/pixman-1 -std=gnu++11 -o /t /t.cxx \
	common/rfb/librfb.a common/network/libnetwork.a common/rdr/librdr.a common/os/libos.a \
	-ljpeg -lpixman-1 -lavcodec -lavutil -lswscale -lpam -lhogweed -lgmp -lz -lgnutls -lnettle -lpthread -lselinux
/t' <tests/server/scroll-detection.cxx
