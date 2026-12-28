#!/bin/sh
# Decodes thousands of damaged JPEGs with the viewer's own code and our libjpeg. None may hang it, or touch
# memory that it shouldn't. Each goes through libjpeg's own code and through jdswar.c, which only takes the first of the
# two pictures and leaves the one in several passes to libjpeg.
# usage: tests/client/viewer-jpeg.sh BUILD     (BUILD made by client/viewer/layout.sh; needs the image from tests/client/viewer-title.sh)
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 littlejackal
set -eu
build=$(cd "$1" && pwd); cd "$(dirname "$0")/../.."
docker run --rm -i --init --entrypoint sh -v "$build/tuned:/src:ro" -v "$build/dep/jpeg-6b:/jpeg:ro" viewer-title <<'S'
set -e
cp -r /jpeg /tmp/j; cd /tmp/j; cp jconfig.doc jconfig.h
convert -size 200x100 plasma: -sampling-factor 2x2 jpg:/tmp/one.jpg
convert -size 200x100 plasma: -interlace JPEG jpg:/tmp/passes.jpg
{ cat <<'C'
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include "jpeglib.h"
#include "jerror.h"
typedef int Bool;
typedef unsigned char CARD8;
#define True 1
#define False 0
static Bool jpegError;
C
sed -n '/^static struct jpeg_source_mgr jpegSrcManager;/,$p' /src/vncviewer/rfbproto.c
cat <<'C'
static void quiet(j_common_ptr c, int level) {}
static void silent(j_common_ptr c) {}
/* The same steps as DecompressJpegRect in tight.c, but also with a picture in several passes, which that refuses. */
extern boolean jpeg_read_picture(j_decompress_ptr, char *, long);
static int decode(CARD8 *data, int n, int fast)
{
    struct jpeg_decompress_struct c;
    struct jpeg_error_mgr e;
    static JSAMPLE row[70000 * 4], picture[200 * 100 * 4];
    JSAMPROW r[1];

    c.err = jpeg_std_error(&e);
    e.emit_message = quiet;
    e.output_message = silent;
    jpeg_create_decompress(&c);
    JpegSetSrcManager(&c, data, n);
    jpeg_read_header(&c, TRUE);
    if (c.image_width != 200 || c.image_height != 100) return 1;
    if (fast && jpeg_read_picture(&c, (char *)picture, 200 * 4)) return jpegError;
    jpeg_start_decompress(&c);
    r[0] = row;
    while (c.output_scanline < c.output_height && !jpegError) jpeg_read_scanlines(&c, r, 1);
    if (!jpegError) jpeg_finish_decompress(&c);
    return jpegError;
}
int main(int argc, char **argv)
{
    static CARD8 good[100000], bad[100000];
    int f, n, m, k, i, end, fast, tried = 0, hung = 0, crashed = 0;

    for (f = 1; f < argc; f++) {
        FILE *in = fopen(argv[f], "rb");
        n = fread(good, 1, sizeof good, in);
        fclose(in);
        for (k = 0; k < 1500 && hung < 5; k++) {
            srand(k);
            memcpy(bad, good, n);
            m = k % 2 ? 2 + rand() % (n - 2) : n;               /* every second one is cut off */
            for (i = rand() % 6; i > 0; i--) {
                end = rand() % 2 && m > 700 ? 700 : m;          /* half of the damage is in the header */
                bad[2 + rand() % (end - 1)] = rand();
            }
            tried++;
            for (fast = 0; fast < 2; fast++) {
                if (!fork()) {
                    CARD8 *x = malloc(m);
                    alarm(2);
                    memcpy(x, bad, m);
                    _exit(decode(x, m, fast));
                }
                wait(&i);
                if (WIFSIGNALED(i) && WTERMSIG(i) == SIGALRM) hung++;
                else if (WIFSIGNALED(i) || WEXITSTATUS(i) > 1) crashed++;
            }
        }
    }
    printf("%s %d damaged pictures: %d hung the viewer, %d crashed it\n", hung || crashed ? "FAIL" : "ok", tried, hung, crashed);
    return hung || crashed;
}
C
} > damage.c
gcc -std=gnu89 -w -g -O1 -fsanitize=address -I. -o /tmp/damage damage.c $(ls jc*.c jd*.c jf*.c ji*.c jq*.c jutils.c jcomapi.c jerror.c jmemmgr.c jmemnobs.c | sort -u)
ASAN_OPTIONS=detect_leaks=0:exitcode=77 /tmp/damage /tmp/one.jpg /tmp/passes.jpg
S
