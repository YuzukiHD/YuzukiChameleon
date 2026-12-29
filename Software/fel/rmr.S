/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * FEL runs in AArch32 EL3. Point the reset vector of CPU0 at BL31 and request
 * a warm reset into AArch64. Loaded to SRAM and started with "xfel exec".
 */
	.arm
	.global _start
_start:
	/* H616 die variant selects which block holds RVBAR (as SyterKit does) */
	ldr	r0, =0x03000024
	ldr	r0, [r0]
	and	r0, r0, #7
	cmp	r0, #2
	ldrne	r1, =0x09010040
	ldreq	r1, =0x08100040
	ldr	r2, =0x40000000		/* BL31 */
	str	r2, [r1]
	mov	r2, #0
	str	r2, [r1, #4]
	dsb
	isb
	mrc	p15, 0, r2, c12, c0, 2	/* RMR: AA64 | request reset */
	orr	r2, r2, #3
	mcr	p15, 0, r2, c12, c0, 2
	isb
1:	wfi
	b	1b
