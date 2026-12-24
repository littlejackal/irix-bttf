FROM sbtest
USER root
RUN apt-get update && apt-get install -y --no-install-recommends tigervnc-standalone-server tigervnc-tools xtightvncviewer x11-apps x11-utils x11-xserver-utils openbox xdotool imagemagick iproute2 && rm -rf /var/lib/apt/lists/*
USER browser
