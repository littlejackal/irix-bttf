/* SPDX-License-Identifier: GPL-2.0-or-later
   Copyright (C) 2026 littlejackal */
/* Checks the compiled zlib, JPEG and password code against known answers, because MIPSpro has silently
   miscompiled some of it. Build this file itself without optimization.
   usage: selftest DATA      (DATA made by client/viewer/selftest-data.sh) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#include <jpeglib.h>
#include <vncauth.h>

static char *dir;
static int bad = 0;

static unsigned char *
load(char *name, long *n)
{
  char path[1024];
  FILE *f;
  unsigned char *p;
  sprintf(path, "%.900s/%s", dir, name);
  if (!(f = fopen(path, "rb"))) { perror(path); exit(2); }
  fseek(f, 0, 2); *n = ftell(f); rewind(f);
  p = (unsigned char *)malloc(*n + 1);
  if (fread(p, 1, *n, f) != *n) { perror(path); exit(2); }
  fclose(f);
  return p;
}

static void
result(char *name, int ok)
{
  printf("%s %s\n", ok ? "ok  " : "FAIL", name);
  bad += !ok;
}

static void
unzip(char *name, int step)	/* step: how much is passed in at once, as the network would */
{
  long n, want, got = 0;
  unsigned char *in = load(name, &n), *raw = load("raw", &want), *out = (unsigned char *)malloc(want + 1);
  char text[100];
  z_stream z;
  int r = Z_OK;
  memset(&z, 0, sizeof z);
  inflateInit(&z);
  z.next_in = in; z.next_out = out;
  while (r == Z_OK && (z.next_in < in + n)) {
    z.avail_in = in + n - z.next_in < step ? in + n - z.next_in : step;
    z.avail_out = want + 1 - (z.next_out - out);
    r = inflate(&z, Z_SYNC_FLUSH);
  }
  got = z.next_out - out;
  sprintf(text, "zlib %s, %d bytes at a time", name, step);
  result(text, r == Z_STREAM_END && got == want && memcmp(out, raw, want) == 0);
  inflateEnd(&z); free(in); free(raw); free(out);
}

extern boolean jpeg_read_picture(j_decompress_ptr, char *, long);	/* jdswar.c */

static void
jpeg(int fast)
{
  struct jpeg_decompress_struct c;
  struct jpeg_error_mgr e;
  FILE *f;
  char path[1024];
  long n, off = 0;
  unsigned char *want = load("jpg.raw", &n), *got = (unsigned char *)malloc(n);
  JSAMPROW row;
  long x, worst = 0;
  sprintf(path, "%.900s/jpg", dir);
  if (!(f = fopen(path, "rb"))) { perror(path); exit(2); }
  c.err = jpeg_std_error(&e);
  jpeg_create_decompress(&c);
  jpeg_stdio_src(&c, f);
  jpeg_read_header(&c, TRUE);
  if (fast) {
    if ((long)c.image_width * c.image_height * 4 != n) { result("fast JPEG size", 0); return; }
    if (!jpeg_read_picture(&c, (char *)got, (long)c.image_width * 4)) {
      printf("--   fast JPEG isn't for this ABI or picture\n");
      jpeg_destroy_decompress(&c); fclose(f); free(want); free(got);
      return;
    }
    jpeg_destroy_decompress(&c); fclose(f);
    for (x = 0; x < n; x++) if (x % 4 && got[x] != want[x]) worst = 1;
    result("fast JPEG", worst == 0);
    return;
  }
  c.out_color_space = JCS_RGB; c.dct_method = JDCT_IFAST; c.do_fancy_upsampling = FALSE;
  jpeg_start_decompress(&c);
  if (c.output_components != 4 || (long)c.output_width * c.output_height * 4 != n) { result("JPEG size", 0); return; }
  while (c.output_scanline < c.output_height) {
    row = got + off; jpeg_read_scanlines(&c, &row, 1); off += c.output_width * 4;
  }
  jpeg_finish_decompress(&c); jpeg_destroy_decompress(&c); fclose(f);
  for (x = 0; x < n; x++) if (x % 4 && abs((int)got[x] - want[x]) > worst) worst = abs((int)got[x] - want[x]);
  result("JPEG", worst == 0);
}

int
main(int argc, char **argv)
{
  static unsigned char want[16] = {0};
  unsigned char c[16], *key;
  long n;
  int i;
  dir = argc > 1 ? argv[1] : "selftest-data";
  for (i = 0; i < 16; i++) c[i] = i * 17;
  vncEncryptBytes(c, "Test-pw1");
  key = load("auth", &n);
  result("password", n == 16 && memcmp(c, key, 16) == 0);
  unzip("z1", 100000000); unzip("z6", 100000000); unzip("z9", 1000); unzip("zfixed", 7); unzip("z1", 1460);
  jpeg(0); jpeg(1);
  printf(bad ? "%d FAILED\n" : "all right\n", bad);
  return bad;
}
