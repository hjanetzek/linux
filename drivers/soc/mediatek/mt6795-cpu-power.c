// SPDX-License-Identifier: GPL-2.0-only
/*
 * MT6795: power up secondary CPUs through the SPM after PSCI CPU_ON
 *
 * MediaTek's ATF for this SoC (2015) implements PSCI CPU_ON but doesn't power the core's
 * MTCMOS domain: its downstream kernel does that afterwards ("mt-boot" = PSCI +
 * spm_mtcmos_ctrl_cpu(cpu, STA_POWER_ON), drivers/misc/mediatek/mach/mt6795/mt_spm_mtcmos.c).
 * The same sequences here: for the cores of cluster 0 (CPU1-3, MPIDR 0x1-0x3), and for
 * cluster 1 (MPIDR 0x100-0x103: the cluster, CPUTOP and its L2, once, then the core). On
 * MT6795 its PLL (ARMCA15PLL) is running and the downstream bigcore_power_on() is a no-op;
 * register dumps around a CPU4 online on the downstream kernel showed only these SPM
 * changes.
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
#define SPM_SLEEP_TIMER_STA	0x720	/* STANDBYWFI: cluster 0 core n bit 16 + n, cluster 1 bit 20 + n */

#define PWR_RST_B		BIT(0)
#define PWR_ISO			BIT(1)
#define PWR_ON			BIT(2)
#define PWR_ON_2ND		BIT(3)
#define PWR_CLK_DIS		BIT(4)
#define SRAM_CKISO		BIT(5)
#define SRAM_ISOINT_B		BIT(6)
#define L1_PDN			BIT(0)
#define L1_PDN_ACK		BIT(8)

/* cluster 1 ("CA15" in the downstream names, Cortex-A53 on MT6795) */
#define SPM_CA15_CPU0_PWR_CON	0x2a0	/* + 4 * core */
#define SPM_CA15_CPUTOP_PWR_CON	0x2b0
#define SPM_CA15_L1_PWR_CON	0x2b4	/* core n: PDN bit n, ISO bit 4 + n, ACK bit 8 + n */
#define SPM_CA15_L2_PWR_CON	0x2b8
#define CA15_L2_PDN		BIT(0)
#define CA15_L2_PDN_ISO		BIT(2)
#define CA15_L2_PDN_ACK		BIT(8)
#define CA15_CPUTOP		BIT(15)
#define CA15_CPU(core)		BIT(16 + (core))
#define INFRA_CA15_PROTECT	0x008	/* INFRACFG_AO: 0x160 while a cluster 1 core powers up */

static void __iomem *spm;
static void __iomem *infracfg;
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

static int spm_wait_status(u32 bit)
{
	u32 val;
	int ret;

	ret = readl_poll_timeout_atomic(spm + SPM_PWR_STATUS, val, val & bit, 1, 1000);
	if (!ret)
		ret = readl_poll_timeout_atomic(spm + SPM_PWR_STATUS_2ND, val, val & bit, 1, 1000);
	return ret;
}

/* cluster 1's CPUTOP and L2 (downstream spm_mtcmos_ctrl_cpusys1(STA_POWER_ON)) */
static int mt6795_cluster1_power_on(void)
{
	u32 pwr = SPM_CA15_CPUTOP_PWR_CON, val;
	int ret;

	if ((readl(spm + SPM_PWR_STATUS) & CA15_CPUTOP) &&
	    (readl(spm + SPM_PWR_STATUS_2ND) & CA15_CPUTOP))
		return 0;
	spm_rmw(pwr, 0, PWR_ON);
	udelay(1);
	spm_rmw(pwr, 0, PWR_ON_2ND);
	ret = spm_wait_status(CA15_CPUTOP);
	if (ret)
		return ret;
	spm_rmw(pwr, PWR_CLK_DIS, 0);
	spm_rmw(SPM_CA15_L2_PWR_CON, CA15_L2_PDN_ISO, 0);
	spm_rmw(SPM_CA15_L2_PWR_CON, CA15_L2_PDN, 0);
	ret = readl_poll_timeout_atomic(spm + SPM_CA15_L2_PWR_CON, val,
					!(val & CA15_L2_PDN_ACK), 1, 1000);
	if (ret)
		return ret;
	spm_rmw(pwr, 0, SRAM_ISOINT_B);
	spm_rmw(pwr, SRAM_CKISO, 0);
	spm_rmw(pwr, PWR_ISO, 0);
	spm_rmw(pwr, 0, PWR_RST_B);
	return 0;
}

/* a cluster 1 core (downstream spm_mtcmos_ctrl_cpu4..7(STA_POWER_ON)) */
static int mt6795_cluster1_cpu_power_on(unsigned int core)
{
	u32 pwr = SPM_CA15_CPU0_PWR_CON + 4 * core, val;
	int ret;

	ret = mt6795_cluster1_power_on();
	if (ret)
		return ret;
	spm_rmw(pwr, 0, PWR_ON);
	udelay(1);
	spm_rmw(pwr, 0, PWR_ON_2ND);
	writel(0x160, infracfg + INFRA_CA15_PROTECT);
	ret = spm_wait_status(CA15_CPU(core));
	if (ret)
		goto out;
	spm_rmw(pwr, PWR_CLK_DIS, 0);
	spm_rmw(SPM_CA15_L1_PWR_CON, BIT(4 + core), 0);
	spm_rmw(SPM_CA15_L1_PWR_CON, BIT(core), 0);
	ret = readl_poll_timeout_atomic(spm + SPM_CA15_L1_PWR_CON, val,
					!(val & BIT(8 + core)), 1, 1000);
	if (ret)
		goto out;
	udelay(20);
	spm_rmw(pwr, 0, SRAM_ISOINT_B);
	spm_rmw(pwr, SRAM_CKISO, 0);
	spm_rmw(pwr, PWR_ISO, 0);
	spm_rmw(pwr, 0, PWR_RST_B);
out:
	writel(0, infracfg + INFRA_CA15_PROTECT);
	return ret;
}

static int spm_wait_status_clear(u32 bit)
{
	u32 val;
	int ret;

	ret = readl_poll_timeout_atomic(spm + SPM_PWR_STATUS, val, !(val & bit), 1, 1000);
	if (!ret)
		ret = readl_poll_timeout_atomic(spm + SPM_PWR_STATUS_2ND, val, !(val & bit), 1, 1000);
	return ret;
}

/*
 * After PSCI CPU_OFF the core waits in WFI for the OS to power it down (downstream
 * mt_psci_cpu_kill(): spm_mtcmos_ctrl_cpu(cpu, STA_POWER_DOWN, 1)); otherwise it stays powered
 * and the next CPU_ON + power-up doesn't reset it. The clusters themselves stay on.
 */
static int mt6795_cpu_power_off(unsigned int cpu)
{
	u64 mpidr = cpu_logical_map(cpu);
	unsigned int cluster = MPIDR_AFFINITY_LEVEL(mpidr, 1);
	unsigned int core = MPIDR_AFFINITY_LEVEL(mpidr, 0);
	u32 pwr, val;
	unsigned long flags;
	int ret;

	if (cluster > 1 || core > 3 || (cluster == 0 && core == 0))
		return -EOPNOTSUPP;
	ret = readl_poll_timeout(spm + SPM_SLEEP_TIMER_STA, val,
				 val & BIT((cluster ? 20 : 16) + core), 10, 100000);
	if (ret) {
		pr_err("mt6795-cpu-power: CPU%u not in WFI, not powering it down\n", cpu);
		return ret;
	}

	spin_lock_irqsave(&spm_cpu_lock, flags);
	writel((SPM_PROJECT_CODE << 16) | BIT(0), spm + SPM_POWERON_CONFIG_SET);
	if (!cluster) {
		pwr = ca7_cpu[core].pwr_con;
		spm_rmw(pwr, 0, SRAM_CKISO);
		spm_rmw(pwr, SRAM_ISOINT_B, 0);
		spm_rmw(ca7_cpu[core].l1_pdn, 0, L1_PDN);
		ret = readl_poll_timeout_atomic(spm + ca7_cpu[core].l1_pdn, val,
						val & L1_PDN_ACK, 1, 1000);
		if (ret)
			goto out;
		spm_rmw(pwr, 0, PWR_ISO);
		spm_rmw(pwr, PWR_RST_B, PWR_CLK_DIS);
		spm_rmw(pwr, PWR_ON, 0);
		spm_rmw(pwr, PWR_ON_2ND, 0);
		ret = spm_wait_status_clear(ca7_cpu[core].status);
	} else {
		pwr = SPM_CA15_CPU0_PWR_CON + 4 * core;
		writel(0x160, infracfg + INFRA_CA15_PROTECT);
		spm_rmw(pwr, 0, SRAM_CKISO);
		spm_rmw(pwr, SRAM_ISOINT_B, 0);
		spm_rmw(SPM_CA15_L1_PWR_CON, 0, BIT(core));
		ret = readl_poll_timeout_atomic(spm + SPM_CA15_L1_PWR_CON, val,
						val & BIT(8 + core), 1, 1000);
		if (!ret) {
			udelay(20);
			spm_rmw(SPM_CA15_L1_PWR_CON, 0, BIT(4 + core));
			spm_rmw(pwr, PWR_RST_B, 0);
			spm_rmw(pwr, 0, PWR_ISO);
			spm_rmw(pwr, 0, PWR_CLK_DIS);
			spm_rmw(pwr, PWR_ON, 0);
			spm_rmw(pwr, PWR_ON_2ND, 0);
		}
		writel(0, infracfg + INFRA_CA15_PROTECT);
		if (!ret)
			ret = spm_wait_status_clear(CA15_CPU(core));
	}
out:
	spin_unlock_irqrestore(&spm_cpu_lock, flags);
	if (ret)
		pr_err("mt6795-cpu-power: CPU%u didn't power down: %d\n", cpu, ret);
	return ret;
}

static int mt6795_cpu_power_on(unsigned int cpu)
{
	u64 mpidr = cpu_logical_map(cpu);
	unsigned int core = MPIDR_AFFINITY_LEVEL(mpidr, 0);
	u32 pwr, l1, st, val;
	unsigned long flags;
	int ret;

	if (MPIDR_AFFINITY_LEVEL(mpidr, 1) == 1 && core <= 3) {
		spin_lock_irqsave(&spm_cpu_lock, flags);
		writel((SPM_PROJECT_CODE << 16) | BIT(0), spm + SPM_POWERON_CONFIG_SET);
		ret = mt6795_cluster1_cpu_power_on(core);
		spin_unlock_irqrestore(&spm_cpu_lock, flags);
		if (ret)
			pr_err("mt6795-cpu-power: CPU%u (cluster 1 core %u) didn't power up: %d\n",
			       cpu, core, ret);
		return ret;
	}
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
	np = of_find_compatible_node(NULL, NULL, "mediatek,mt6795-infracfg");
	if (np) {
		infracfg = of_iomap(np, 0);
		of_node_put(np);
	}
	if (!infracfg)
		return -ENOMEM;
	psci_cpu_boot_post = mt6795_cpu_power_on;
	psci_cpu_kill_post = mt6795_cpu_power_off;
	return 0;
}
early_initcall(mt6795_cpu_power_init);
