/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Milan Malich */
/* will_write.s -- psimd_will_write(p): the instruction `pref` as a routine.

   For programs that are built for MIPS III, or by a compiler that has no way
   to give the instruction (MIPSpro has none below -mips4).  pseudo_simd.h
   says what it is good for and when to call it.

   The routine is two instructions: the return, and in its delay slot
   pref 7, 0($4), "the line of the cache at p will be written, keep it".
   The pref is written as a number, so that this file can be a part of a
   program for MIPS III: asked for MIPS III, the GNU assembler refuses the
   name.  (MIPSpro's assembler takes it and warns, as it warns about the
   number here.)

   An R10000 goes on with other work while the line comes from memory.  An
   R5000 does nothing at a pref.  An R4000, R4400 or R4600 does not know the
   instruction and stops the program there: call the routine only where
   psimd_prefetch_helps() says yes.  */

	.text
	.align	2
	.globl	psimd_will_write
	.ent	psimd_will_write
psimd_will_write:
	.set	noreorder
	jr	$31
	.word	0xcc870000		/* pref 7, 0($4) */
	.set	reorder
	.end	psimd_will_write
