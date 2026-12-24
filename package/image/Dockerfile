# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 littlejackal
# What a shared image needs besides the browser: licences and source.
# The context is the repo's top folder. .github/workflows/image.yml builds both.
#   release   server/'s image, plus the licence, a README and the list of its source packages
#   source    those source packages, which must be shared for as long as the image is
ARG BROWSER=browser
FROM ${BROWSER} AS release
ARG IMAGE VERSION
# start-chromium tells websites.
ENV BTTF_VERSION=$VERSION
USER root
COPY COPYING /usr/share/doc/this-image/GPL-2.txt
COPY package/image/README /usr/share/doc/this-image/README
RUN cd /usr/share/doc/this-image \
 && sed -i -e "s|@IMAGE@|$IMAGE|g" -e "s|@VERSION@|$VERSION|g" README \
 && dpkg-query -W -f '${Package} ${Version}\n' > packages \
 && { cat /usr/local/share/vnc-sources; \
	dpkg-query -W -f '${source:Package} ${source:Version}\n'; \
	dpkg-query -W -f '${Built-Using}\n' | tr , '\n' | sed -n 's/^ *\([^ ]*\) (= \(.*\))$/\1 \2/p'; \
    } | sort -u > sources \
 && chmod 644 README GPL-2.txt packages sources
USER browser

FROM scratch AS source
COPY sources/chromium /source/debian/
COPY sources/rest /source/debian/
COPY sources/list /source/debian/LIST
COPY COPYING /source/ours/
COPY server /source/ours/server/
COPY package/image /source/ours/package/image/
COPY .github/workflows/image.yml /source/ours/.github/workflows/
