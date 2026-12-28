# VNC viewer for IRIX (test build)

TightVNC 1.3.10's `vncviewer`, changed and built with MIPSpro on IRIX 6.5. It needs no root and installs nothing: everything stays in one folder. The sources are in this repo: [ORIGINALS.md](ORIGINALS.md) says where they are from. `ABI` chooses the processors:

| `ABI` | For |
|---|---|
| `-n32 -mips4` (default) | R5000, R8000, R10000 and up, with IRIX 6.5 |
| `-n32 -mips3` | also R4000, R4400 and R4600, such as most Indys and Indigo2s, with IRIX 6.5 |
| `-32 -mips2` | what IRIX 5.3 would need. It was linked against 6.5's libraries and has never run on 5.3 |

All three were built and run on one SGI, a 700 MHz R16000 with IRIX 6.5.30. Of slower machines, only O2s with an R5000 and an R10000 have been tried, with `-n32 -mips3`. There, `-32 -mips2` was only built and passed its self-tests.

    ./layout.sh BUILD         # on a Mac or Linux machine: put the sources and scripts in BUILD
    # copy BUILD to ~/vncviewer-test on the SGI, then there:
    ./build-irix.sh

- `lib/libviewer.a` is the same viewer as a part of [`bttf`](../../docs/client.md), which is what users start. `embedded.c` replaces its Athena widgets there, because Motif can't share a program with them.
- `TOOLS=1` for `build-irix.sh` builds the measuring tools too.
- `bttf-viewer` decodes JPEG straight into the window's image and draws each update in one go, so half-finished updates don't show. After scrolling, it reads the moved parts back from the window while nothing else happens, so that a new page can still be drawn at once instead of in hundreds of pieces. Run it with `-x11cursor`. The SGI then draws the pointer itself, in the browser's shape and two colours. `tests/client/viewer-pointer.sh BUILD` checks that on Linux.
- `jdswar.c` is our addition to libjpeg for video. It works on four 16-bit numbers in each 64-bit register, with the operations of the library in `mips-pseudo-simd/`, and gives exactly the same pixels as libjpeg. Unpacking a picture of a video into a window took 131 ns per pixel instead of 219 on an O2 with a 195 MHz R10000, and 231 instead of 391 on an O2 with a 200 MHz R5000. Unpacked to the same memory every time, it took 98 instead of 198 on the R10000. `-32` builds have only 32-bit registers, so they go on without it.

**Displays.** The viewer picks the TrueColor mode with the most colours the display offers, up to 24 bits, even if it isn't the default, and otherwise 256 colours. With fewer than 24 bits it dithers, and in 256 colours it keeps plain greys clean. `-depth 8` (or 12, 15, 24) forces one. `tests/client/viewer-displays.sh BUILD` checks this on Linux. On the R16000, scrolling took 6 ms of processor time per update at 24 bits, 16 ms at 8 bits and 19 ms at 15 bits. Older machines will be several times slower.

**The compiler.** With `-O3`, MIPSpro 7.4.4m builds a zlib 1.2.13 that unpacks some data wrongly without an error. `-OPT:wrap_around_unsafe=off` prevents that, and `build-irix.sh` uses it, with `-O2` for zlib. To check a build, make the known answers with `selftest-data.sh`, put them in `selftest-data` next to `build-irix.sh`, and it tests zlib, JPEG (both ways) and the password code.

`bttf` starts it as `bttf-viewer -title %s -x11cursor -encodings "copyrect tight" -compresslevel 1 -quality 2`. Our VNC server ([TigerVNC with our changes](../../server/tigervnc/ORIGINALS.md#what-we-changed)) then uses JPEG only for moving pictures, such as video, and sends an exact copy when they stop. Everything else is always exact. `-nojpeg` in place of `-quality 2` never uses JPEG. With another VNC server, use that to keep text sharp. The window takes the browser's own title when `announce-title` runs in the container; `tests/client/viewer-title.sh BUILD` checks that on Linux.

The viewer doesn't trust the server: it ends the connection on sizes, positions and encodings that don't fit, instead of writing outside its memory. `tests/client/viewer-hostile.sh BUILD` checks that on Linux.
