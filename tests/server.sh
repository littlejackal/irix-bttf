#!/bin/bash
# Starts the image in the two ways that the README offers, from the finished package.
# usage: tests/server.sh IMAGE PACKAGE     PACKAGE is a folder that package/make-package.sh made
# It needs ports 5901 and 5902, and stops if there is a container or key called bttf-server already.
# Without the compose command it skips that part.
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 littlejackal
set -euo pipefail
export IMAGE=$1; package=$(cd "$2" && pwd)
if docker container inspect bttf-server >/dev/null 2>&1 || docker volume inspect bttf-server-key >/dev/null 2>&1; then
	echo "There is a bttf-server here already" >&2; exit 1; fi
t=$(mktemp -d)
trap 'docker rm -f bttf-server >/dev/null 2>&1 || true; docker volume rm bttf-server-key >/dev/null 2>&1 || true
	docker network rm bttf-server_default >/dev/null 2>&1 || true; docker image rm bttf-server-try:keep >/dev/null 2>&1 || true; rm -rf "$t"' EXIT
docker tag "$IMAGE" bttf-server-try:keep    # "remove" must not cost us the image
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok: $1"; else echo "FAIL: $1"; echo "  got:    $2"; echo "  wanted: $3"; fail=1; fi; }
greeting() { (exec 3<>/dev/tcp/127.0.0.1/5902 && read -r -t 5 line <&3 && echo "${line% *}") 2>/dev/null || echo none; }
running() { docker inspect -f '{{.State.Running}} {{.RestartCount}}' bttf-server; }
state() { docker container inspect -f x bttf-server 2>/dev/null || true; docker volume ls -q -f name=bttf-server-key; }
key() { sed -n 's/^  key:     //p' "$1"; }

echo "--- the script, alone in a folder"
mkdir "$t/alone"; cp "$package/bttf-server.sh" "$t/alone/"; cd "$t/alone"
check "explains itself" "$(sh bttf-server.sh 2>&1 | grep -c 'bttf-server.sh')" 5
sh bttf-server.sh start | tee "$t/first"
key=$(key "$t/first")
check "shows a key" "$(grep -c -x '[a-z]\{3,9\}-[a-z]\{3,9\}-[a-z]\{3,9\}' <<< "$key")" 1
check "shows an address" "$(grep -c -E '^  address: [0-9]+(\.[0-9]+){3}$' "$t/first")" 1
check "answers the launcher" "$(greeting)" "WHISPERER 1"
check "runs without restarts" "$(running)" "true 0"
check "has the seccomp profile and no new rights" "$(docker inspect -f '{{json .HostConfig.SecurityOpt}}' bttf-server | grep -c 'defaultAction.*no-new-privileges')" 1
check "leaves no files" "$(ls)" bttf-server.sh
check "key" "$(sh bttf-server.sh key)" "$key"
sh bttf-server.sh stop
check "stops" "$(running)" "false 0"
sh bttf-server.sh start > "$t/again"
check "starts again with the same key" "$(key "$t/again")" "$key"
docker rm -f bttf-server >/dev/null
sh bttf-server.sh start 127.0.0.1 > "$t/one"
check "listens on one address only" "$(docker port bttf-server | sed 's/.*-> //' | sort | tr '\n' ' ')" "127.0.0.1:5901 127.0.0.1:5902 "
check "a new container keeps the key" "$(key "$t/one")" "$key"

if docker compose version >/dev/null 2>&1; then
	echo "--- Docker Compose"
	docker rm -f bttf-server >/dev/null
	mkdir "$t/compose"; tar xzf "$package"/bttf-server-*.tar.gz -C "$t/compose" --strip-components=1; cd "$t/compose"
	sed -i "s|^    image: .*|    image: $IMAGE|" compose.yaml
	docker compose up -d --pull never 2>&1; sleep 5
	check "keeps the script's key" "$(docker exec bttf-server show-key)" "$key"
	check "answers the launcher" "$(greeting)" "WHISPERER 1"
	check "runs without restarts" "$(running)" "true 0"
	check "the script leaves Compose's container alone" "$(./bttf-server.sh remove 2>&1 | grep -c 'docker compose down')" 1
	docker compose down 2>&1
	cd "$t/alone"
else echo "skipped: Docker Compose is not here"; fi

echo "--- removing"
sh bttf-server.sh remove
check "removes the container and the key" "$(state)" ""
check "removes the image" "$(docker image inspect -f x "$IMAGE" 2>/dev/null || true)" ""
docker tag bttf-server-try:keep "$IMAGE"
exit $fail
