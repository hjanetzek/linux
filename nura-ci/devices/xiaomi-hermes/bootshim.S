/*
 * Redmi Note 2 (hermes) boot shim: the MediaTek LK loads the (decompressed) kernel at 0x40080000,
 * an address for kernels with text_offset 0x80000 (3.10). Kernels since 5.8 have text_offset 0 and
 * must start at a 2 MiB aligned address. This shim sits in front of the Image (padded to 4 KiB):
 * it moves the device tree LK patched in place (after the Image) to 0x48000000, then the Image to
 * the next 2 MiB boundary above itself, and jumps there with x0 pointing to the moved device tree
 * and x1-x3 as LK left them. LK enters with the MMU and the D-cache off. Debug markers on LK's
 * framebuffer: a band at the top on entry (blue: the framebuffer is R G B A), a green one below
 * before the jump.
 * Built by hermes-bootshim.sh (the Image's size patched into image_size below).
 */
	.text
	.globl	_start
_start:
	/* debug marker: a red band at the top of LK's framebuffer (still scanned out) */
	ldr	x20, fb_base
	ldr	w21, red
	bl	band
	/*
	 * LK leaves the device tree where it found it, appended to the Image, and patches it there
	 * (x0): moving the Image would overwrite it. First the device tree to dtb_dest (totalsize:
	 * the big-endian word at offset 4), x0 pointing there.
	 */
	mov	x28, x0			/* LK's x0, shown as 32 blocks after the move */
	ldr	w24, [x0, #4]
	rev	w24, w24
	add	x24, x24, #7
	and	x24, x24, #~7
	ldr	x25, dtb_dest
	mov	x26, x0
	mov	x0, x25
3:	ldr	x27, [x26], #8
	str	x27, [x25], #8
	subs	x24, x24, #8
	b.hi	3b
	adr	x9, _start			/* where LK put us (0x40080000) */
	add	x10, x9, #0x1000		/* the Image, after this page */
	ldr	x11, image_size			/* its size, a multiple of 16 */
	and	x12, x9, #~0x1fffff
	add	x12, x12, #0x200000		/* the next 2 MiB boundary: the Image's new place */
	add	x13, x10, x11			/* copy backwards: the regions overlap (dest > src) */
	add	x14, x12, x11
1:	ldp	x15, x16, [x13, #-16]!
	stp	x15, x16, [x14, #-16]!
	cmp	x13, x10
	b.hi	1b
	/* debug marker: a green band below the red one: the Image moved, jumping now */
	ldr	x20, fb_base
	add	x20, x20, #(200 * 4352) & 0xfff
	add	x20, x20, #(200 * 4352) & ~0xfff
	ldr	w21, green
	ldr	x26, dtb_dest
	ldr	w27, [x26]
	ldr	w25, fdt_magic
	cmp	w27, w25
	b.eq	4f
	ldr	w21, magenta			/* no FDT magic at dtb_dest */
4:	bl	band
	bl	bits
	dsb	sy
	ic	iallu				/* the new code: no stale instruction cache lines */
	dsb	sy
	isb
	br	x12				/* the kernel, x0-x3 unchanged */

/* fill 200 lines of 4352 bytes from x20 with the 32-bit pixel w21 (uses x22, x23) */
band:
	mov	x22, #(200 * 4352 / 4) & 0xffff
	movk	x22, #(200 * 4352 / 4) >> 16, lsl #16
2:	str	w21, [x20], #4
	subs	x22, x22, #1
	b.ne	2b
	dsb	sy
	ret

/* LK's x0 (x28), bits 31..0 as blocks of 30x60 pixels, 33 apart, from line 420: white 1, grey 0 */
bits:
	mov	x24, x30
	ldr	x20, fb_base
	mov	x21, #0xe400			/* 420 * 4352 = 0x1be400 */
	movk	x21, #0x1b, lsl #16
	add	x20, x20, x21
	mov	x22, #31			/* bit number */
5:	lsr	x23, x28, x22
	tst	x23, #1
	ldr	w25, white
	b.ne	6f
	ldr	w25, grey
6:	mov	x26, x20			/* block's top left: x20 + (31 - bit) * 33 * 4 */
	mov	x27, #31
	sub	x27, x27, x22
	mov	x23, #132
	madd	x26, x27, x23, x26
	mov	x27, #60			/* lines */
7:	mov	x23, #30			/* pixels */
	mov	x21, x26
8:	str	w25, [x21], #4
	subs	x23, x23, #1
	b.ne	8b
	add	x26, x26, #0x100		/* the next line: + 4352 = 0x1100 */
	add	x26, x26, #0x1, lsl #12
	subs	x27, x27, #1
	b.ne	7b
	subs	x22, x22, #1
	b.pl	5b
	dsb	sy
	mov	x30, x24
	ret

	.balign	8
image_size:
	.quad	0
fb_base:
	.quad	0xbda00000			/* LK's framebuffer (chosen/atag,videolfb) */
dtb_dest:
	.quad	0x48000000			/* free: above the ramdisk (0x44000000), below LK's tags (0x4e000000) */
red:
	.word	0xffff0000			/* bytes B G R A: 00 00 ff ff */
green:
	.word	0xff00ff00
magenta:
	.word	0xffff00ff
white:
	.word	0xffffffff
grey:
	.word	0xff404040
fdt_magic:
	.word	0xedfe0dd0			/* d0 0d fe ed read little-endian */

	.balign	4096
