// SPDX-License-Identifier: GPL-2.0-only
/*
 * MT6795: power up secondary CPUs through the SPM after PSCI CPU_ON
 *
 * MediaTek's ATF for this SoC (2015) implements PSCI CPU_ON but doesn't power the core's
 * MTCMOS domain: its downstream kernel does that afterwards ("mt-boot" = PSCI +
 * spm_mtcmos_ctrl_cpu(cpu, STA_POWER_ON), drivers/misc/mediatek/mach/mt6795/mt_spm_mtcmos.c).
 * The same sequence here, for the cores of cluster 0 (CPU1-3, MPIDR 0x1-0x3). Cluster 1 needs
 * its own vcore domain, PLL and voltage first, not done yet.
 */

#include <linux/delay.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/smp.h>
#include <asm/cpu_ops.h>
#include <asm/smp_plat.h>

#define SPM_POWERON_CONFIG_SET	0x000
#define SPM_PROJECT_CODE	0xb16
#define SPM_PWR_STATUS		0x60c
#define SPM_PWR_STATUS_2ND	0x610

#define PWR_RST_B		BIT(0)
#define PWR_ISO			BIT(1)
#define PWR_ON			BIT(2)
#define PWR_ON_2ND		BIT(3)
#define PWR_CLK_DIS		BIT(4)
#define SRAM_CKISO		BIT(5)
#define SRAM_ISOINT_B		BIT(6)
#define L1_PDN			BIT(0)
#define L1_PDN_ACK		BIT(8)

static void __iomem *spm;
static DEFINE_SPINLOCK(spm_cpu_lock);

/* cluster 0, core 1-3: PWR_CON, L1_PDN, the core's bit in PWR_STATUS */
static const struct { u32 pwr_con, l1_pdn, status; } ca7_cpu[4] = {
	[1] = { 0x218, 0x264, BIT(10) },
	[2] = { 0x21c, 0x26c, BIT(11) },
	[3] = { 0x220, 0x274, BIT(12) },
};

static void spm_rmw(u32 reg, u32 clr, u32 set)
{
	writel((readl(spm + reg) & ~clr) | set, spm + reg);
}

static int mt6795_cpu_power_on(unsigned int cpu)
{
	u64 mpidr = cpu_logical_map(cpu);
	unsigned int core = MPIDR_AFFINITY_LEVEL(mpidr, 0);
	u32 pwr, l1, st, val;
	unsigned long flags;
	int ret;

	if (MPIDR_AFFINITY_LEVEL(mpidr, 1) != 0 || core < 1 || core > 3)
		return -EOPNOTSUPP;
	pwr = ca7_cpu[core].pwr_con;
	l1 = ca7_cpu[core].l1_pdn;
	st = ca7_cpu[core].status;

	spin_lock_irqsave(&spm_cpu_lock, flags);
	writel((SPM_PROJECT_CODE << 16) | BIT(0), spm + SPM_POWERON_CONFIG_SET);
	spm_rmw(pwr, 0, PWR_ON);
	udelay(1);
	spm_rmw(pwr, 0, PWR_ON_2ND);
	ret = readl_poll_timeout_atomic(spm + SPM_PWR_STATUS, val, val & st, 1, 1000);
	if (!ret)
		ret = readl_poll_timeout_atomic(spm + SPM_PWR_STATUS_2ND, val, val & st, 1, 1000);
	if (ret)
		goto out;
	spm_rmw(pwr, PWR_CLK_DIS, 0);
	spm_rmw(pwr, PWR_ISO, 0);
	spm_rmw(l1, L1_PDN, 0);
	ret = readl_poll_timeout_atomic(spm + l1, val, !(val & L1_PDN_ACK), 1, 1000);
	if (ret)
		goto out;
	spm_rmw(pwr, 0, SRAM_ISOINT_B);
	spm_rmw(pwr, SRAM_CKISO, 0);
	spm_rmw(pwr, 0, PWR_RST_B);
out:
	spin_unlock_irqrestore(&spm_cpu_lock, flags);
	if (ret)
		pr_err("mt6795-cpu-power: CPU%u (core %u) didn't power up: %d\n", cpu, core, ret);
	return ret;
}

static int __init mt6795_cpu_power_init(void)
{
	struct device_node *np;

	if (!of_machine_is_compatible("mediatek,mt6795"))
		return 0;
	np = of_find_compatible_node(NULL, NULL, "mediatek,mt6795-scpsys");
	if (!np)
		return -ENODEV;
	spm = of_iomap(np, 0);
	of_node_put(np);
	if (!spm)
		return -ENOMEM;
	psci_cpu_boot_post = mt6795_cpu_power_on;
	return 0;
}
early_initcall(mt6795_cpu_power_init);
