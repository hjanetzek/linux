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

/* stripe n as a row of 32 boxes, bit 31 left: white = 1, dark blue = 0, red ticks between bytes */
void kminilte_word(int n, u32 val)
{
	phys_addr_t pa = KMINILTE_FB + n * KMINILTE_STRIPE_BYTES;
	u32 *p = memremap(pa, KMINILTE_STRIPE_BYTES, MEMREMAP_WC);
	int x, y;

	if (!p)
		return;
	for (y = 0; y < 40; y++)
		for (x = 0; x < KMINILTE_FB_W; x++) {
			int b = (x - 8) / 22, in = (x - 8) % 22;
			u32 c = 0xff000000;

			if (y >= 4 && y < 36 && x >= 8 && b < 32 && in >= 2 && in < 20)
				c = (val & BIT(31 - b)) ? 0xffffffff : 0xff102050;
			else if (x >= 8 && b < 32 && b % 8 == 0 && in < 2 && b)
				c = 0xffff0000;
			WRITE_ONCE(p[y * KMINILTE_FB_W + x], c);
		}
	wmb();
	memunmap(p);
}

/*
 * "seclog": the kernel log into Samsung's sec_log ring, which S-Boot keeps across a warm reset and
 * appends its own log to; the downstream kernel (TWRP) shows it as /proc/last_kmsg. Layout (the
 * downstream drivers/staging/samsung/sec_log.c, bootloader argument sec_log=0x200000@0x86000000):
 * the magic "LOGM" at base - 8, the running write index at base - 4, a 2 MB ring at base.
 * Registered with CON_PRINTBUFFER, so it writes the whole log since boot; uncached (ioremap), so
 * every byte is in RAM before a reset. console=seclog on the command line.
 */
#include <linux/console.h>
#include <linux/init.h>
#include <linux/reboot.h>

#define SECLOG_BASE	0x86000000
#define SECLOG_SIZE	0x200000
#define SECLOG_MAGIC	0x4d474f4c	/* "LOGM" */

static u32 __iomem *seclog_ptr;
static u8 __iomem *seclog_buf;

static void seclog_write(struct console *con, const char *s, unsigned int n)
{
	u32 p = readl_relaxed(seclog_ptr);

	while (n--)
		writeb_relaxed(*s++, seclog_buf + (p++ & (SECLOG_SIZE - 1)));
	writel(p, seclog_ptr);
}

static struct console seclog_console = {
	.name	= "seclog",
	.write	= seclog_write,
	.flags	= CON_PRINTBUFFER,
	.index	= -1,
};

/*
 * An early restart handler: the PMU's SWRESET (0x10020400), as syscon-reboot does later, so that
 * panic= restarts (warm: the RAM keeps the sec_log) also before syscon-reboot has probed.
 */
static void __iomem *kminilte_swreset;

static int kminilte_restart(struct notifier_block *nb, unsigned long mode, void *cmd)
{
	writel(1, kminilte_swreset);
	return NOTIFY_DONE;
}

static struct notifier_block kminilte_restart_nb = {
	.notifier_call	= kminilte_restart,
	.priority	= 64,
};

static void __init kminilte_restart_init(void)
{
	kminilte_swreset = ioremap(0x10020400, 4);
	if (kminilte_swreset)
		register_restart_handler(&kminilte_restart_nb);
}

int __init kminilte_early_log(void)
{
	void __iomem *m = ioremap(SECLOG_BASE - PAGE_SIZE, SECLOG_SIZE + PAGE_SIZE);
	u32 __iomem *mag;

	if (!m)
		return -ENOMEM;
	mag = m + PAGE_SIZE - 8;
	seclog_ptr = m + PAGE_SIZE - 4;
	seclog_buf = m + PAGE_SIZE;
	if (readl(mag) != SECLOG_MAGIC) {
		writel(0, seclog_ptr);
		writel(SECLOG_MAGIC, mag);
	}
	register_console(&seclog_console);
	kminilte_restart_init();
	return 0;
}
/* called from start_kernel() right after mm_core_init(): a panic in time_init is logged and resets */
