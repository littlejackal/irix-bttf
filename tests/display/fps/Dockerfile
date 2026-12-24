FROM debian:13-slim AS b
RUN apt-get update && apt-get install -y --no-install-recommends gcc libc6-dev libx11-dev
COPY fps.c /
RUN gcc -O2 -o /fps /fps.c -lX11
FROM vnctest
COPY --from=b /fps /usr/local/bin/fps
