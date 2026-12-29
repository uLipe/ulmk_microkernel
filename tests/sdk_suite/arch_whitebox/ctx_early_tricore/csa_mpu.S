/* SPDX-License-Identifier: MIT */
/*
 * mem_many_areas: MPR at 0x70004000 when the CSA translation was cold.
 * Use a fresh machine so startup never warms the page by linking the pool.
 * A single zero-filled frame suffices: RET frees it before the MPR trap.
 */
	.text
	.global _start
_start:
	disable
	movh	%d0, 7
	addi	%d0, %d0, 0x100
	mtcr	0xfe38, %d0		/* FCX -> 0x70004000 */
	isync
	movh	%d0, hi:traps
	addi	%d0, %d0, lo:traps
	mtcr	0xfe24, %d0		/* BTV */
	isync

	/* Both sets execute flash; only the trap handler can write the finisher. */
	movh	%d0, 0x8000
	mtcr	0xd000, %d0
	isync
	movh	%d0, 0x8001
	mtcr	0xd004, %d0
	isync
	movh	%d0, 0xbf00
	mtcr	0xc000, %d0
	isync
	movh	%d0, 0xbf01
	mtcr	0xc004, %d0
	isync
	mov	%d0, 1
	mtcr	0xe000, %d0
	isync
	mtcr	0xe004, %d0
	isync
	mtcr	0xe020, %d0
	isync
	mov	%d0, 2
	mtcr	0xfe14, %d0		/* SYSCON.PROTEN */
	isync
	mov	%d4, 1
	mov	%d0, 0x1080		/* PRS 1, User-0, CDE */
	mtcr	0xfe04, %d0
	isync
	call	leaf

	/* A CSA translation must not authorize an ordinary load on the same page. */
	movh.a	%a2, 0x7000
	lea	%a2, [%a2] 0x4000
	mov	%d4, 0
	ld.w	%d0, [%a2]
	j	.
leaf:
	ret

	.align	8
traps:
	j	.
	.align	5
	/* Class 1, TIN 2 is expected only after the implicit save and restore. */
	jeq	%d15, 2, finish
	mov	%d4, 1
finish:
	movh.a	%a2, 0xbf00
	st.w	[%a2] 0x28, %d4
	j	.
