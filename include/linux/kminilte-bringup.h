/* SPDX-License-Identifier: GPL-2.0 */
/* Galaxy S5 mini bring-up: phase stripes in the bootloader's splash framebuffer (no UART) */
#ifndef _LINUX_KMINILTE_BRINGUP_H
#define _LINUX_KMINILTE_BRINGUP_H

#include <linux/types.h>

#ifdef CONFIG_DEBUG_KMINILTE_BRINGUP
void kminilte_stripe(int n, u32 argb, bool early);
#else
static inline void kminilte_stripe(int n, u32 argb, bool early) { }
#endif

#endif
