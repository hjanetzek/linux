// SPDX-License-Identifier: GPL-2.0
/*
 * Galaxy S5 mini bring-up (no UART): paint stripe n (rows 40n..40n+39) of the bootloader's splash
 * framebuffer (0x9ec00000, 720x1280, 32 bpp) in a colour, so that the screen shows how far the boot
 * got. Early (before the memory map exists): early_ioremap, uncached; later: memremap, write-combined.
 * The decompressor paints stripes 1 and 2 (arch/arm/boot/compressed/misc.c).
 */
#include <linux/io.h>
#include <linux/kminilte-bringup.h>
#include <asm/early_ioremap.h>

#define KMINILTE_FB		0x9ec00000
#define KMINILTE_FB_W		720
#define KMINILTE_STRIPE_BYTES	(40 * KMINILTE_FB_W * 4)

void kminilte_stripe(int n, u32 argb, bool early)
{
	phys_addr_t pa = KMINILTE_FB + n * KMINILTE_STRIPE_BYTES;
	u32 *p;
	int i;

	if (early)
		p = (u32 __force *)early_ioremap(pa, KMINILTE_STRIPE_BYTES);
	else
		p = memremap(pa, KMINILTE_STRIPE_BYTES, MEMREMAP_WC);
	if (!p)
		return;
	for (i = 0; i < KMINILTE_STRIPE_BYTES / 4; i++)
		WRITE_ONCE(p[i], argb);
	wmb();
	if (early)
		early_iounmap((void __iomem __force *)p, KMINILTE_STRIPE_BYTES);
	else
		memunmap(p);
}
