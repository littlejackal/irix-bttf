# Hardware requirements

For the machine that runs the Docker image. The SGI only draws the window.

| | Minimum | Recommended |
|---|---|---|
| CPU | 1 core | 2 cores, or 4 for full-window animation |
| Memory | 2 GB | 4 GB |
| Disk | 4 GB free | 8 GB free, for browser cache and image updates |
| Network to the SGI | 100 Mb/s, for reading and scrolling | Gigabit Ethernet |
| Architecture | x86-64 | x86-64 |

These are for the whole machine. The container itself needs at least 1 GB of memory: at 512 MB, Linux killed parts of the browser. Many tabs or heavy web apps need more.

"Core" means one like those in the test server, a 2016 Xeon E5-2660 v4. A slower core needs more of them, and half a core was too slow to use comfortably.

No graphics card is needed. Chromium draws in software.

## Memory

Without a limit, one huge page can take all the memory of the machine, and Linux may stop something else. So
`bttf-server.sh` limits the server to three quarters of the machine's memory, or of what Docker has on a Mac.
Compose can't work that out and uses 3 GB. To change either, put for example `MEMORY=6g` in front of the command that
starts it. With your own `docker run`, use `--memory 3g --memory-swap 3g`. The same number twice turns swap
off for it, because a browser that swaps is hardly usable.

The SGI's status bar shows how much of the limit is in use, without the file cache that Linux can drop. Without a limit
it shows nothing, because in a container Linux may not say how much the machine really has.

## Architecture

x86-64 is what's tested. ARM64 isn't supported yet: the image built and ran the benchmark on ARM64 servers on 2026-12-23, but Raspberry Pi is untested for now.

## Disk

The image is a download of about 0.3 GB, and takes about 0.7 GB unpacked. Building it leaves about 2 GB of build cache, which `docker builder prune` removes.

## Network

With `DISPLAY` set, the picture is sent uncompressed. A full 1280x960 window is about 5 MB, so changing all of it takes about 0.05 seconds on gigabit Ethernet and at least 0.4 seconds at 100 Mb/s. Scrolling sends only the new part of the page, about 2 to 5 MB/s in these tests, and still pages send almost nothing.

The [viewer for IRIX](../client/viewer/README.md) compresses moving pictures, so it suits video on 100 Mb/s and slower networks. [Its results](../tests/speed/viewer/README.md).

## Docker

Chromium's sandbox needs permission that Docker's default profile doesn't give. Run the image with [this seccomp profile](../server/seccomp.json), and with `--shm-size=1g`. The full command for the SGI launcher is in [Open the browser from an SGI](client.md).

## Test results

Measured on 2026-12-23 with a 1280x960 window, using Docker's CPU and memory limits. The image was an early build, which had the theme and scroll detection but not the JPEG for moving pictures that came later. A check of the later version at 2 cores and 4 GB gave about the same results.

| Cores | Memory | Start | Wikipedia page load | Scrolling | Full-page animation | 30 fps video, full window | Memory with 5 tabs |
|---|---|---|---|---|---|---|---|
| 0.5 | 1 GB | 19 s | 3.6 s | 11 fps | 3 fps | 4 fps | 0.7 GB |
| 1 | 512 MB | 9 s | 1.7 s | 25 fps | 8 fps | 9 fps | ran out |
| 1 | 1 GB | 9 s | 1.6 s | 27 fps | 8 fps | 8 fps | 0.7 GB |
| 1 | 2 GB | 10 s | 1.6 s | 27 fps | 8 fps | 10 fps | 0.7 GB |
| 2 | 2 GB | 6 s | 0.8 s | 58 fps | 17 fps | 28 fps | 0.7 GB |
| 2 | 4 GB | 5 s | 0.8 s | 55 fps | 16 fps | 26 fps | 0.7 GB |
| 4 | 4 GB | 5 s | 0.7 s | 57 fps | 30 fps | 30 fps | 0.7 GB |
| 4 | 8 GB | 4 s | 0.6 s | 59 fps | 31 fps | 30 fps | 0.7 GB |

- An open page that isn't moving used about 0.15 cores.
- Frames are those that reached the display, give or take a few.
- Speedometer 3.1 gave 1.0 with half a core, 2.0 with 1, 4.3 with 2 and 4.8 with 4. It was run on an earlier image, before the theme.
- At 4 cores, the animation used 3 cores and sent about 130 MB/s, which is more than gigabit Ethernet carries. A real SGI would get fewer frames.
- The display was a stand-in on the same 4-core container, so the 4-core rows may be slightly low. An SGI also has limits of its own: [results on a real one](../tests/speed/display/README.md).

[How to run the tests](../tests/speed/limits/README.md).
