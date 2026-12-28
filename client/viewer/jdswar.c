/*
 * jpeg_read_picture(): a faster way through libjpeg 6b for video in the browser's window.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Parts come from jdhuff.c, jddctmgr.c, jidctfst.c and jdmerge.c of the Independent JPEG Group's software, changed.
 * Copyright (C) 1991-1998, Thomas G. Lane. Its README has the conditions.
 *
 * MIPS III has no vector instructions, but its registers have 64 bits. Here each holds four 16-bit numbers, so the
 * inverse DCT works on four columns or rows at once and the colour conversion on four pixels. 16x16 pixels at a
 * time go straight into the picture. The pixels are exactly those of JDCT_IFAST without fancy upsampling.
 *
 * A register holds the numbers as one sum, a3 * 2^48 + a2 * 2^32 + a1 * 2^16 + a0. Whole registers can be added and
 * subtracted, even if some of the numbers are negative. Only before shifting or taking the numbers apart, adding
 * BIAS makes them all positive.
 *
 * Reading eight bytes at once, the test for a byte 0xFF in them, the multiplication by a fraction and the table of
 * masks are those of the library in mips-pseudo-simd/. This file needs its two headers and nothing else of it.
 */

#define JPEG_INTERNALS
#include "jinclude.h"
#include "jpeglib.h"
#include "jdhuff.h"

/* After jpeg_read_header(). TRUE: the picture is at out, as 32-bit words with red in the lowest byte, and only
   jpeg_destroy_decompress() is left to do. FALSE: nothing has happened, go on with jpeg_start_decompress(). */
extern boolean jpeg_read_picture JPP((j_decompress_ptr cinfo, char *out, long bytes_per_line));

#if defined(_MIPS_SIM) && _MIPS_SIM == 1	/* -32 has only 32-bit registers */

GLOBAL(boolean)
jpeg_read_picture (j_decompress_ptr cinfo, char *out, long bytes_per_line)
{
  return FALSE;
}

#else

#include "pseudo_simd.h"

typedef psimd_t lanes;				/* four 16-bit numbers in one register; lane 0 is the lowest */
typedef unsigned int pixel;			/* red in the lowest byte, then green, then blue */

#define REGISTER_BITS 64
#define REGISTER_BYTES 8
#define HALF_BITS 32
#define LANE_BITS 16
#define BIAS 0x8000				/* added to each lane, it makes -32768..32767 positive */

/* The picture comes in groups of 16x16 pixels: four blocks of brightness, then one of blue and one of red. */
#define GROUP_SIZE 16
#define BRIGHTNESS_BLOCKS 4
#define BLUE_BLOCK 4
#define RED_BLOCK 5
#define GROUP_BLOCKS 6
#define COMPONENTS 3				/* brightness, blue, red */

/* The quantizers make the coefficients 4 times too large, and the inverse DCT's results are 8 times larger again. */
#define COEF_SCALE_BITS 2			/* IFAST_SCALE_BITS in jdct.h */
#define SAMPLE_SCALE_BITS (COEF_SCALE_BITS + 3)
#define SAMPLE_END ((MAXJSAMPLE + 1) << SAMPLE_SCALE_BITS)	/* the first number that is too large for a sample */
#define GREY (CENTERJSAMPLE << SAMPLE_SCALE_BITS)		/* what the results need added */

/* The place of a coefficient in its block is row * 8 + column. These tell from several places, ORed, whether there
   are any in some rows or columns. */
#define COLUMNS_2_TO_7 0x06
#define COLUMNS_4_TO_7 0x04
#define ROWS_1_TO_7 0x38
#define ROWS_2_TO_7 0x30
#define ROWS_4_TO_7 0x20

typedef union {
  JCOEF one[DCTSIZE2];
  lanes four[DCTSIZE2 / 4];			/* two registers for each row */
} coef_block;

typedef struct { lanes red, green, blue; } colour_offsets;	/* what the colour adds to the brightness of four pixels */

/* In a Huffman code's symbol for the AC coefficients: how many zeros come before the value, and its number of bits */
#define SYMBOL_RUN(symbol) ((symbol) >> 4)
#define SYMBOL_SIZE(symbol) ((symbol) & 15)
#define LONGEST_RUN 15				/* without a value it means 16 zeros; a shorter one ends the block */
#define LONGEST_CODE 16

/* An entry of the lookup table has all about the next LOOKUP_BITS bits, if the code and the bits of its value are among
   them and the value has at most MAX_VALUE_BITS bits: the value, the run and how many bits to drop. 0 otherwise.
   Value 0 with a run below LONGEST_RUN is the end of a block. */
#define LOOKUP_BITS 10
#define MAX_VALUE_BITS 7
#define MAKE_ENTRY(value, run, length) ((short) ((value) << 8 | (run) << 4 | (length)))
#define ENTRY_VALUE(entry) ((entry) >> 8)
#define ENTRY_RUN(entry) (((entry) >> 4) & 15)
#define ENTRY_LENGTH(entry) ((entry) & 15)

typedef struct {
  boolean valid;
  UINT8 bits[LONGEST_CODE + 1], huffval[256];	/* what it was made from */
  int symbols;
  INT32 maxcode[LONGEST_CODE + 2], valoffset[LONGEST_CODE + 1];	/* as in d_derived_tbl */
  short lookup[1 << LOOKUP_BITS];
} huffman_table;

typedef struct {
  struct jpeg_entropy_decoder pub;		/* its insufficient_data: the data ended too early */
  psimd_t bits;					/* the next bits of the data, from the upper end down */
  int bits_left;				/* how many of them */
  int last_dc[COMPONENTS];
  unsigned int restarts_to_go;
  const huffman_table *dc_table[COMPONENTS], *ac_table[COMPONENTS];
  short scale[COMPONENTS][DCTSIZE2];		/* the quantizers, with the factors of the inverse DCT */
  int places[GROUP_BLOCKS];			/* for each block, the places of its coefficients ORed */
  coef_block block[GROUP_BLOCKS];
} group_reader;

/* The inverse DCT's factors, as 256ths. The larger ones are taken apart into a whole number and a fraction. */
#define FRACTION_0_414 106			/* 0.414213562 */
#define FRACTION_0_082 21			/* 1.082392200 = 1 + 0.082 */
#define FRACTION_0_152 39			/* 1.847759065 = 2 - 0.152 */
#define FRACTION_0_387 99			/* 2.613125930 = 3 - 0.387 */
#define BIAS_TIMES(fraction) PSIMD_ALL4(BIAS / 256 * (fraction))

/* What is added to blue, red and green has this added in the tables, so that it is positive. */
#define OFFSET_BIAS 256

/* A compiler may build each 64-bit constant from several instructions, every time. Loading it takes one.
   The pointer to them is volatile so that the compiler can't know the table. If it does, GCC builds them after all, and
   MIPSpro with -mips4 works out every limit below, needed or not, which takes a third longer on an R10000.
   The library's constants (constant->bias, constant->low, ...) come first and the decoder's own behind them,
   OWN(name), so that one register reaches them all. */
#define OWN_CONSTANTS(X) \
  X(BIAS_2_TIMES, 2 * PSIMD_ALL4(BIAS)) \
  X(BIAS_4_TIMES, 4 * PSIMD_ALL4(BIAS)) \
  X(UPPER_HALF, 0xFFFFFFFF00000000ULL) \
  X(GREY_LESS_0_BIAS, PSIMD_ALL4(GREY)) \
  X(GREY_LESS_1_BIAS, PSIMD_ALL4(GREY) - PSIMD_ALL4(BIAS)) \
  X(GREY_LESS_2_BIAS, PSIMD_ALL4(GREY) - 2 * PSIMD_ALL4(BIAS)) \
  X(OUTSIDE_SAMPLE, PSIMD_ALL4(0x10000 - SAMPLE_END))		/* the bits that no sample from 0 to 255 has */ \
  X(SAMPLE_END_TO_BIAS, PSIMD_ALL4(BIAS - SAMPLE_END))		/* sets the upper bit of what is too large */ \
  X(OFFSET_BIASES, PSIMD_ALL4(OFFSET_BIAS)) \
  X(BIAS_TIMES_0_414, BIAS_TIMES(FRACTION_0_414)) \
  X(BIAS_TIMES_1_082, PSIMD_ALL4(BIAS) + BIAS_TIMES(FRACTION_0_082)) \
  X(BIAS_TIMES_1_414, PSIMD_ALL4(BIAS) + BIAS_TIMES(FRACTION_0_414)) \
  X(BIAS_TIMES_1_847, 2 * PSIMD_ALL4(BIAS) - BIAS_TIMES(FRACTION_0_152)) \
  X(BIAS_TIMES_2_613, 3 * PSIMD_ALL4(BIAS) - BIAS_TIMES(FRACTION_0_387))
#define X(name, value) OWN_##name,
enum { OWN_CONSTANTS(X) OWN_COUNT };
#undef X
#define X(name, value) value,
typedef struct { psimd_k library; psimd_t own[OWN_COUNT + 1]; } constant_table;
static const constant_table constant_values = { PSIMD_VALUES, { OWN_CONSTANTS(X) 0 } };
#undef X
static const constant_table *volatile constants = &constant_values;
#define OWN(name) (((const constant_table *) constant)->own[OWN_##name])

/* ---- Reading the coefficients ---- */

static huffman_table table_cache[2][NUM_HUFF_TBLS];	/* video brings the same tables with every picture */

/* The number that a value's bits stand for; as HUFF_EXTEND() in jdhuff.c */
#define SIGNED_VALUE(raw, size) ((raw) < (1 << ((size) - 1)) ? (raw) - (1 << (size)) + 1 : (raw))

LOCAL(const huffman_table *)
get_table (j_decompress_ptr cinfo, boolean is_dc, int number)
{
  JHUFF_TBL *source = NULL;
  d_derived_tbl *derived = NULL;
  huffman_table *table;
  int symbol_index, length, i, code, rest;

  if (number >= 0 && number < NUM_HUFF_TBLS)
    source = is_dc ? cinfo->dc_huff_tbl_ptrs[number] : cinfo->ac_huff_tbl_ptrs[number];
  if (source == NULL) {
    jpeg_make_d_derived_tbl(cinfo, is_dc, number, &derived);	/* reports the error */
    return NULL;
  }
  table = &table_cache[is_dc ? 0 : 1][number];
  if (table->valid && memcmp(table->bits, source->bits, SIZEOF(table->bits)) == 0 &&
      memcmp(table->huffval, source->huffval, table->symbols) == 0)	/* the rest of huffval is anything */
    return table;

  table->valid = FALSE;
  jpeg_make_d_derived_tbl(cinfo, is_dc, number, &derived);	/* checks the table too */
  MEMCOPY(table->bits, source->bits, SIZEOF(table->bits));
  MEMCOPY(table->huffval, source->huffval, SIZEOF(table->huffval));
  MEMCOPY(table->maxcode, derived->maxcode, SIZEOF(table->maxcode));
  MEMCOPY(table->valoffset, derived->valoffset, SIZEOF(table->valoffset));
  MEMZERO(table->lookup, SIZEOF(table->lookup));
  for (table->symbols = 0, length = 1; length <= LONGEST_CODE; length++)
    table->symbols += table->bits[length];
  for (symbol_index = 0, code = 0, length = 1; length <= LOOKUP_BITS; length++, code <<= 1)
    for (i = 0; i < table->bits[length]; i++, symbol_index++, code++) {
      int symbol = table->huffval[symbol_index];
      int size = is_dc ? symbol : SYMBOL_SIZE(symbol), run = is_dc ? 0 : SYMBOL_RUN(symbol);
      int rest_bits = LOOKUP_BITS - length;		/* what follows the code in the bits looked at */
      if (length + size > LOOKUP_BITS || size > MAX_VALUE_BITS)
	continue;
      for (rest = 0; rest < 1 << rest_bits; rest++) {
	int value = 0;
	if (size) {
	  value = rest >> (rest_bits - size);
	  value = SIGNED_VALUE(value, size);
	} else if (run != LONGEST_RUN)
	  run = 0;
	table->lookup[code << rest_bits | rest] = MAKE_ENTRY(value, run, length + size);
      }
    }
  table->valid = TRUE;
  return table;
}

typedef struct {		/* where the reader is in the data */
  psimd_t bits;
  int bits_left;
  const JOCTET *next;
  const JOCTET *last_whole;	/* the last place with eight bytes to read, or NULL when no more may be taken */
  size_t bytes;			/* how many there were at counted_from */
  const JOCTET *counted_from;
} position;

#define LAST_WHOLE(cinfo, next, bytes) \
  ((cinfo)->unread_marker == 0 && (bytes) >= REGISTER_BYTES ? (next) + ((bytes) - REGISTER_BYTES) : NULL)

#define MARKER_START 0xFF	/* as a byte of the data itself it is followed by a zero */

/* Byte by byte, as jpeg_fill_bit_buffer() does it: near the end of the data, and where a byte is 0xFF. */
LOCAL(void)
fill_slowly (j_decompress_ptr cinfo, position *at)
{
  struct jpeg_source_mgr *source = cinfo->src;
  const JOCTET *next = at->next;
  size_t bytes = at->bytes;
  psimd_t bits = at->bits;
  int bits_left = at->bits_left, byte;

  if (bits_left < 0) {		/* more bits were used than the data has; they were zero */
    if (! cinfo->entropy->insufficient_data) {
      WARNMS(cinfo, JWRN_HIT_MARKER);
      cinfo->entropy->insufficient_data = TRUE;
    }
    bits_left = 0;
  }
  if (cinfo->unread_marker == 0) {
    while (bits_left <= REGISTER_BITS - 8) {
#define NEXT_BYTE \
      if (bytes == 0) { \
	if (! (*source->fill_input_buffer) (cinfo)) \
	  ERREXIT(cinfo, JERR_CANT_SUSPEND); \
	next = source->next_input_byte; bytes = source->bytes_in_buffer; \
      } \
      bytes--; byte = GETJOCTET(*next++);
      NEXT_BYTE
      if (byte == MARKER_START) {
	do {
	  NEXT_BYTE
	} while (byte == MARKER_START);
	if (byte == 0)
	  byte = MARKER_START;
	else {
	  cinfo->unread_marker = byte;
	  break;
	}
      }
      bits |= (psimd_t) byte << (REGISTER_BITS - 8 - bits_left);
      bits_left += 8;
    }
  }
  at->bits = bits; at->bits_left = bits_left; at->next = next; at->bytes = bytes;
  at->last_whole = LAST_WHOLE(cinfo, next, bytes);
}

#define FIRST_BITS(bits, count) ((bits) >> (REGISTER_BITS - (count)))

/* What long_code() finds */
#define FOUND(symbol, length) ((symbol) << 8 | (length))
#define FOUND_SYMBOL(found) ((found) >> 8)
#define FOUND_LENGTH(found) ((found) & 255)

/* A code that the lookup table has no entry for, as jpeg_huff_decode() finds it */
LOCAL(int)
long_code (j_decompress_ptr cinfo, const huffman_table *table, psimd_t bits)
{
  int length = 1;
  INT32 code = (INT32) FIRST_BITS(bits, 1);

  while (code > table->maxcode[length]) {
    length++;
    code = (INT32) FIRST_BITS(bits, length);
  }
  if (length > LONGEST_CODE) {
    WARNMS(cinfo, JWRN_HUFF_BAD_CODE);
    return FOUND(0, length);
  }
  return FOUND(table->huffval[(int) (code + table->valoffset[length])], length);
}

LOCAL(void)
restart (j_decompress_ptr cinfo, group_reader *reader)
{
  if (reader->bits_left > 0)
    cinfo->marker->discarded_bytes += reader->bits_left / 8;
  reader->bits = 0;
  reader->bits_left = 0;
  if (! (*cinfo->marker->read_restart_marker) (cinfo))
    ERREXIT(cinfo, JERR_CANT_SUSPEND);
  reader->last_dc[0] = reader->last_dc[1] = reader->last_dc[2] = 0;
  reader->restarts_to_go = cinfo->restart_interval;
  if (cinfo->unread_marker == 0)
    reader->pub.insufficient_data = FALSE;
}

/* The next six blocks, already multiplied by the quantizers. They have to be zero before. */
LOCAL(void)
read_blocks (j_decompress_ptr cinfo, group_reader *reader)
{
  const psimd_k *constant = &constants->library;
  register psimd_t bits, next_bits;
  register int bits_left;
  register const JOCTET *next, *last_whole;
  position at;
  int block_index;

  if (cinfo->restart_interval) {
    if (reader->restarts_to_go == 0)
      restart(cinfo, reader);
    reader->restarts_to_go--;
  }
  for (block_index = 0; block_index < GROUP_BLOCKS; block_index++)
    reader->places[block_index] = 0;
  if (reader->pub.insufficient_data)
    return;

  bits = reader->bits; bits_left = reader->bits_left;
  next = cinfo->src->next_input_byte; at.bytes = cinfo->src->bytes_in_buffer;
  last_whole = LAST_WHOLE(cinfo, next, at.bytes);

/* At least this many bits afterwards, unless the data end: the longest code (16) and the longest value (15) fit. */
#define ENOUGH_BITS 32
/* The quick way takes as many whole bytes as there is room for. 56 to 63 bits are left then, which is what the OR
   gives. The bits behind them are already there and are ORed again next time. */
#define FILL \
  if (bits_left < ENOUGH_BITS) { \
    if (next <= last_whole && (next_bits = psimd_load_first_up(next), !psimd_full8(constant, next_bits))) { \
      bits |= next_bits >> bits_left; \
      next += (REGISTER_BITS - 1 - bits_left) >> 3; \
      bits_left |= REGISTER_BITS - 8; \
    } else { \
      if (last_whole != NULL) at.bytes -= next - at.counted_from; \
      at.bits = bits; at.bits_left = bits_left; at.next = next; \
      fill_slowly(cinfo, &at); \
      bits = at.bits; bits_left = at.bits_left; next = at.next; last_whole = at.last_whole; at.counted_from = next; \
    } \
  }
#define DROP(count) bits <<= (count); bits_left -= (count);

  at.counted_from = next;
  for (block_index = 0; block_index < GROUP_BLOCKS; block_index++) {
    int component = block_index < BRIGHTNESS_BLOCKS ? 0 : block_index - BRIGHTNESS_BLOCKS + 1;
    int places = 0;
    JCOEF *block = reader->block[block_index].one;
    const short *scale = reader->scale[component];
    const huffman_table *dc_table = reader->dc_table[component], *ac_table = reader->ac_table[component];
    register int index, entry, length, value, run, size, place, found;

    FILL
    entry = dc_table->lookup[FIRST_BITS(bits, LOOKUP_BITS)];
    length = ENTRY_LENGTH(entry);
    if (length) {
      DROP(length)
      value = ENTRY_VALUE(entry);
    } else {
      found = long_code(cinfo, dc_table, bits);
      length = FOUND_LENGTH(found); size = FOUND_SYMBOL(found);
      DROP(length)
      value = 0;
      if (size) {
	value = (int) FIRST_BITS(bits, size);
	DROP(size)
	value = SIGNED_VALUE(value, size);
      }
    }
    value += reader->last_dc[component];
    reader->last_dc[component] = value;
    block[0] = (JCOEF) ((JCOEF) value * scale[0]);

    for (index = 1; index < DCTSIZE2; index++) {	/* in the zigzag order of the data */
      FILL
      entry = ac_table->lookup[FIRST_BITS(bits, LOOKUP_BITS)];
      length = ENTRY_LENGTH(entry);
      if (length) {
	DROP(length)
	value = ENTRY_VALUE(entry);
	run = ENTRY_RUN(entry);
	if (value == 0) {
	  if (run != LONGEST_RUN)
	    break;		/* the end of the block */
	  index += LONGEST_RUN;
	  continue;
	}
	index += run;
      } else {
	found = long_code(cinfo, ac_table, bits);
	length = FOUND_LENGTH(found);
	DROP(length)
	found = FOUND_SYMBOL(found);
	run = SYMBOL_RUN(found);
	size = SYMBOL_SIZE(found);
	if (size == 0) {
	  if (run != LONGEST_RUN)
	    break;
	  index += LONGEST_RUN;
	  continue;
	}
	index += run;
	value = (int) FIRST_BITS(bits, size);
	DROP(size)
	value = SIGNED_VALUE(value, size);
      }
      place = jpeg_natural_order[index];	/* has extra entries for an index that is too large */
      places |= place;
      block[place] = (JCOEF) (value * scale[place]);
    }
    reader->places[block_index] = places;
  }

  if (last_whole != NULL)
    at.bytes -= next - at.counted_from;
  if (bits_left < 0 && ! reader->pub.insufficient_data) {
    WARNMS(cinfo, JWRN_HIT_MARKER);
    reader->pub.insufficient_data = TRUE;
  }
  reader->bits = bits; reader->bits_left = bits_left;
  cinfo->src->next_input_byte = next; cinfo->src->bytes_in_buffer = at.bytes;
}

/* ---- The inverse DCT of jidctfst.c for four columns or rows at once ---- */

/*
 * x * factor, rounded down, for biased = x + BIAS in each lane. The result has no BIAS.
 * psimd_fraction_down(constant, biased, c) is biased * c / 256 for a c below 256, with all four numbers staying in the
 * register, and psimd_fraction_up() the same rounded up. The larger factors are taken apart as FRACTION_... tells.
 * What is subtracted has to be rounded up. OWN(BIAS_TIMES_...) takes away what the BIAS has become.
 */
#define TIMES_0_414(biased) (psimd_fraction_down(constant, biased, FRACTION_0_414) - OWN(BIAS_TIMES_0_414))
#define TIMES_1_082(biased) (psimd_fraction_down(constant, biased, FRACTION_0_082) + (biased) - OWN(BIAS_TIMES_1_082))
#define TIMES_1_414(biased) (psimd_fraction_down(constant, biased, FRACTION_0_414) + (biased) - OWN(BIAS_TIMES_1_414))
#define TIMES_1_847(biased) \
  (((biased) << 1) - psimd_fraction_up(constant, biased, FRACTION_0_152) - OWN(BIAS_TIMES_1_847))
#define TIMES_2_613(biased) \
  (psimd_times(biased, 3) - psimd_fraction_up(constant, biased, FRACTION_0_387) - OWN(BIAS_TIMES_2_613))
#define TIMES_MINUS_2_613(biased) \
  (psimd_fraction_down(constant, biased, FRACTION_0_387) - psimd_times(biased, 3) + OWN(BIAS_TIMES_2_613))

/*
 * out0..out7 = the inverse DCT of in0..in7, which have BIAS. The names tmp.. and z.. are those of jidctfst.c.
 * INVERSE_DCT_2 and _4 are for when all but the first two or four are zero. Their argument is in0 with what the results
 * shall have added. Those of INVERSE_DCT_8 are in0 + in4 and in0 - in4 with the same added.
 */
#define INVERSE_DCT_END \
    tmp6 = tmp12 - tmp7; tmp5 = tmp11 - tmp6; tmp4 = tmp10 + tmp5; \
    out0 = tmp0 + tmp7; out7 = tmp0 - tmp7; out1 = tmp1 + tmp6; out6 = tmp1 - tmp6; \
    out2 = tmp2 + tmp5; out5 = tmp2 - tmp5; out4 = tmp3 + tmp4; out3 = tmp3 - tmp4;

#define INVERSE_DCT_2(in0_adjusted) \
  { lanes tmp4, tmp5, tmp6, tmp7, tmp10, tmp11, tmp12; \
    lanes tmp0 = in0_adjusted, tmp1 = tmp0, tmp2 = tmp0, tmp3 = tmp0; \
    tmp7 = in1 - constant->bias; \
    tmp11 = TIMES_1_414(in1); \
    tmp12 = TIMES_1_847(in1); \
    tmp10 = TIMES_1_082(in1) - tmp12; \
    INVERSE_DCT_END }

#define INVERSE_DCT_4(in0_adjusted) \
  { lanes tmp10 = in0_adjusted, tmp0, tmp1, tmp2, tmp3, tmp4, tmp5, tmp6, tmp7, tmp11, tmp12, tmp13, z5, z11_z13; \
    tmp13 = in2 - constant->bias; \
    tmp12 = TIMES_0_414(in2); \
    tmp0 = tmp10 + tmp13; tmp3 = tmp10 - tmp13; tmp1 = tmp10 + tmp12; tmp2 = tmp10 - tmp12; \
    tmp7 = in1 + in3 - OWN(BIAS_2_TIMES); \
    z11_z13 = in1 - in3 + constant->bias;	/* z11 - z13, and z10 + z12 is the same here */ \
    tmp11 = TIMES_1_414(z11_z13); \
    z5 = TIMES_1_847(z11_z13); \
    tmp10 = TIMES_1_082(in1) - z5; \
    tmp12 = TIMES_2_613(in3) + z5; \
    INVERSE_DCT_END }

#define INVERSE_DCT_8(in0_plus_in4, in0_minus_in4) \
  { lanes tmp10 = in0_plus_in4, tmp11 = in0_minus_in4, tmp0, tmp1, tmp2, tmp3, tmp4, tmp5, tmp6, tmp7, tmp12, tmp13; \
    lanes z5, z10, z11, z12, z13, biased; \
    tmp13 = in2 + in6 - OWN(BIAS_2_TIMES); \
    biased = in2 - in6 + constant->bias; tmp12 = TIMES_1_414(biased) - tmp13; \
    tmp0 = tmp10 + tmp13; tmp3 = tmp10 - tmp13; tmp1 = tmp11 + tmp12; tmp2 = tmp11 - tmp12; \
    z13 = in5 + in3; z10 = in5 - in3; z11 = in1 + in7; z12 = in1 - in7 + constant->bias; \
    tmp7 = z11 + z13 - OWN(BIAS_4_TIMES); \
    biased = z11 - z13 + constant->bias; tmp11 = TIMES_1_414(biased); \
    biased = z10 + z12; z5 = TIMES_1_847(biased); \
    tmp10 = TIMES_1_082(z12) - z5; \
    biased = z10 + constant->bias; tmp12 = TIMES_MINUS_2_613(biased) + z5; \
    INVERSE_DCT_END }

/* A register from the upper or the lower halves of two */
#define JOIN_UPPER(a, b) ((a) >> HALF_BITS << HALF_BITS | (b) >> HALF_BITS)
#define JOIN_LOWER(a, b) ((a) << HALF_BITS | (b) << HALF_BITS >> HALF_BITS)

/* Four rows of four numbers become columns: column3 gets lane 3 of all rows, column0 their lane 0.
   Rows a and b first give their lanes 3 and 1 in turn, and their lanes 2 and 0; so do rows c and d. */
#define TRANSPOSE_LANES(row_a, row_b, row_c, row_d, column3, column2, column1, column0) \
  { lanes b_shifted = (row_b) >> LANE_BITS, d_shifted = (row_d) >> LANE_BITS, ab_31, ab_20, cd_31, cd_20; \
    ab_31 = ((((row_a) >> LANE_BITS) & constant->even) << LANE_BITS) | (b_shifted & constant->even); \
    ab_20 = (((row_a) & constant->even) << LANE_BITS) | ((row_b) & constant->even); \
    cd_31 = ((((row_c) >> LANE_BITS) & constant->even) << LANE_BITS) | (d_shifted & constant->even); \
    cd_20 = (((row_c) & constant->even) << LANE_BITS) | ((row_d) & constant->even); \
    column3 = JOIN_UPPER(ab_31, cd_31); column1 = JOIN_LOWER(ab_31, cd_31); \
    column2 = JOIN_UPPER(ab_20, cd_20); column0 = JOIN_LOWER(ab_20, cd_20); }

/* The upper end of a register, lane 3, is what memory has first on an SGI. */
#if defined(__sgi) || defined(__MIPSEB__) || defined(__BIG_ENDIAN__)
#define LANE3_ROW 0			/* the row of the number in lane 3 */
#define ONE_LANE_DOWN bytes_per_line	/* from there to the row of the number in the lane below */
#define TRANSPOSE(row0, row1, row2, row3, column0, column1, column2, column3) \
  TRANSPOSE_LANES(row0, row1, row2, row3, column0, column1, column2, column3)
#else				/* for tests on a PC */
#define LANE3_ROW 3
#define ONE_LANE_DOWN (-bytes_per_line)
#define TRANSPOSE(row0, row1, row2, row3, column0, column1, column2, column3) \
  TRANSPOSE_LANES(row3, row2, row1, row0, column3, column2, column1, column0)
#endif

/* 1 in the lanes that are not negative, for a register with BIAS */
#define NOT_NEGATIVE(biased) (((biased) >> (LANE_BITS - 1)) & constant->one)
/* That many ones from the lower end in each lane that has a 1 */
#define FILL_LANES(flags, count) (((flags) << (count)) - (flags))

/* Limit samples, SAMPLE_SCALE_BITS too large, to 0..SAMPLE_END - 1: first negative ones to 0, then others by setting
   all bits. What that sets above SAMPLE_END is masked out later. */
#define LIMIT_SAMPLES(samples) \
  { lanes limited = (samples) + constant->bias, flags = NOT_NEGATIVE(limited); \
    limited = (limited ^ constant->bias) & FILL_LANES(flags, LANE_BITS); \
    flags = NOT_NEGATIVE(limited + OWN(SAMPLE_END_TO_BIAS)); \
    samples = limited | FILL_LANES(flags, LANE_BITS); }

/* Both passes. USE_RESULTS gets out0..out7, the columns: four rows in each, SAMPLE_SCALE_BITS too large. */
#define INVERSE_DCT_VARIABLES \
  const psimd_k *constant = &constants->library; \
  const lanes *coefs = block->four; \
  int half; \
  lanes in0, in1, in2, in3, in4, in5, in6, in7, out0, out1, out2, out3, out4, out5, out6, out7; \
  lanes work[DCTSIZE2 / 4], *columns = work;	/* eight columns of the upper four rows, then of the lower four */
#define COEF_ROW(row) (coefs[(row) * 2] ^ constant->bias)
#define INVERSE_DCT(USE_RESULTS) \
  for (;;) {			/* four columns, and the other four if they have coefficients */ \
    in0 = COEF_ROW(0); in1 = COEF_ROW(1); \
    if (!(places & ROWS_2_TO_7)) INVERSE_DCT_2(in0) \
    else { \
      in2 = COEF_ROW(2); in3 = COEF_ROW(3); \
      if (!(places & ROWS_4_TO_7)) INVERSE_DCT_4(in0) \
      else { \
	in4 = COEF_ROW(4); in5 = COEF_ROW(5); in6 = COEF_ROW(6); in7 = COEF_ROW(7); \
	INVERSE_DCT_8(in0 + in4 - constant->bias, in0 - in4 + constant->bias) \
      } \
    } \
    TRANSPOSE(out0, out1, out2, out3, columns[0], columns[1], columns[2], columns[3]) \
    TRANSPOSE(out4, out5, out6, out7, columns[8], columns[9], columns[10], columns[11]) \
    if (!(places & COLUMNS_4_TO_7) || columns != work) break; \
    columns += 4; coefs++; \
  } \
  for (columns = work, half = 0; half < 2; half++, columns += 8) {	/* four rows, and the other four */ \
    in0 = columns[0]; in1 = columns[1]; \
    if (!(places & COLUMNS_2_TO_7)) INVERSE_DCT_2(in0 + OWN(GREY_LESS_1_BIAS)) \
    else { \
      in2 = columns[2]; in3 = columns[3]; \
      if (!(places & COLUMNS_4_TO_7)) INVERSE_DCT_4(in0 + OWN(GREY_LESS_1_BIAS)) \
      else { \
	in4 = columns[4]; in5 = columns[5]; in6 = columns[6]; in7 = columns[7]; \
	INVERSE_DCT_8(in0 + in4 + OWN(GREY_LESS_2_BIAS), in0 - in4 + OWN(GREY_LESS_0_BIAS)) \
      } \
    } \
    if ((out0 | out1 | out2 | out3 | out4 | out5 | out6 | out7) & OWN(OUTSIDE_SAMPLE)) { \
      LIMIT_SAMPLES(out0) LIMIT_SAMPLES(out1) LIMIT_SAMPLES(out2) LIMIT_SAMPLES(out3) \
      LIMIT_SAMPLES(out4) LIMIT_SAMPLES(out5) LIMIT_SAMPLES(out6) LIMIT_SAMPLES(out7) \
    } \
    USE_RESULTS \
  }

/* The sample of a block that has only its first coefficient */
LOCAL(unsigned int)
flat_sample (const coef_block *block)
{
  int sample = (block->one[0] >> SAMPLE_SCALE_BITS) + CENTERJSAMPLE;
  return sample < 0 ? 0 : sample > MAXJSAMPLE ? MAXJSAMPLE : sample;
}

/* ---- Colours ---- */

#define COLOUR_SCALE_BITS 16			/* the factors of jdmerge.c, as 65536ths */
#define COLOUR_FACTOR(x) ((int) ((x) * (1 << COLOUR_SCALE_BITS) + 0.5))
#define COLOUR_HALF (1 << (COLOUR_SCALE_BITS - 1))	/* to round to the nearest */

/* Upper half: what is added to blue or red, + OFFSET_BIAS, twice in 16 bits. Lower half: a share of what is added to
   green, * 65536; both shares together have OFFSET_BIAS added. */
#define ENTRY_SIZE_BITS 3			/* an entry has 8 bytes */
static psimd_t blue_table[MAXJSAMPLE + 1], red_table[MAXJSAMPLE + 1];
static int have_colour_tables = 0;

LOCAL(void)
make_colour_tables (void)
{
  int sample;
  for (sample = 0; sample <= MAXJSAMPLE; sample++) {
    int x = sample - CENTERJSAMPLE;
    int half_bias = OFFSET_BIAS / 2 << COLOUR_SCALE_BITS;
    psimd_t blue = (psimd_t) (((COLOUR_FACTOR(1.77200) * x + COLOUR_HALF) >> COLOUR_SCALE_BITS) + OFFSET_BIAS);
    psimd_t red = (psimd_t) (((COLOUR_FACTOR(1.40200) * x + COLOUR_HALF) >> COLOUR_SCALE_BITS) + OFFSET_BIAS);
    blue_table[sample] = (blue << LANE_BITS | blue) << HALF_BITS |
      (unsigned int) (-COLOUR_FACTOR(0.34414) * x + COLOUR_HALF + half_bias);
    red_table[sample] = (red << LANE_BITS | red) << HALF_BITS |
      (unsigned int) (-COLOUR_FACTOR(0.71414) * x + half_bias);
  }
  have_colour_tables = 1;
}

/* The table's entry for the sample in a lane. The sample is SAMPLE_SCALE_BITS too large; what is left of that after the
   shift makes it the distance in bytes. */
#define COLOUR_ENTRY(table, samples, lane) \
  (*(const psimd_t *) ((const char *) (table) + \
    (((samples) >> ((lane) * LANE_BITS + SAMPLE_SCALE_BITS - ENTRY_SIZE_BITS)) & (MAXJSAMPLE << ENTRY_SIZE_BITS))))

/* The samples in a lane and in the one above it give the offsets for four rows of pixels. */
#define SET_OFFSETS(offsets, blue_samples, red_samples, lane) \
  { psimd_t blue_above = COLOUR_ENTRY(blue_table, blue_samples, lane + 1), \
      blue_here = COLOUR_ENTRY(blue_table, blue_samples, lane), \
      red_above = COLOUR_ENTRY(red_table, red_samples, lane + 1), \
      red_here = COLOUR_ENTRY(red_table, red_samples, lane), green_shares; \
    (offsets).blue = (blue_above & OWN(UPPER_HALF)) + (blue_here >> HALF_BITS) - OWN(OFFSET_BIASES); \
    (offsets).red = (red_above & OWN(UPPER_HALF)) + (red_here >> HALF_BITS) - OWN(OFFSET_BIASES); \
    green_shares = JOIN_LOWER(blue_above + red_above, blue_here + red_here); \
    green_shares = (green_shares >> COLOUR_SCALE_BITS) & constant->even; \
    (offsets).green = green_shares + (green_shares << LANE_BITS) - OWN(OFFSET_BIASES); }

/* Limit a colour to 0..255: first negative ones to 0, then others by setting the lower byte. The mask cuts off the
   rest. Bit 8 tells that a number is too large: none reaches 512. */
#define LIMIT_COLOUR(colour) \
  { lanes limited = (colour) + constant->bias, flags = NOT_NEGATIVE(limited); \
    limited = (limited ^ constant->bias) & FILL_LANES(flags, LANE_BITS); \
    flags = (limited >> 8) & constant->one; \
    colour = (limited | FILL_LANES(flags, 8)) & constant->low; }

/* red, green and blue of four pixels, from their brightness and *offsets */
#define SET_COLOURS(brightness) \
  red = (brightness) + offsets->red; green = (brightness) + offsets->green; blue = (brightness) + offsets->blue; \
  if ((red | green | blue) & constant->high) { LIMIT_COLOUR(red) LIMIT_COLOUR(green) LIMIT_COLOUR(blue) }

/* The columns of a colour block: samples[0..7] for the first four rows, samples[8..15] for the others */
LOCAL(void)
read_colour (const coef_block *block, int places, lanes *samples)
{
  INVERSE_DCT_VARIABLES

  if (places == 0) {
    int i;
    out0 = PSIMD_ALL4(flat_sample(block) << SAMPLE_SCALE_BITS);
    for (i = 0; i < DCTSIZE2 / 4; i++)
      samples[i] = out0;
    return;
  }
#define KEEP_SAMPLES \
  samples[0] = out0; samples[1] = out1; samples[2] = out2; samples[3] = out3; \
  samples[4] = out4; samples[5] = out5; samples[6] = out6; samples[7] = out7; samples += 8;
  INVERSE_DCT(KEEP_SAMPLES)
}

/* A group has one colour for 2x2 pixels: offsets[four rows][two columns]. In the memory they follow each other. */
#define OFFSET_ROWS (GROUP_SIZE / 4)
#define OFFSET_COLUMNS (GROUP_SIZE / 2)

/* The lines of the picture where the pixels of lanes 3 to 0 go */
#define SET_LINES \
  line3 = (pixel *) (out + LANE3_ROW * bytes_per_line); line2 = (pixel *) ((char *) line3 + ONE_LANE_DOWN); \
  line1 = (pixel *) ((char *) line2 + ONE_LANE_DOWN); line0 = (pixel *) ((char *) line1 + ONE_LANE_DOWN);

/* The pixels of lanes 3 and 1, and those of lanes 2 and 0: 32 bits each, from red | green << 8 and blue in 16 bits */
#define PIXELS_3_1(red_green, blue) ((((red_green) >> LANE_BITS) & constant->even) | ((blue) & constant->odd))
#define PIXELS_2_0(red_green, blue) (((red_green) & constant->even) | (((blue) << LANE_BITS) & constant->odd))

/* Draw 8x8 pixels that all have the same brightness. For offsets and offset_step see draw_block(). */
LOCAL(void)
draw_flat_block (unsigned int sample, char *out, long bytes_per_line, const colour_offsets *offsets, int offset_step)
{
  const psimd_k *constant = &constants->library;
  lanes brightness = PSIMD_ALL4(sample), red, green, blue, pixels;
  pixel *line3, *line2, *line1, *line0, colour;
  int x, y;

  if (offset_step == 0) {	/* one colour */
    SET_COLOURS(brightness)
    colour = (pixel) ((red & 255) | (green & 255) << 8 | (blue & 255) << 16);
    for (y = 0; y < DCTSIZE; y++, out += bytes_per_line) {
      pixel *line = (pixel *) out;
      line[0] = colour; line[1] = colour; line[2] = colour; line[3] = colour;
      line[4] = colour; line[5] = colour; line[6] = colour; line[7] = colour;
    }
    return;
  }
  for (y = 0; y < DCTSIZE; y += 4, offsets += OFFSET_COLUMNS - DCTSIZE / 2, out += 4 * bytes_per_line) {
    SET_LINES
    for (x = 0; x < DCTSIZE; x += 2, offsets++) {
      SET_COLOURS(brightness)
      pixels = PIXELS_2_0(red | green << 8, blue);	/* lane 3 has the same colour as lane 2, and lane 1 as 0 */
      colour = (pixel) (pixels >> HALF_BITS);
      line3[x] = colour; line3[x+1] = colour; line2[x] = colour; line2[x+1] = colour;
      colour = (pixel) pixels;
      line1[x] = colour; line1[x+1] = colour; line0[x] = colour; line0[x+1] = colour;
    }
  }
}

/* Draw 8x8 pixels. offsets goes on by offset_step for each two columns, and by OFFSET_COLUMNS steps for four rows.
   offset_step is 1, or 0 if the whole group has one colour. */
LOCAL(void)
draw_block (const coef_block *block, int places, char *out, long bytes_per_line,
	    const colour_offsets *offsets, int offset_step)
{
  INVERSE_DCT_VARIABLES
  lanes brightness, red, green, blue;
  pixel *line3, *line2, *line1, *line0;

  if (places == 0) {
    draw_flat_block(flat_sample(block), out, bytes_per_line, offsets, offset_step);
    return;
  }

/* Four pixels, one below the other */
#define DRAW_COLUMN(samples, x) \
  { lanes red_green, pixels_3_1, pixels_2_0; \
    brightness = ((samples) >> SAMPLE_SCALE_BITS) & constant->low; \
    SET_COLOURS(brightness) \
    red_green = red | green << 8; \
    pixels_3_1 = PIXELS_3_1(red_green, blue); pixels_2_0 = PIXELS_2_0(red_green, blue); \
    line3[x] = (pixel) (pixels_3_1 >> HALF_BITS); line1[x] = (pixel) pixels_3_1; \
    line2[x] = (pixel) (pixels_2_0 >> HALF_BITS); line0[x] = (pixel) pixels_2_0; }
#define DRAW_FOUR_ROWS \
  { const colour_offsets *first_offsets = offsets; \
    SET_LINES \
    DRAW_COLUMN(out0, 0) DRAW_COLUMN(out1, 1) offsets += offset_step; \
    DRAW_COLUMN(out2, 2) DRAW_COLUMN(out3, 3) offsets += offset_step; \
    DRAW_COLUMN(out4, 4) DRAW_COLUMN(out5, 5) offsets += offset_step; \
    DRAW_COLUMN(out6, 6) DRAW_COLUMN(out7, 7) offsets = first_offsets + OFFSET_COLUMNS * offset_step; \
    out += 4 * bytes_per_line; }
  INVERSE_DCT(DRAW_FOUR_ROWS)
}

LOCAL(void)
draw_group (const group_reader *reader, char *out, long bytes_per_line)
{
  const psimd_k *constant = &constants->library;
  colour_offsets offsets[OFFSET_ROWS][OFFSET_COLUMNS];
  const colour_offsets *left = offsets[0], *right, *lower_left, *lower_right;	/* for the four blocks */
  const long block_width = DCTSIZE * SIZEOF(pixel);
  int offset_step = 0;

  if ((reader->places[BLUE_BLOCK] | reader->places[RED_BLOCK]) == 0) {
    lanes in_two_lanes = ((psimd_t) 1 << LANE_BITS) + 1;
    lanes blue_samples = (lanes) (flat_sample(&reader->block[BLUE_BLOCK]) << SAMPLE_SCALE_BITS) * in_two_lanes;
    lanes red_samples = (lanes) (flat_sample(&reader->block[RED_BLOCK]) << SAMPLE_SCALE_BITS) * in_two_lanes;
    SET_OFFSETS(offsets[0][0], blue_samples, red_samples, 0)
  } else {
    lanes blue_samples[DCTSIZE2 / 4], red_samples[DCTSIZE2 / 4];
    int i;
    read_colour(&reader->block[BLUE_BLOCK], reader->places[BLUE_BLOCK], blue_samples);
    read_colour(&reader->block[RED_BLOCK], reader->places[RED_BLOCK], red_samples);
    for (i = 0; i < DCTSIZE2 / 4; i++) {	/* four samples, one below the other, are for eight rows */
      colour_offsets *upper = &offsets[i / DCTSIZE * 2][i % DCTSIZE], *lower = upper + OFFSET_COLUMNS;
      SET_OFFSETS(*(LANE3_ROW == 0 ? upper : lower), blue_samples[i], red_samples[i], 2)
      SET_OFFSETS(*(LANE3_ROW == 0 ? lower : upper), blue_samples[i], red_samples[i], 0)
    }
    offset_step = 1;
  }
  right = left + offset_step * (DCTSIZE / 2);
  lower_left = left + offset_step * (DCTSIZE / 4 * OFFSET_COLUMNS);
  lower_right = lower_left + offset_step * (DCTSIZE / 2);
  draw_block(&reader->block[0], reader->places[0], out, bytes_per_line, left, offset_step);
  draw_block(&reader->block[1], reader->places[1], out + block_width, bytes_per_line, right, offset_step);
  out += DCTSIZE * bytes_per_line;
  draw_block(&reader->block[2], reader->places[2], out, bytes_per_line, lower_left, offset_step);
  draw_block(&reader->block[3], reader->places[3], out + block_width, bytes_per_line, lower_right, offset_step);
}

/* ---- The whole picture ---- */

/* The usual kind, with one colour for 2x2 pixels, and all three components together */
LOCAL(boolean)
can_read (j_decompress_ptr cinfo)
{
  int i;

  if (cinfo->num_components != COMPONENTS || cinfo->comps_in_scan != COMPONENTS ||
      cinfo->jpeg_color_space != JCS_YCbCr || cinfo->data_precision != BITS_IN_JSAMPLE ||
      cinfo->progressive_mode || cinfo->arith_code ||
      cinfo->Ss != 0 || cinfo->Se != DCTSIZE2-1 || cinfo->Ah != 0 || cinfo->Al != 0)
    return FALSE;
  for (i = 0; i < COMPONENTS; i++) {
    jpeg_component_info *component = cinfo->cur_comp_info[i];
    int samples = i == 0 ? 2 : 1;		/* for 2x2 pixels, in each direction */
    if (component != &cinfo->comp_info[i] ||
	component->h_samp_factor != samples || component->v_samp_factor != samples ||
	component->quant_tbl_no < 0 || component->quant_tbl_no >= NUM_QUANT_TBLS ||
	cinfo->quant_tbl_ptrs[component->quant_tbl_no] == NULL)
      return FALSE;
  }
  return TRUE;
}

/* Zero again what read_blocks() wrote: the rows, as `places` tells */
LOCAL(void)
clear_blocks (group_reader *reader)
{
  int i;

  for (i = 0; i < GROUP_BLOCKS; i++) {
    lanes *four = reader->block[i].four;	/* two for each row */
    int places = reader->places[i];
    four[0] = 0; four[1] = 0;
    if (places & ROWS_1_TO_7) {
      four[2] = 0; four[3] = 0;
      if (places & ROWS_2_TO_7) {
	four[4] = 0; four[5] = 0; four[6] = 0; four[7] = 0;
	if (places & ROWS_4_TO_7) {
	  four[8] = 0; four[9] = 0; four[10] = 0; four[11] = 0;
	  four[12] = 0; four[13] = 0; four[14] = 0; four[15] = 0;
	}
      }
    }
  }
}

GLOBAL(boolean)
jpeg_read_picture (j_decompress_ptr cinfo, char *out, long bytes_per_line)
{
#define DCT_FACTOR_BITS 14
#define SCALE_SHIFT (DCT_FACTOR_BITS - COEF_SCALE_BITS)
  static const short dct_factors[DCTSIZE2] = {	/* cos(k * PI / 16) * sqrt(2) for row and column, * 2^14 */
    16384, 22725, 21407, 19266, 16384, 12873,  8867,  4520,
    22725, 31521, 29692, 26722, 22725, 17855, 12299,  6270,
    21407, 29692, 27969, 25172, 21407, 16819, 11585,  5906,
    19266, 26722, 25172, 22654, 19266, 15137, 10426,  5315,
    16384, 22725, 21407, 19266, 16384, 12873,  8867,  4520,
    12873, 17855, 16819, 15137, 12873, 10114,  6967,  3552,
     8867, 12299, 11585, 10426,  8867,  6967,  4799,  2446,
     4520,  6270,  5906,  5315,  4520,  3552,  2446,  1247
  };
  int width = cinfo->image_width, height = cinfo->image_height, x, y, i, row;
  group_reader *reader;

  if (!can_read(cinfo))
    return FALSE;
  if (!have_colour_tables)
    make_colour_tables();

  reader = (group_reader *) (*cinfo->mem->alloc_small) ((j_common_ptr) cinfo, JPOOL_IMAGE, SIZEOF(group_reader));
  MEMZERO(reader, SIZEOF(group_reader));
  cinfo->entropy = &reader->pub;
  reader->restarts_to_go = cinfo->restart_interval;
  for (i = 0; i < COMPONENTS; i++) {
    jpeg_component_info *component = cinfo->cur_comp_info[i];
    JQUANT_TBL *quantizers = cinfo->quant_tbl_ptrs[component->quant_tbl_no];
    int place;
    reader->dc_table[i] = get_table(cinfo, TRUE, component->dc_tbl_no);
    reader->ac_table[i] = get_table(cinfo, FALSE, component->ac_tbl_no);
    for (place = 0; place < DCTSIZE2; place++)
      reader->scale[i][place] = (short)
	(((INT32) quantizers->quantval[place] * dct_factors[place] + (1 << (SCALE_SHIFT - 1))) >> SCALE_SHIFT);
  }

  for (y = 0; y < height; y += GROUP_SIZE, out += GROUP_SIZE * bytes_per_line)
    for (x = 0; x < width; x += GROUP_SIZE) {
      char *group_out = out + x * SIZEOF(pixel);
      read_blocks(cinfo, reader);
      if (x + GROUP_SIZE <= width && y + GROUP_SIZE <= height)
	draw_group(reader, group_out, bytes_per_line);
      else {			/* the picture has only a part of it */
	pixel group[GROUP_SIZE][GROUP_SIZE];
	int part_width = width - x < GROUP_SIZE ? width - x : GROUP_SIZE;
	int part_height = height - y < GROUP_SIZE ? height - y : GROUP_SIZE;
	draw_group(reader, (char *) group, (long) SIZEOF(group[0]));
	for (row = 0; row < part_height; row++)
	  MEMCOPY(group_out + row * bytes_per_line, group[row], part_width * SIZEOF(pixel));
      }
      clear_blocks(reader);
    }
  return TRUE;
}

#endif
