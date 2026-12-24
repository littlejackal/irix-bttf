# Display tests

Measures how well a containerised Chromium shows up on a remote X display through VNC.

    ./build.sh
    ./run.sh HOST:0

`run.sh` opens a window on that display and takes about eight minutes: x11perf, scrolling, a full-page animation, TestUFO and MotionMark. `fps` counts how often a strip of the screen changes on the container's display and on the remote one. MotionMark ends when the page stops changing, and its score is in `out/mfinal.png`.

To check the sandbox on its own:

    docker run --rm --init --shm-size=1g \
      --security-opt seccomp=$PWD/../../../server/seccomp.json --security-opt no-new-privileges \
      -v $PWD/sandbox-probe.sh:/probe.sh:ro sbtest bash /probe.sh

- `server/seccomp.json` is Playwright's Docker profile: Docker's default plus permission to create user namespaces. Without it Chromium won't start with its sandbox on.
- ImageMagick's `import` rings the X bell, and VNC passes that on. Use `import -silent`.

## Results, 2026-12-23

SGI running IRIX 6.5.30, gigabit Ethernet, 1280x960 window.

| Test | Result |
|---|---|
| x11perf PutImage 500x500 | 104 MB/s |
| Wikipedia scrolling | 38 frames/s (browser drew 45) |
| TestUFO, 60 fps row | 59 frames/s |
| Full-page animation | 22 frames/s (browser drew 25) |
| 60 fps YouTube video, normal size | 50 to 56 frames/s |
| Same video, full window, whole picture moving | about 21 frames/s |
| MotionMark 1.3.3 | 217.79 ±19.15% |

The video test was run by hand and is not in `run.sh`.
