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

/*
 * The USB switch (SM5502 MUIC, I2C 0x25 on a bit-banged bus: SCL GPC1(1), SDA GPC1(2), as the
 * downstream board-kmini-muic.c): S-Boot leaves it in manual mode with D+/D- on the UART
 * (CONTROL 0x1b, MANUAL_SW1 0x6d), so the USB controller isn't on the cable. Switch D+/D- to USB
 * (MANUAL_SW1 0x25, as S-Boot does for download mode) until there are pinctrl, i2c-gpio and
 * extcon-sm5502. GPC1 at 0x11400080: CON (4 bits a pin: 0 input, 1 output), DAT; open drain by
 * direction (the lines have pull-ups).
 */
#include <linux/delay.h>
#include <linux/printk.h>

#define GPC1_BASE	0x11400080
#define MUIC_SCL	1
#define MUIC_SDA	2
#define MUIC_ADDR	0x25

static void __iomem *gpc1;

static void muic_line(int pin, int high)
{
	u32 con = readl(gpc1);

	if (high) {				/* release: input, the pull-up raises it */
		writel(con & ~(0xf << (pin * 4)), gpc1);
	} else {				/* drive low: output 0 */
		writel(readl(gpc1 + 4) & ~BIT(pin), gpc1 + 4);
		writel((con & ~(0xf << (pin * 4))) | (1 << (pin * 4)), gpc1);
	}
	udelay(5);
}

static int muic_sda(void)
{
	return !!(readl(gpc1 + 4) & BIT(MUIC_SDA));
}

static void muic_start(void)
{
	muic_line(MUIC_SDA, 1); muic_line(MUIC_SCL, 1);
	muic_line(MUIC_SDA, 0); muic_line(MUIC_SCL, 0);
}

static void muic_stop(void)
{
	muic_line(MUIC_SDA, 0); muic_line(MUIC_SCL, 1); muic_line(MUIC_SDA, 1);
}

/* a byte out; returns 0 on ACK */
static int muic_tx(u8 b)
{
	int i, nack;

	for (i = 7; i >= 0; i--) {
		muic_line(MUIC_SDA, (b >> i) & 1);
		muic_line(MUIC_SCL, 1);
		muic_line(MUIC_SCL, 0);
	}
	muic_line(MUIC_SDA, 1);
	muic_line(MUIC_SCL, 1);
	nack = muic_sda();
	muic_line(MUIC_SCL, 0);
	return nack;
}

static u8 muic_rx(void)
{
	u8 b = 0;
	int i;

	muic_line(MUIC_SDA, 1);
	for (i = 0; i < 8; i++) {
		muic_line(MUIC_SCL, 1);
		b = (b << 1) | muic_sda();
		muic_line(MUIC_SCL, 0);
	}
	muic_line(MUIC_SDA, 1);		/* NACK: the only byte */
	muic_line(MUIC_SCL, 1);
	muic_line(MUIC_SCL, 0);
	return b;
}

static int muic_read(u8 reg)
{
	int v;

	muic_start();
	if (muic_tx(MUIC_ADDR << 1) || muic_tx(reg)) {
		muic_stop();
		return -EIO;
	}
	muic_start();
	if (muic_tx((MUIC_ADDR << 1) | 1)) {
		muic_stop();
		return -EIO;
	}
	v = muic_rx();
	muic_stop();
	return v;
}

static int muic_write(u8 reg, u8 val)
{
	int ret;

	muic_start();
	ret = muic_tx(MUIC_ADDR << 1) || muic_tx(reg) || muic_tx(val);
	muic_stop();
	return ret ? -EIO : 0;
}

static int __init kminilte_muic_usb(void)
{
	int ret;

	gpc1 = ioremap(GPC1_BASE, 0x20);
	if (!gpc1)
		return -ENOMEM;
	pr_info("kminilte: MUIC before: CONTROL %#x MANUAL_SW1 %#x DEVICE_TYPE1 %#x\n",
		muic_read(0x02), muic_read(0x13), muic_read(0x0a));
	ret = muic_write(0x13, 0x25);
	pr_info("kminilte: MUIC MANUAL_SW1 <- 0x25 (D+/D- to USB): %d; now CONTROL %#x MANUAL_SW1 %#x\n",
		ret, muic_read(0x02), muic_read(0x13));
	return 0;
}
arch_initcall(kminilte_muic_usb);
