/* SPDX-License-Identifier: GPL-2.0 */
/* Galaxy S5 mini bring-up: phase stripes in the bootloader's splash framebuffer (no UART) */
#ifndef _LINUX_KMINILTE_BRINGUP_H
#define _LINUX_KMINILTE_BRINGUP_H

#include <linux/types.h>

#ifdef CONFIG_DEBUG_KMINILTE_BRINGUP
void kminilte_stripe(int n, u32 argb, bool early);
void kminilte_word(int n, u32 val);
void kminilte_timer_diag(void);
int kminilte_early_log(void);
void kminilte_fdt_walk(int slot, const void *fdt);
#else
static inline void kminilte_stripe(int n, u32 argb, bool early) { }
static inline void kminilte_word(int n, u32 val) { }
static inline void kminilte_timer_diag(void) { }
static inline int kminilte_early_log(void) { return 0; }
static inline void kminilte_fdt_walk(int slot, const void *fdt) { }
#endif

#endif
