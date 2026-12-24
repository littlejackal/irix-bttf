# The real image plus xdotool and fps, with the VNC server open to the network. Build from the repo root, after
#   docker build --build-arg UNUSED= -t bttf-server-full server
# and tests/speed/display/build.sh, which makes fpstest. The ordinary image has no apt to add tools with.
FROM fpstest AS fps
FROM bttf-server-full
USER root
RUN apt-get update && apt-get install -y --no-install-recommends imagemagick xdotool procps && rm -rf /var/lib/apt/lists/*
COPY --from=fps /usr/local/bin/fps /usr/local/bin/
COPY tests/speed/viewer/start-net.sh /start.sh
COPY tests/speed/viewer/video.html tests/speed/display/anim.html /tmp/
RUN chmod 755 /start.sh && chmod 644 /tmp/*.html
USER browser
ENTRYPOINT ["/start.sh"]
