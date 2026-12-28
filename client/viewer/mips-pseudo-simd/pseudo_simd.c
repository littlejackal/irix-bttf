/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Milan Malich */
/* pseudo_simd.c -- the table of constants and the complete routines.

   Every routine is an example of its own: head, middle and rest of a loop,
   the constants copied once, the form of the numbers at each step.  The
   `_plain` twins are the ordinary loops that the tests compare with.  They
   also do the last numbers of every row, those that do not fill a register.

   All routines have the same frame:

     #if PSIMD_FAST                        not on O32
       const psimd_k kk = *psimd_constants, *k = &kk;
                                           the constants, loaded once
       for (; n > 0 && (address & 7); ...) head: one by one up to a multiple
                                           of 8 (or loads for any address)
       for (; n >= 8; n -= 8, ...)         middle: 8 bytes a round
     #endif
     ..._plain (what is left)              rest, or everything on O32

   In the comments a register is written as four groups of four hexadecimal
   digits, lane 3 first.  "Count" is how many times the bias is in it.  */
#include "pseudo_simd.h"

const psimd_k psimd_values = PSIMD_VALUES;
/* volatile: the compiler must not find out that this always points to the
   table above.  If it knew, it would build every constant from three to six
   instructions instead of loading it with one.  */
const psimd_k *volatile psimd_constants = &psimd_values;

/* ---- fade: eight pixels with two multiplications ------------------------

   Eight bytes side by side have no room for the products, which need 16
   bits.  So the even bytes and the odd bytes go to one register each, where
   every pixel has a free byte above it.  With t = 160:

     x                  3c00 5a0a 80ff 28c8    60 0 90 10 128 255 40 200
     even bytes         0000 000a 00ff 00c8     0   10     255    200
     * 160              0000 0640 9f60 7d00    four products at once
     >> 8, & low        0000 0006 009f 007d     0    6     159    125
     odd bytes          003c 005a 0080 0028    60   90     128     40
     * 160              2580 3840 5000 1900    four products at once
     & high             2500 3800 5000 1900    37   56      80     25
     joined with |      2500 3806 509f 197d    37 0 56 6 80 159 25 125  */

void psimd_fade_plain(unsigned char *p, int n, int t)
{
  for (; n > 0; n--, p++) *p = (unsigned char) (*p * t >> 8);
}

void psimd_fade(unsigned char *p, int n, int t)
{
#if PSIMD_FAST
  const psimd_k kk = *psimd_constants, *k = &kk;
  const psimd_t factor = (psimd_t) (long long) t;         /* the same for all lanes: a plain number, not ALL4 */
  for (; n > 0 && ((size_t) p & 7); n--, p++) *p = (unsigned char) (*p * t >> 8);    /* head */
  for (; n >= 8; n -= 8, p += 8) {
    psimd_t x = PSIMD_LOAD(p);                            /* p is at a multiple of 8 now */
    psimd_t even = psimd_even_bytes(k, x) * factor;       /* four products, up to 65280 each */
    psimd_t odd = psimd_odd_bytes(k, x) * factor;
    /* The result is the upper byte of each product.  Those of `odd` are
       already where the odd bytes belong.  */
    PSIMD_STORE(p, ((even >> 8) & k->low) | (odd & k->high));
  }
#endif
  for (; n > 0; n--, p++) *p = (unsigned char) (*p * t >> 8);                        /* rest */
}

/* ---- mix: two pictures, one multiplication per four pixels --------------

   a * t + b * (256 - t) looks like two multiplications.  Written as
   b * 256 + (a - b) * t it is one, and b * 256 is a shift.  For one lane with
   a = 200, b = 100, t = 64: 25600 + 100 * 64 = 32000, / 256 = 125.  */

void psimd_mix_plain(unsigned char *dst, const unsigned char *a, const unsigned char *b, int n, int t)
{
  for (; n > 0; n--, dst++, a++, b++) *dst = (unsigned char) ((*a * t + *b * (256 - t)) >> 8);
}

void psimd_mix(unsigned char *dst, const unsigned char *a, const unsigned char *b, int n, int t)
{
#if PSIMD_FAST
  const psimd_k kk = *psimd_constants, *k = &kk;
  const psimd_t factor = (psimd_t) (long long) t;
  /* Three pointers cannot all be brought to a multiple of 8, so the loads
     and the store take any address.  */
  for (; n >= 8; n -= 8, dst += 8, a += 8, b += 8) {
    psimd_t x = PSIMD_LOAD_ANY(a), y = PSIMD_LOAD_ANY(b), xe, ye, xo, yo, even, odd;
    xe = psimd_even_bytes(k, x); ye = psimd_even_bytes(k, y);         /* pixels in lanes, 0..255: */
    xo = psimd_odd_bytes(k, x); yo = psimd_odd_bytes(k, y);           /* both forms at once */
    /* a * t + b * (256 - t) = b * 256 + (a - b) * t.  (a - b) * t alone
       does not fit into the lanes, the sum does: 0 to 65280.  xe - ye may
       be negative and borrow; the sum has paid that back.  */
    even = (ye << 8) + (xe - ye) * factor;
    odd = (yo << 8) + (xo - yo) * factor;
    PSIMD_STORE_ANY(dst, ((even >> 8) & k->low) | (odd & k->high));   /* / 256 and joined, as in fade */
  }
#endif
  psimd_mix_plain(dst, a, b, n, t);
}

/* ---- average: eight lanes of 8 bits -------------------------------------

   The only routine that needs no unpacking at all: psimd_avg8 gets along
   without a ninth bit.  Five instructions calculate eight pixels.  */

void psimd_average_plain(unsigned char *dst, const unsigned char *a, const unsigned char *b, int n)
{
  for (; n > 0; n--, dst++, a++, b++) *dst = (unsigned char) ((*a + *b) >> 1);
}

void psimd_average(unsigned char *dst, const unsigned char *a, const unsigned char *b, int n)
{
#if PSIMD_FAST
  const psimd_k kk = *psimd_constants, *k = &kk;
  for (; n >= 8; n -= 8, dst += 8, a += 8, b += 8)
    PSIMD_STORE_ANY(dst, psimd_avg8(k, PSIMD_LOAD_ANY(a), PSIMD_LOAD_ANY(b)));
#endif
  psimd_average_plain(dst, a, b, n);
}

/* ---- blit_key: a decision for every byte, without a jump ----------------

     source               00 41 00 00 00 ff 01 00    0 is transparent
     psimd_nonzero8       00 ff 00 00 00 ff ff 00    the mask
     background           2e 2e 2e 2e 2e 2e 2e 2e
     psimd_select         2e 41 2e 2e 2e ff 01 2e    source where the mask is ff  */

void psimd_blit_key_plain(unsigned char *dst, const unsigned char *src, int n)
{
  for (; n > 0; n--, dst++, src++) if (*src) *dst = *src;
}

void psimd_blit_key(unsigned char *dst, const unsigned char *src, int n)
{
#if PSIMD_FAST
  const psimd_k kk = *psimd_constants, *k = &kk;
  for (; n >= 8; n -= 8, dst += 8, src += 8) {
    psimd_t s = PSIMD_LOAD_ANY(src), d;
    if (s == 0) continue;                                 /* eight transparent pixels: nothing to do */
    d = PSIMD_LOAD_ANY(dst);                              /* what is on the screen */
    PSIMD_STORE_ANY(dst, psimd_select(psimd_nonzero8(k, s), s, d));
  }
#endif
  psimd_blit_key_plain(dst, src, n);
}

/* ---- add_short: numbers with a sign, from memory and back ---------------

   Four `short` from memory are in two's complement, and nobody has borrowed
   from a neighbour.  Added like that, a carry out of a negative number would
   go into the lane above.  With the bias no number is negative any more:

     x                    fff9 012c ffff 0005    -7, 300, -1, 5
     y                    0028 001e 0014 000a    40, 30, 20, 10
     x ^ bias             7ff9 812c 7fff 8005    count 1
     y ^ bias             8028 801e 8014 800a    count 1
     added                0022 014b 0014 000f    count 2: not readable, but exact
     - bias               8021 814a 8013 800f    count 1
     ^ bias               0021 014a 0013 000f    33, 330, 19, 15, as in memory  */

void psimd_add_short_plain(short *a, const short *b, int n)
{
  for (; n > 0; n--, a++, b++) *a = (short) (*a + *b);
}

void psimd_add_short(short *a, const short *b, int n)
{
#if PSIMD_FAST
  if ((((size_t) a | (size_t) b) & 7) == 0) {
    const psimd_t bias = psimd_constants->bias;
    for (; n >= 4; n -= 4, a += 4, b += 4) {
      psimd_t x = PSIMD_LOAD(a) ^ bias, y = PSIMD_LOAD(b) ^ bias;     /* the bias is in each once */
      psimd_t sum = x + y - bias;                                     /* twice, minus once: once */
      PSIMD_STORE(a, sum ^ bias);                                     /* two's complement again */
    }
  }
#endif
  psimd_add_short_plain(a, b, n);
}

/* ---- add_limited: bytes to lanes, both forms, test before limiting ------

   With the pixels 60, 0, 90, 250 and the changes 5, -3, 0, 10:

     bytes to lanes       003c 0000 005a 00fa
     change, sum form     0004 fffd 0000 000a    0004: the -3 beside it borrowed
     added                0040 fffd 005a 0104    65, -3, 90, 260
     & high               0000 ff00 0000 0100    not 0: something is outside 0..255
     psimd_limit          0041 0000 005a 00ff    65, 0, 90, 255  */

void psimd_add_limited_plain(unsigned char *p, const short *change, int n)
{
  for (; n > 0; n--, p++, change++) {
    int x = *p + *change;
    *p = (unsigned char) (x < 0 ? 0 : x > 255 ? 255 : x);
  }
}

void psimd_add_limited(unsigned char *p, const short *change, int n)
{
#if PSIMD_FAST
  if ((((size_t) p & 3) | ((size_t) change & 7)) == 0) {              /* else the ordinary loop does it all */
    const psimd_k kk = *psimd_constants, *k = &kk;
    for (; n >= 4; n -= 4, p += 4, change += 4) {
      psimd_t x = psimd_bytes_to_lanes(k, PSIMD_LOAD32(p));           /* 0..255: both forms at once */
      x += psimd_from_memory(k, PSIMD_LOAD(change));                  /* sum form */
      if (psimd_outside255(k, x))                                     /* rare in real pictures */
        x = psimd_limit(k, x);
      PSIMD_STORE32(p, psimd_lanes_to_bytes(k, x));                   /* four pixels at once */
    }
  }
#endif
  psimd_add_limited_plain(p, change, n);
}

/* ---- mix_audio: 16-bit samples, a volume for each channel, limiting -----

   Two things do not fit into 16 bits here.  The sum of two samples needs 17,
   so psimd_add_sat looks for sums that went over, and replaces them only
   then.  And a sample times its volume needs 24, so psimd_scale2 multiplies
   two samples at a time, with 32 bits of room each: one multiplication is
   the left channel, the other the right one.

   The two are not worth the same.  Per sample on an R10000 at 195 MHz, quiet
   sound, GCC 16 -march=mips3:

                                   ordinary   lanes, multiples of 8   any address
     full volume, only adding        49 ns            16 ns              26 ns
     with volumes                    49 ns            47 ns              62 ns

   Each of the two `dmult` keeps the processor busy for about 10 cycles, so
   they cost nearly as much as the four `mult` of the ordinary loop.  That is
   why full volume has a loop of its own, and why a voice with volumes takes
   the lanes only at multiples of 8.  */

static short limit_sample(int x) { return (short) (x < -32768 ? -32768 : x > 32767 ? 32767 : x); }

void psimd_mix_audio_plain(short *dst, const short *src, int n, int left, int right)
{
  for (; n >= 2; n -= 2, dst += 2, src += 2) {
    dst[0] = limit_sample(dst[0] + (src[0] * left >> 8));
    dst[1] = limit_sample(dst[1] + (src[1] * right >> 8));
  }
  if (n > 0) dst[0] = limit_sample(dst[0] + (src[0] * left >> 8));
}

void psimd_mix_audio(short *dst, const short *src, int n, int left, int right)
{
#if PSIMD_FAST
  const psimd_k kk = *psimd_constants, *k = &kk;
  /* Buffers of pairs are often at a multiple of 4 only.  If both are, one
     pair in the ordinary way brings both to a multiple of 8.  */
  if (n >= 2 && ((size_t) dst & 7) == 4 && ((size_t) src & 7) == 4) {
    psimd_mix_audio_plain(dst, src, 2, left, right);
    n -= 2; dst += 2; src += 2;
  }
  if (left == 256 && right == 256) {                      /* full volume: nothing to multiply */
    if ((((size_t) dst | (size_t) src) & 7) == 0)
      for (; n >= 4; n -= 4, dst += 4, src += 4)          /* memory form in and out: no bias at all */
        PSIMD_STORE(dst, psimd_add_sat(k, PSIMD_LOAD(dst), PSIMD_LOAD(src)));
    else
      for (; n >= 4; n -= 4, dst += 4, src += 4)
        PSIMD_STORE_ANY(dst, psimd_add_sat(k, PSIMD_LOAD_ANY(dst), PSIMD_LOAD_ANY(src)));
  } else if ((((size_t) dst | (size_t) src) & 7) == 0) {
    /* Sample 0 is in lane 3 on an SGI and in lane 0 on a PC.  */
    const int c31 = PSIMD_BIG_ENDIAN ? left : right, c20 = PSIMD_BIG_ENDIAN ? right : left;
    for (; n >= 4; n -= 4, dst += 4, src += 4) {          /* two pairs of samples a round */
      psimd_t voice = psimd_from_memory(k, PSIMD_LOAD(src));          /* sum form */
      voice = psimd_scale2(k, voice, c31, c20);                       /* times the volumes, sum form */
      voice = psimd_to_memory(k, voice);                              /* two's complement: psimd_add_sat wants that */
      PSIMD_STORE(dst, psimd_add_sat(k, PSIMD_LOAD(dst), voice));
    }
  }
#endif
  psimd_mix_audio_plain(dst, src, n, left, right);        /* the rest, beginning with a left sample */
}

/* ---- sad: differences, absolute values, a sum kept in lanes -------------

   Each lane adds up its own column of differences.  The four sums are added
   only now and then, before a lane or their total could overflow.  */

unsigned int psimd_sad_plain(const unsigned char *a, const unsigned char *b, int n)
{
  unsigned int sum = 0;
  for (; n > 0; n--, a++, b++) sum += (unsigned int) (*a > *b ? *a - *b : *b - *a);
  return sum;
}

unsigned int psimd_sad(const unsigned char *a, const unsigned char *b, int n)
{
  unsigned int sum = 0;
#if PSIMD_FAST
  const psimd_k kk = *psimd_constants, *k = &kk;
  while (n >= 8) {
    /* The four lanes add up 2 * 255 a round.  After 32 rounds they hold at
       most 16320 each and 65280 together, which psimd_total still takes.  */
    int rounds = n / 8 > 32 ? 32 : n / 8;
    psimd_t lanes = 0;                                    /* four sums */
    n -= 8 * rounds;
    for (; rounds > 0; rounds--, a += 8, b += 8) {
      psimd_t x = PSIMD_LOAD_ANY(a), y = PSIMD_LOAD_ANY(b);
      /* The differences are -255..255 in sum form; psimd_abs takes that and
         gives lanes without a sign, which can be added up.  */
      lanes += psimd_abs(k, psimd_even_bytes(k, x) - psimd_even_bytes(k, y));
      lanes += psimd_abs(k, psimd_odd_bytes(k, x) - psimd_odd_bytes(k, y));
    }
    sum += psimd_total(lanes);                            /* the four lanes to one number */
  }
#endif
  return sum + psimd_sad_plain(a, b, n);
}

/* ---- slope: two 16.16 numbers per register ------------------------------

   A 16.16 number has its whole part in the upper 16 bits and the fraction in
   the lower ones.  Two registers hold four of them, and one store writes the
   four whole parts.  With z = 0040.1234 and dz = 0001.9000 on an SGI:

     a                    0040 1234 0043 3234    numbers 0 and 2
     b = a + step         0041 a234 0044 c234    numbers 1 and 3
     a & odd              0040 0000 0043 0000    whole parts of 0 and 2
     (b >> 16) & even     0000 0041 0000 0044    whole parts of 1 and 3
     joined with |        0040 0041 0043 0044    in the order of the memory

   Then both registers move on by four steps.  */

void psimd_slope_plain(short *out, int n, int z, int dz)
{
  for (; n > 0; n--, z += dz) *out++ = (short) (z >> 16);
}

void psimd_slope(short *out, int n, int z, int dz)
{
#if PSIMD_FAST
  /* The lower number of a pair would borrow from the upper one if it went
     below 0, so every number of the line has to be 0..2^31-1.  The line is
     straight: testing its two ends is enough.  */
  const long long last = (long long) z + (long long) (n - 1) * dz;
  if (n >= 8 && ((size_t) out & 1) == 0 && z >= 0 && z <= 0x7FFFFFFF && last >= 0 && last <= 0x7FFFFFFF) {
    const psimd_k kk = *psimd_constants, *k = &kk;
    const psimd_t even = k->even, odd = k->odd;
    psimd_t a, b, step = psimd_same2(dz);                             /* dz for both halves */
    for (; (size_t) out & 7; n--, z += dz) *out++ = (short) (z >> 16);               /* head */
#if PSIMD_BIG_ENDIAN
    a = psimd_pair((unsigned int) z, (unsigned int) (z + 2 * dz));    /* numbers 0 and 2 */
    b = a + step;                                                     /* numbers 1 and 3 */
#else
    b = psimd_pair((unsigned int) (z + 2 * dz), (unsigned int) z);    /* numbers 2 and 0 */
    a = b + step;                                                     /* numbers 3 and 1 */
#endif
    step <<= 2;                                                       /* 4 * dz for both */
    for (; n >= 4; n -= 4, z += 4 * dz, out += 4, a += step, b += step)
      PSIMD_STORE(out, (a & odd) | ((b >> 16) & even));               /* the four whole parts */
  }
#endif
  psimd_slope_plain(out, n, z, dz);
}

/* ---- row: a carry that is wanted ----------------------------------------

   A carry from one lane into the next is an error only if it is not wanted.
   Here the lower lane is the fraction of the number in the upper one:

              place in the texture   fraction   free
     x             00002340            c000     0000
     x += dx       00002342            2000     0000    dx is 1 and 6000/10000:
     x += dx       00002343            8000     0000    c000 + 6000 carries, so
     x += dx       00002344            e000     0000    the place moves by 2  */

void psimd_row_plain(unsigned char *out, int n, const unsigned char *texture, int width, int s, int t, int ds, int dt)
{
  for (; n > 0; n--, s += ds, t += dt) *out++ = texture[(t >> 16) * width + (s >> 16)];
}

void psimd_row(unsigned char *out, int n, const unsigned char *texture, int width, int s, int t, int ds, int dt)
{
#if PSIMD_FAST
  /* x: the place in the texture in the upper half, the fraction of s in
     bits 16 to 31 below it.  Adding dx steps both, and the fraction's carry
     moves the place by itself.  The fraction of t is kept apart; when it
     goes over, the place moves down one line.  */
  psimd_t x = ((psimd_t) (long long) ((t >> 16) * width) << 32) + ((psimd_t) (long long) s << 16);
  psimd_t dx = ((psimd_t) (long long) ((dt >> 16) * width) << 32) + ((psimd_t) (long long) ds << 16);
  psimd_t line = (psimd_t) (unsigned int) width << 32, carry;         /* one line down, in the units of x */
  unsigned int f = (unsigned int) t << 16, df = (unsigned int) dt << 16;        /* fraction of t, at the upper end */
  for (; n > 0; n--) {
    *out++ = texture[(int) ((long long) x >> 32)];        /* the upper half, with its sign */
    x += dx; f += df;                                     /* both can go over */
    carry = f < df; PSIMD_HIDE(carry);                    /* 1 if the fraction of t went over */
    x += (0 - carry) & line;                              /* 0 - 1 is all ones: then one line more */
  }
#else
  psimd_row_plain(out, n, texture, width, s, t, ds, dt);
#endif
}

/* ---- transpose4x4: four loads, four exchanges, four stores -------------- */

void psimd_transpose4x4_plain(short *m)
{
  int i, j;
  for (i = 0; i < 4; i++)
    for (j = i + 1; j < 4; j++) { short t = m[4 * i + j]; m[4 * i + j] = m[4 * j + i]; m[4 * j + i] = t; }
}

void psimd_transpose4x4(short *m)
{
#if PSIMD_FAST
  if (((size_t) m & 7) == 0) {
    const psimd_k kk = *psimd_constants, *k = &kk;
    /* Two's complement lanes are separate already: nothing borrows, and the
       numbers are only moved, so no bias is needed.  */
    psimd_t a = PSIMD_LOAD(m), b = PSIMD_LOAD(m + 4), c = PSIMD_LOAD(m + 8), d = PSIMD_LOAD(m + 12);
    psimd_transpose_rows(k, &a, &b, &c, &d);
    PSIMD_STORE(m, a); PSIMD_STORE(m + 4, b); PSIMD_STORE(m + 8, c); PSIMD_STORE(m + 12, d);
    return;
  }
#endif
  psimd_transpose4x4_plain(m);
}

/* ---- hadamard4x4: additions in sum form, and the count of the bias ------

   A transform in two dimensions: first down the columns, then along the
   rows.  Adding two registers adds two whole rows, that is four columns at
   once, so the first pass needs no rearranging.  For the second one the
   block is transposed, treated in the same way, and transposed back.

   The additions want the sum form (count 0), the transposition wants
   separate lanes (count 1).  Instead of adding and removing the bias each
   time, the count is written down and corrected with one constant.  */

void psimd_hadamard4x4_plain(short *m)
{
  int i, j, x[16];
  for (j = 0; j < 4; j++) {                               /* down the columns */
    int a = m[j], b = m[4 + j], c = m[8 + j], d = m[12 + j];
    x[j] = a + b + c + d; x[4 + j] = a + b - c - d; x[8 + j] = a - b - c + d; x[12 + j] = a - b + c - d;
  }
  for (i = 0; i < 4; i++) {                               /* along the rows */
    int a = x[4 * i], b = x[4 * i + 1], c = x[4 * i + 2], d = x[4 * i + 3];
    m[4 * i] = (short) (a + b + c + d); m[4 * i + 1] = (short) (a + b - c - d);
    m[4 * i + 2] = (short) (a - b - c + d); m[4 * i + 3] = (short) (a - b + c - d);
  }
}

/* One pass down the columns: whole rows are added, four columns at once.
   Each line gives the count of BIAS in the result for inputs that all have
   the count n.  */
#define PSIMD_HADAMARD_PASS(a, b, c, d) { \
  psimd_t s0 = a + d, s1 = b + c, d0 = a - d, d1 = b - c;   /* 2n, 2n, 0, 0: a difference loses the bias */ \
  a = s0 + s1;                                              /* 4n */ \
  b = d0 + d1;                                              /* 0 */ \
  c = s0 - s1;                                              /* 0 */ \
  d = d0 - d1;                                              /* 0 */ }

void psimd_hadamard4x4(short *m)
{
#if PSIMD_FAST
  if (((size_t) m & 7) == 0) {
    const psimd_k kk = *psimd_constants, *k = &kk;
    const psimd_t bias = k->bias;
    psimd_t a = psimd_from_memory(k, PSIMD_LOAD(m)), b = psimd_from_memory(k, PSIMD_LOAD(m + 4));
    psimd_t c = psimd_from_memory(k, PSIMD_LOAD(m + 8)), d = psimd_from_memory(k, PSIMD_LOAD(m + 12));
    PSIMD_HADAMARD_PASS(a, b, c, d)                       /* sum form in and out: count 0 */
    a += bias; b += bias; c += bias; d += bias;           /* count 1: separate, for the transposition */
    psimd_transpose_rows(k, &a, &b, &c, &d);
    PSIMD_HADAMARD_PASS(a, b, c, d)                       /* count 4, 0, 0, 0 */
    a -= 3 * bias; b += bias; c += bias; d += bias;       /* count 1 again; 3 * bias is one constant */
    psimd_transpose_rows(k, &a, &b, &c, &d);
    PSIMD_STORE(m, a ^ bias); PSIMD_STORE(m + 4, b ^ bias);           /* separate with bias -> memory */
    PSIMD_STORE(m + 8, c ^ bias); PSIMD_STORE(m + 12, d ^ bias);
    return;
  }
#endif
  psimd_hadamard4x4_plain(m);
}
