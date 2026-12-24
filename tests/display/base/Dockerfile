FROM debian:13-slim
RUN apt-get update && apt-get install -y --no-install-recommends chromium chromium-sandbox fonts-dejavu-core ca-certificates procps curl && rm -rf /var/lib/apt/lists/* && useradd -m browser
USER browser
WORKDIR /home/browser
