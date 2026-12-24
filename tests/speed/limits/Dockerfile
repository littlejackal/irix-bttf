# Helper for bench.sh: a stand-in X display, the frame counter and the page driver.
# Build context is tests/speed/, so that it can share files with tests/speed/display.
FROM debian:13-slim AS build
RUN apt-get update && apt-get install -y --no-install-recommends ffmpeg gcc libc6-dev libx11-dev
COPY display/fps/fps.c /
RUN gcc -O2 -o /fps /fps.c -lX11
RUN ffmpeg -v error -f lavfi -i testsrc2=size=1280x720:rate=30:duration=60 \
	-vf scroll=horizontal=0.01 \
	-c:v libvpx-vp9 -deadline realtime -cpu-used 8 -row-mt 1 -b:v 2500k /video.webm

FROM debian:13-slim
RUN apt-get update \
 && apt-get install -y --no-install-recommends python3 python3-websocket x11-utils xvfb \
 && rm -rf /var/lib/apt/lists/*
COPY --from=build /fps /usr/local/bin/
COPY --from=build /video.webm /pages/
COPY display/anim.html limits/video.html /pages/
COPY limits/drive.py /usr/local/bin/drive
