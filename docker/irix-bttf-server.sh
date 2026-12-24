#!/bin/sh
# Download and run the browser for your SGI, on a Linux PC or a Mac with Docker.
# usage: sh irix-bttf-server.sh start [ADDRESS]   start it, and show the key that the SGI asks for
#        sh irix-bttf-server.sh key               show the key again
#        sh irix-bttf-server.sh stop              stop it
#        sh irix-bttf-server.sh update            get the newest version. Pages and browser settings are lost
#        sh irix-bttf-server.sh remove            remove it all: pages, settings, key and image
# ADDRESS is one of this machine's own, to listen only there. Without it, it listens on all of them.
# Not encrypted: for a home network that you trust, never the internet.
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 littlejackal
set -eu
image=${IMAGE:-ghcr.io/littlejackal/irix-bttf}
name=irix-bttf volume=irix-bttf-key
here=$(cd "$(dirname "$0")" && pwd)

# What Chromium's own sandbox needs from Docker. make-package.sh puts the file itself in here.
seccomp() { cat "$here/seccomp.json"; }

die() { echo "$*" >&2; exit 1; }
usage() { sed -n '3,9s/^# //p' "$0" >&2; exit 1; }
exists() { docker container inspect "$name" >/dev/null 2>&1; }
listens() { about '{{(index (index .HostConfig.PortBindings "5901/tcp") 0).HostIp}}'; }
about() { docker container inspect -f "$1" "$name"; }
not_compose() {
	! exists || [ -z "$(about '{{index .Config.Labels "com.docker.compose.project"}}')" ] ||
		die "Docker Compose started this container, so use Compose for this: $1"
}
create() {
	# Beside this script if possible: Docker from a snap can't read /tmp.
	profile=$(mktemp "$here/seccomp.XXXXXX" 2>/dev/null || mktemp)
	trap 'rm -f "$profile"' EXIT
	trap 'exit 1' HUP INT TERM
	seccomp > "$profile"
	# Root only makes and reads the key. The container gives it up before it starts the browser.
	docker run -d --name "$name" --user root --init --restart unless-stopped --shm-size 1g \
		--security-opt seccomp="$profile" --security-opt no-new-privileges \
		-p "${1:+$1:}5901-5902:5901-5902" -v "$volume:/var/lib/irix-bttf" "$image" >/dev/null || {
		docker rm -f "$name" >/dev/null 2>&1 || true
		die "The container could not start. If a port is in use, stop the other program, often a VNC server."; }
}
address() {
	a=$(listens)
	case $a in ''|0.0.0.0|::) ;; *) echo "$a"; return;; esac
	a=$(ip -4 route get 192.0.2.1 2>/dev/null | sed -n 's/.* src \([0-9.]*\).*/\1/p')
	[ -n "$a" ] || a=$(ipconfig getifaddr en0 2>/dev/null || ipconfig getifaddr en1 2>/dev/null || true)
	[ -n "$a" ] || a="this machine's own address on your network"
	echo "$a"
}
show() {
	for _ in 1 2 3 4 5 6 7 8 9 10; do
		sleep 1
		! key=$(docker exec "$name" show-key 2>/dev/null) || break
	done
	sleep 2
	[ -n "$key" ] && [ "$(about '{{.State.Running}} {{.State.Restarting}}')" = "true false" ] || {
		docker logs --tail 20 "$name" >&2; die "The browser's container does not run. Its last messages are above."; }
	echo "The browser's container is running. On the SGI, use"
	echo "  address: $(address)"
	echo "  key:     $key"
}

[ $# = 1 ] || { [ $# = 2 ] && [ "$1" = start ]; } || usage
case $1 in start|key|stop|update|remove) ;; *) usage;; esac
docker info >/dev/null 2>&1 || die "Docker doesn't answer. Is it running? On Linux you may need sudo: sudo sh $0 $*"

case $1 in
start)
	if ! exists; then create "${2:-}"
	elif ! about '{{range .Mounts}}{{.Destination}} {{end}}' | grep -q /var/lib/irix-bttf; then
		die "The container $name is from release 0.1. To replace it, which makes a new key: sh $0 update"
	elif [ $# = 2 ] && other=$(listens) && [ "$other" != "$2" ]; then
		die "The container $name exists already, and listens on ${other:-all addresses}. Remove it first: docker rm -f $name"
	else docker start "$name" >/dev/null; fi
	show;;
key)
	docker exec "$name" show-key;;
stop)
	docker stop "$name" >/dev/null; echo "Stopped.";;
update)
	not_compose "docker compose pull, then docker compose up -d"
	docker pull "$image"
	old='' at=''
	if exists; then
		old=$(about '{{.Image}}') at=$(listens)
		if [ "$old" = "$(docker image inspect -f '{{.Id}}' "$image")" ]; then
			docker start "$name" >/dev/null; echo "You have the newest version."; exit
		fi
		docker rm -f "$name" >/dev/null
	fi
	create "$at"
	[ -z "$old" ] || docker image rm "$old" >/dev/null 2>&1 || true
	show;;
remove)
	not_compose "docker compose down --volumes --rmi all"
	! exists || docker rm -f "$name" >/dev/null
	! docker volume inspect "$volume" >/dev/null 2>&1 || docker volume rm "$volume" >/dev/null
	! docker image inspect "$image" >/dev/null 2>&1 || docker image rm "$image" >/dev/null
	echo "Removed.";;
esac
