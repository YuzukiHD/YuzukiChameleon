/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Loaded at PRELOADED_BL33_BASE (0x4a000000). BL31 enters here in EL2; hand
 * over to the arm64 kernel with x0 = DTB as the boot protocol requires.
 */
	.global _start
_start:
	ldr	x0, =0x4a100000		/* DTB */
	mov	x1, xzr
	mov	x2, xzr
	mov	x3, xzr
	ldr	x4, =0x40200000		/* Image */
	br	x4
