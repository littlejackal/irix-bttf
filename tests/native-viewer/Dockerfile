# The real image plus xdotool and fps, with the VNC server open to the network. Build from the repo root, after
#   docker build -t bttf-server docker      and tests/display/build.sh, which makes fpstest
FROM fpstest AS fps
FROM bttf-server
USER root
RUN apt-get update && apt-get install -y --no-install-recommends imagemagick xdotool procps && rm -rf /var/lib/apt/lists/*
COPY --from=fps /usr/local/bin/fps /usr/local/bin/
COPY tests/native-viewer/start-net.sh /start.sh
COPY tests/native-viewer/video.html tests/display/anim.html /tmp/
RUN chmod 755 /start.sh && chmod 644 /tmp/*.html
USER browser
ENTRYPOINT ["/start.sh"]
