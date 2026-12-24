# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 littlejackal
# Debian's VNC server with our patches. The first build takes several minutes.
FROM debian:13-slim AS vnc
RUN sed -i 's/^Types: deb$/Types: deb deb-src/' /etc/apt/sources.list.d/debian.sources \
 && apt-get update \
 && apt-get install -y --no-install-recommends build-essential fakeroot \
 && apt-get build-dep -y tigervnc \
 && mkdir /build && cd /build && apt-get source tigervnc
COPY tigervnc /patches
RUN cd /build/tigervnc-*/ && cat /patches/*.patch | patch -p1 \
 && DEB_BUILD_OPTIONS="nocheck parallel=$(nproc)" debian/rules build \
 && strip -o /Xtigervnc obj-*/unix/xserver/hw/vnc/Xvnc \
 && { echo "tigervnc $(dpkg-parsechangelog -S Version)"; \
	dpkg-query -W -f '${source:Package} ${source:Version}\n' xorg-server-source; } > /vnc-sources

# The locale that start-chromium uses.
FROM debian:13-slim AS locale
RUN apt-get update \
 && apt-get install -y --no-install-recommends locales \
 && localedef -i gv_GB -f UTF-8 --no-archive /gv_GB.UTF-8

FROM debian:13-slim
# Debian's packages ask for these, but nothing here uses them: drivers for graphics cards and the
# compiler they need, scientific Python, a C preprocessor, Perl, PostScript, systemd and apt.
# Removing them as packages keeps the list right that package/image makes of what is in the image.
# Tests that add packages build with --build-arg UNUSED= to keep apt.
ARG UNUSED="libllvm.*|libz3-.*|mesa-libgallium|python3-(scipy|numpy.*|sympy|mpmath|lxml|decorator)|\
unicode-data|lib(blas|lapack|gfortran|quadmath).*|cpp.*|libisl.*|libmpc3|libmpfr6|\
perl|perl-modules-.*|libperl5.*|libfile-readbackwards-perl|libgs10.*|libgs-common|poppler-data|libspectre1|\
systemd|systemd-sysv|libpam-systemd|dbus-user-session|libsystemd-shared|apt|libapt-pkg.*"
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
	ca-certificates chromium chromium-sandbox fontconfig fonts-dejavu-core \
	fonts-liberation \
	fonts-urw-base35 libgtk-3-0t64 openbox python3-fonttools python3-xlib \
	tigervnc-standalone-server tigervnc-tools x11-utils x11-xserver-utils \
	xsettingsd xtightvncviewer \
 && useradd -m browser \
 && { [ -z "$UNUSED" ] || dpkg --purge --force-depends --force-remove-protected \
	$(dpkg-query -W -f '${Package}\n' | grep -x -E "$UNUSED"); } \
 && rm -rf /var/lib/apt /var/cache/apt /var/log/* \
 && install -d -m 700 /var/lib/bttf-server \
 && sed -i 's|</applications>|<application role="browser" type="normal"><decor>no</decor></application>&|' \
	/etc/xdg/openbox/rc.xml
COPY --from=locale /gv_GB.UTF-8 /usr/lib/locale/gv_GB.UTF-8
COPY --from=vnc /Xtigervnc /usr/bin/Xtigervnc
# The source packages it was built from, for package/image.
COPY --from=vnc /vnc-sources /usr/local/share/vnc-sources
COPY announce-title apply-palette close-windows irix-theme mirror-window pick-position \
	serve-client show-browser show-key start start-chromium /usr/local/bin/
COPY key-words /usr/local/share/key-words
COPY one-window /usr/local/share/one-window
# See COMPROMISES.md for the reasons.
COPY policies.json /etc/chromium/policies/managed/bttf.json
COPY palettes/default.palette /etc/irix-theme/palette
USER browser
WORKDIR /home/browser
ENTRYPOINT ["start"]
