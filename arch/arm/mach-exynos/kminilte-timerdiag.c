// SPDX-License-Identifier: GPL-2.0
/* Galaxy S5 mini bring-up: why doesn't the MCT start? State as bit rows (stripes 8-21). */
#include <linux/clk.h>
#include <linux/err.h>
#include <linux/io.h>
#include <linux/kminilte-bringup.h>
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/libfdt.h>

extern u32 kminilte_timer_probe[4], kminilte_mct_stage, kminilte_unfl[8];
extern unsigned int __atags_pointer;

/* [0] last good offset, [1] error, [2..5] words at the error, [6] size_dt_struct, [7] off_dt_struct */
u32 kminilte_fdtwalk[2][8];

void __init kminilte_fdt_walk(int slot, const void *fdt)
{
	u32 *r = kminilte_fdtwalk[slot];
	int off = 0, depth = 0, last = 0, i;

	r[6] = fdt_size_dt_struct(fdt);
	r[7] = fdt_off_dt_struct(fdt);
	while (off >= 0) {
		last = off;
		off = fdt_next_node(fdt, off, &depth);
	}
	r[0] = last;
	r[1] = off;
	for (i = 0; i < 4; i++)
		r[2 + i] = be32_to_cpup((const __be32 *)(fdt + fdt_off_dt_struct(fdt) + ((last + 4 * i) & ~3)));
}


static u32 clkval(struct device_node *np, const char *name)
{
	struct clk *c = of_clk_get_by_name(np, name);

	return IS_ERR(c) ? (u32)PTR_ERR(c) : (u32)clk_get_rate(c);
}

void __init kminilte_timer_diag(void)
{
	int i;

	kminilte_word(8, kminilte_unfl[3]);	/* unflatten first pass */
	for (i = 0; i < 6; i++)
		kminilte_word(9 + i, kminilte_fdtwalk[0][i]);	/* at setup_arch start */
	for (i = 0; i < 6; i++)
		kminilte_word(15 + i, kminilte_fdtwalk[1][i]);	/* before unflatten */
	kminilte_word(21, kminilte_fdtwalk[0][6]);	/* size_dt_struct */
	kminilte_word(22, kminilte_fdtwalk[0][7]);	/* off_dt_struct */
	kminilte_word(23, 0x00005a5a);
}
