/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Milan Malich */
/* prefetch.c -- psimd_prefetch_helps(): does calling psimd_will_write() pay?

   psimd_will_write (p) is the instruction `pref` as a routine, in
   will_write.s.  Only an R10000 or a later processor of that family goes on
   working while the line of the cache comes.  An R5000 treats `pref` as a
   `nop`, so that a call would only cost its own time, and an R4000 or R4400
   does not know the instruction: the program would end there.  IRIX has the
   processor in its inventory; the numbers are C0_IMP_R10000, C0_IMP_R12000
   and C0_IMP_R14000 of <sys/sbd.h>, and an R16000 has the last one too.

   A program that uses nothing but the header, this file and will_write.s
   does not need pseudo_simd.c.  */
#include "pseudo_simd.h"

#ifdef __sgi
#include <invent.h>

int psimd_prefetch_helps(void)
{
  static int known = -1;
  inventory_t *i;

  if (known < 0) {
    int helps = 0;
    setinvent();
    while ((i = getinvent()) != NULL)
      if (i->inv_class == INV_PROCESSOR && i->inv_type == INV_CPUCHIP) {
        int kind = (int) ((i->inv_state >> 8) & 0xFF);
        helps = kind == 0x09 || kind == 0x0E || kind == 0x0F;
      }
    endinvent();
    known = helps;
  }
  return known;
}
#else                           /* a PC, for the tests: no routine in assembler, and nothing to gain */
int psimd_prefetch_helps(void) { return 0; }
void psimd_will_write(const void *p) { (void) p; }
#endif
