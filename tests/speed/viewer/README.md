# Viewer on the SGI compared with today's method

- `Dockerfile`, `start-net.sh`: the browser with its VNC server open to the network, password only. It takes `fps` from the `fpstest` image that `../display` builds, and needs a password file (`vncpasswd -f`) mounted at `/pw`.
- `bench.sh`: frames reaching the SGI's screen, network use and CPU time, at full speed or held to 100 or 10 Mb with `tc` in the container.
- `demo.sh`: the same comparison by eye, with a labelled box on the SGI to step through it.
- `virtual.sh`: the same measurements on virtual displays, without an SGI.
- `compare.sh`: one button switches between the exact and JPEG settings on the same video clip.
- `win.sh`, `pcpu.c`: run on the SGI by `bench.sh`.

Start the container:

    docker build --build-arg UNUSED= -t bttf-server-full server   # from the repo root
    docker build -t nvdemo -f tests/speed/viewer/Dockerfile .
    docker run -d --rm --name nvtest --init --shm-size=1g -p HOST_ADDRESS:5907:5901 \
      --security-opt seccomp=server/seccomp.json --security-opt no-new-privileges -v $PWD/pw:/pw:ro nvdemo

The password and the picture cross the network unencrypted, so this is for a test on a trusted network only.

## Results with scroll detection and JPEG only for moving pictures, 2026-12-23

Same SGI and window, container with 4 cores and the themed browser. All columns use the same image. "Detection off" ran with `XVNC_OPTS=-ScrollDetection=0`.

| Link | Test | Today, detection off | Today, detection on | New viewer |
|---|---|---|---|---|
| 100 Mb | Wikipedia scrolling | 7 | about 40 | about 40 |
| | Full-page stripes | 2.6 | 2.7 | 12.5 |
| | 854x480 video | 9.6 | 9.5 | 29.5 |
| 10 Mb | Wikipedia scrolling | not run | 1.4 | about 40 |
| | Full-page stripes | not run | 0.2 | 12 |
| | 854x480 video | not run | 0.7 | 27 |

- Scrolling data at 100 Mb: 12.5 MB/s (the whole link), 1.2 MB/s and 0.15 MB/s.
- "About 40" is as fast as the browser drew. The raw counts were 45 to 55, because a copy and the new strip can reach the screen as two changes.
- The new viewer needs 6.5 ms of SGI processor time for each scrolled picture and 22 ms for each video picture.
- After scrolling with the new viewer, the SGI's picture was identical to the container's, apart from the mouse pointer. A screenshot taken mid-scroll showed no tearing.
- These runs were made just before a small fix to `moving-jpeg.patch` for pages opened straight after a video.

## On an O2, 2026-12-24

One 200 MHz R5000, 96 MB, IRIX 6.5.30, a 1264x912 picture at 24 bits, n32 client. The window opened in 5 seconds.
Taken from the viewer's own count (`VNCSTAT=1`) and `pcpu`, not with `bench.sh`, so don't compare them too closely.

| Test | Updates a second | Network | Viewer's processor time | X server's |
|---|---|---|---|---|
| Still page | 0 | 0 | 0% | 0% |
| Wikipedia scrolling, 10 wheel clicks a second | 10 | 0.28 MB/s | 69%, 68 ms an update | 11% |
| 854x480 video | 5.6 | 0.26 MB/s | 85%, 152 ms an update | 4% |

The processor is the limit, not the network. For a scroll, the viewer moves its own copy of the picture in memory
and then sends all of it to X. One such step on 1240x780 pixels, measured by itself:

| Step | O2 | R16000 |
|---|---|---|
| Move the copy in memory (`memmove`) | 86 ms | 4 ms |
| Send all of it to X (`XShmPutImage`) | 24 ms | 6 ms |
| Let X move it on the screen (`XCopyArea`) | 17 ms | 5 ms |
| Send the 40 new lines | 2 ms | 0.5 ms |

So X now moves the picture on the screen, and the viewer sends only the new lines. Scrolling a fixed page of text,
11 seconds each:

| Client | Updates a second | Network | Viewer's processor time | X server's |
|---|---|---|---|---|
| Before | 7 | 0.32 MB/s | 73%, 112 ms an update | 8% |
| Now, n32 | 17 | 0.21 MB/s | 35%, 20 ms an update | 35% |
| Now, o32 | 16 | 0.21 MB/s | 38%, 24 ms an update | 32% |

On the R16000, scrolling Wikipedia: 7 ms an update before, 2 ms now, at 55 to 60 updates a second.
Displays with 8, 15 or 16 bits still move the copy in memory.

## Results before those changes, 2026-12-23

Frames a second reaching the screen of a four-processor 700 MHz R16000 SGI, 1280x960 window, container with 2 cores. "Today" is the viewer in the container sending uncompressed pictures.

| Link | Test | Today | Exact picture | JPEG, quality 2 | Hextile |
|---|---|---|---|---|---|
| Full (1 Gb) | Wikipedia scrolling | 30 | 15 | 15 | 7 |
| | Full-page stripes | 21 | 13 | 14 | 11 |
| | 854x480 video | 52 | 14 | 29 | 15 |
| 100 Mb | Wikipedia scrolling | 3 to 6 | 14 | 16 | 9 |
| | Full-page stripes | 2.6 | 13 | 14 | 2.7 |
| | 854x480 video | 10 | 12 | 29 | 15 |
| 10 Mb | Wikipedia scrolling | 1 | 5 | 8 | 6 |
| | Full-page stripes | 0.2 | 4 | 14 | 0.2 |
| | 854x480 video | 0.8 | 1.7 | 27 | 1.6 |

- "Exact picture" (Tight without JPEG) and "JPEG" use `bttf-viewer`, which draws whole updates. Hextile uses `vncviewer-stock`, which draws them in pieces, so its counts may include half-finished frames.
- JPEG takes 25 ms of SGI processor time for each video frame, 50 ms for scrolling and 60 ms for a full page. The viewer uses one processor, and holding it to one with `runon` made no difference.
- With the unmodified drawing code and quality 6, the same tests at 100 Mb gave 9, 4 and 10 frames/s, and 80 ms for each video frame.
- The still picture after scrolling matched the container's exactly in the exact mode, apart from mouse pointers.
