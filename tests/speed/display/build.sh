#!/bin/sh
# Builds the three test images, each on top of the one before.
set -e
cd "$(dirname "$0")"
docker build -t sbtest base
docker build -t vnctest vnc
docker build -t fpstest fps
