// SPDX-License-Identifier: GPL-2.0-only
/*
 * Exynos 3470 adaptive body bias (ABB) for the ARM cores
 *
 * The CPU block's body bias is set in the PMU (ABB_ARM): bypass, or a
 * forward (faster, leakier) or reverse bias code. Samsung's tables give the
 * top levels (1400 and 1500 MHz) a forward bias for most ASV groups; every
 * other level runs in bypass. A cpufreq transition notifier switches the
 * register: the new bias before a frequency rise, after a frequency drop.
 *
 * DT: "samsung,exynos3470-abb-arm" with "samsung,pmu-syscon" and
 * "samsung,abb-arm-codes" = <kHz code>... (ascending kHz; a frequency uses
 * the entry with the highest kHz not above it; code 255 = bypass). The codes
 * come from downstream's asv-exynos3470 tables for the chip's ASV group.
 */

#include <linux/bitfield.h>
#include <linux/cpufreq.h>
#include <linux/mfd/syscon.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>

#define EXYNOS3470_ABB_ARM		0x0788
#define ABB_ENABLE_SEL			BIT(31)
#define ABB_ENABLE_PMOS			BIT(7)
#define ABB_CODE_PMOS			GENMASK(4, 0)
#define ABB_BYPASS			255

struct exynos3470_abb {
	struct device *dev;
	struct regmap *pmu;
	struct notifier_block nb;
	u32 (*codes)[2];
	int ncodes;
	u32 code;		/* the current one */
};

static u32 abb_code_for(struct exynos3470_abb *abb, unsigned int khz)
{
	u32 code = ABB_BYPASS;
	int i;

	for (i = 0; i < abb->ncodes; i++)
		if (abb->codes[i][0] <= khz)
			code = abb->codes[i][1];
	return code;
}

/* downstream exynos_set_abb(): the order of the writes as there */
static void abb_set(struct exynos3470_abb *abb, u32 code)
{
	u32 v;

	if (code == abb->code)
		return;

	regmap_read(abb->pmu, EXYNOS3470_ABB_ARM, &v);
	if (code == ABB_BYPASS) {
		v &= ~ABB_ENABLE_PMOS;
		regmap_write(abb->pmu, EXYNOS3470_ABB_ARM, v);
		v |= ABB_ENABLE_SEL;
		regmap_write(abb->pmu, EXYNOS3470_ABB_ARM, v);
		v &= ~ABB_CODE_PMOS;
		regmap_write(abb->pmu, EXYNOS3470_ABB_ARM, v);
	} else {
		v |= ABB_ENABLE_SEL;
		regmap_write(abb->pmu, EXYNOS3470_ABB_ARM, v);
		v = (v & ~ABB_CODE_PMOS) | FIELD_PREP(ABB_CODE_PMOS, code);
		regmap_write(abb->pmu, EXYNOS3470_ABB_ARM, v);
		v |= ABB_ENABLE_PMOS;
		regmap_write(abb->pmu, EXYNOS3470_ABB_ARM, v);
	}
	dev_dbg(abb->dev, "ABB_ARM code %u (0x%08x)\n", code, v);
	abb->code = code;
}

static int abb_cpufreq_notify(struct notifier_block *nb, unsigned long event,
			      void *data)
{
	struct exynos3470_abb *abb = container_of(nb, struct exynos3470_abb, nb);
	struct cpufreq_freqs *freqs = data;

	/* faster: the bias first; slower: the bias after the frequency */
	if ((event == CPUFREQ_PRECHANGE && freqs->new > freqs->old) ||
	    (event == CPUFREQ_POSTCHANGE && freqs->new < freqs->old))
		abb_set(abb, abb_code_for(abb, freqs->new));

	return NOTIFY_OK;
}

static int exynos3470_abb_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct exynos3470_abb *abb;
	struct cpufreq_policy *policy;
	int n, ret;

	abb = devm_kzalloc(dev, sizeof(*abb), GFP_KERNEL);
	if (!abb)
		return -ENOMEM;
	abb->dev = dev;

	abb->pmu = syscon_regmap_lookup_by_phandle(dev->of_node, "samsung,pmu-syscon");
	if (IS_ERR(abb->pmu))
		return dev_err_probe(dev, PTR_ERR(abb->pmu), "no PMU syscon\n");

	n = of_property_count_u32_elems(dev->of_node, "samsung,abb-arm-codes");
	if (n <= 0 || n % 2)
		return dev_err_probe(dev, -EINVAL, "bad samsung,abb-arm-codes\n");
	abb->ncodes = n / 2;
	abb->codes = devm_kcalloc(dev, abb->ncodes, sizeof(*abb->codes), GFP_KERNEL);
	if (!abb->codes)
		return -ENOMEM;
	ret = of_property_read_u32_array(dev->of_node, "samsung,abb-arm-codes",
					 &abb->codes[0][0], n);
	if (ret)
		return ret;

	/* the register's state is unknown (the bootloader leaves it off): set it */
	abb->code = U32_MAX - 1;
	policy = cpufreq_cpu_get(0);
	abb_set(abb, abb_code_for(abb, policy ? policy->cur : 0));
	if (policy)
		cpufreq_cpu_put(policy);

	abb->nb.notifier_call = abb_cpufreq_notify;
	ret = cpufreq_register_notifier(&abb->nb, CPUFREQ_TRANSITION_NOTIFIER);
	if (ret)
		return ret;

	platform_set_drvdata(pdev, abb);
	dev_info(dev, "ARM body bias: %d levels, now code %u\n", abb->ncodes, abb->code);
	return 0;
}

static void exynos3470_abb_remove(struct platform_device *pdev)
{
	struct exynos3470_abb *abb = platform_get_drvdata(pdev);

	cpufreq_unregister_notifier(&abb->nb, CPUFREQ_TRANSITION_NOTIFIER);
}

static const struct of_device_id exynos3470_abb_of_match[] = {
	{ .compatible = "samsung,exynos3470-abb-arm" },
	{ }
};
MODULE_DEVICE_TABLE(of, exynos3470_abb_of_match);

static struct platform_driver exynos3470_abb_driver = {
	.probe = exynos3470_abb_probe,
	.remove = exynos3470_abb_remove,
	.driver = {
		.name = "exynos3470-abb",
		.of_match_table = exynos3470_abb_of_match,
	},
};
module_platform_driver(exynos3470_abb_driver);

MODULE_DESCRIPTION("Exynos 3470 ARM adaptive body bias");
MODULE_LICENSE("GPL");
