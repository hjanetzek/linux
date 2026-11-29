// SPDX-License-Identifier: GPL-2.0
/*
 * misc.c
 * 
 * This is a collection of several routines from gzip-1.0.3 
 * adapted for Linux.
 *
 * malloc by Hannu Savolainen 1993 and Matthias Urlichs 1994
 *
 * Modified for ARM Linux by Russell King
 *
 * Nicolas Pitre <nico@visuaide.com>  1999/04/14 :
 *  For this code to run directly from Flash, all constant variables must
 *  be marked with 'const' and all other variables initialized at run-time 
 *  only.  This way all non constant variables will end up in the bss segment,
 *  which should point to addresses in RAM and cleared to 0 on start.
 *  This allows for a much quicker boot time.
 */

unsigned int __machine_arch_type;

#include <linux/compiler.h>	/* for inline */
#include <linux/types.h>
#include <linux/linkage.h>
#include "misc.h"
#ifdef CONFIG_ARCH_EP93XX
#include "misc-ep93xx.h"
#endif

static void putstr(const char *ptr);

#include CONFIG_UNCOMPRESS_INCLUDE

#ifdef CONFIG_DEBUG_ICEDCC

#if defined(CONFIG_CPU_V6) || defined(CONFIG_CPU_V6K) || defined(CONFIG_CPU_V7)

static void icedcc_putc(int ch)
{
	int status, i = 0x4000000;

	do {
		if (--i < 0)
			return;

		asm volatile ("mrc p14, 0, %0, c0, c1, 0" : "=r" (status));
	} while (status & (1 << 29));

	asm("mcr p14, 0, %0, c0, c5, 0" : : "r" (ch));
}


#elif defined(CONFIG_CPU_XSCALE)

static void icedcc_putc(int ch)
{
	int status, i = 0x4000000;

	do {
		if (--i < 0)
			return;

		asm volatile ("mrc p14, 0, %0, c14, c0, 0" : "=r" (status));
	} while (status & (1 << 28));

	asm("mcr p14, 0, %0, c8, c0, 0" : : "r" (ch));
}

#else

static void icedcc_putc(int ch)
{
	int status, i = 0x4000000;

	do {
		if (--i < 0)
			return;

		asm volatile ("mrc p14, 0, %0, c0, c0, 0" : "=r" (status));
	} while (status & 2);

	asm("mcr p14, 0, %0, c1, c0, 0" : : "r" (ch));
}

#endif

#define putc(ch)	icedcc_putc(ch)
#endif

static void putstr(const char *ptr)
{
	char c;

	while ((c = *ptr++) != '\0') {
		if (c == '\n')
			putc('\r');
		putc(c);
	}

	flush();
}

/*
 * gzip declarations
 */
unsigned char *output_data;

unsigned long free_mem_ptr;
unsigned long free_mem_end_ptr;

#ifndef arch_error
#define arch_error(x)
#endif

#ifdef CONFIG_DEBUG_KMINILTE_BRINGUP
/*
 * Galaxy S5 mini bring-up (no UART): arm the SoC watchdog, so that a hang ends in a reset after
 * ~21 s instead of needing the battery pulled, and paint phase stripes into the bootloader's splash
 * framebuffer (0x9ec00000, 720x1280, 32 bpp; outside the RAM the decompressor maps cached, so the
 * writes reach the display). Stripe n: rows 40n..40n+39.
 */
#define KMINILTE_FB		((volatile unsigned int *)0x9ec00000)
#define KMINILTE_FB_W		720
#define KMINILTE_STRIPE_H	40

static void kminilte_stripe(int n, unsigned int argb)
{
	volatile unsigned int *p = KMINILTE_FB + n * KMINILTE_STRIPE_H * KMINILTE_FB_W;
	int i;

	for (i = 0; i < KMINILTE_STRIPE_H * KMINILTE_FB_W; i++)
		p[i] = argb;
}

static void kminilte_wdt_arm(void)
{
	volatile unsigned int *gate = (volatile unsigned int *)0x10038960;	/* CLKGATE_IP_PERIR */
	volatile unsigned int *wdt = (volatile unsigned int *)0x10060000;	/* WTCON, WTDAT, WTCNT */

	*gate |= 1 << 14;		/* the watchdog's clock (aclk_100, 100 MHz) */
	/* the USB OTG controller's and PHY's gate (CLKGATE_IP_FSYS bit 13), for dwc2 with a fixed clock */
	*(volatile unsigned int *)0x1003c940 |= 1 << 13;
	wdt[0] = 0;
	wdt[1] = 0xffff;
	wdt[2] = 0xffff;
	/* prescaler 256, divider 128: 3052 Hz, 65535 counts ~21 s; enable, reset */
	wdt[0] = (0xff << 8) | (3 << 3) | (1 << 5) | (1 << 0);
}
#endif

void error(char *x)
{
#ifdef CONFIG_DEBUG_KMINILTE_BRINGUP
	kminilte_stripe(7, 0xffff00ff);	/* magenta: decompressor error */
#endif
	arch_error(x);

	putstr("\n\n");
	putstr(x);
	putstr("\n\n -- System halted");

	while(1);	/* Halt */
}

asmlinkage void __div0(void)
{
	error("Attempting division by 0!");
}

void
decompress_kernel(unsigned long output_start, unsigned long free_mem_ptr_p,
		unsigned long free_mem_ptr_end_p,
		int arch_id)
{
	int ret;

	output_data		= (unsigned char *)output_start;
	free_mem_ptr		= free_mem_ptr_p;
	free_mem_end_ptr	= free_mem_ptr_end_p;
	__machine_arch_type	= arch_id;

#ifdef CONFIG_DEBUG_KMINILTE_BRINGUP
	kminilte_wdt_arm();
	kminilte_stripe(1, 0xffff0000);	/* red: decompressor start, watchdog armed */
#endif

#ifdef CONFIG_ARCH_EP93XX
	ep93xx_decomp_setup();
#endif
	arch_decomp_setup();

	putstr("Uncompressing Linux...");
	ret = do_decompress(input_data, input_data_end - input_data,
			    output_data, error);
	if (ret)
		error("decompressor returned an error");
	else
		putstr(" done, booting the kernel.\n");
#ifdef CONFIG_DEBUG_KMINILTE_BRINGUP
	kminilte_stripe(2, 0xff00ff00);	/* green: decompressed, into the kernel */
#endif
}

void __fortify_panic(const u8 reason, size_t avail, size_t size)
{
	error("detected buffer overflow");
}
