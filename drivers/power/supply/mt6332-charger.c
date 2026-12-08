// SPDX-License-Identifier: GPL-2.0-only
/*
 * The switching charger of the MediaTek MT6332 PMIC (MT6795 phones), minimal: it keeps charging
 * as the bootloader set it up and reports it.
 *
 * MediaTek's LK starts the charger (on the Xiaomi Redmi Note 2: 450 mA, 4.20 V) and leaves it
 * running; its watchdog (CHRWDT, on from reset) must be kicked or the charger falls back. This
 * driver, every 5 s:
 * - kicks the watchdog (as MediaTek's kernel does every 10 s),
 * - reads the charger detection (the MT6331's CHRDET through its test mux, as MediaTek's
 *   kernel does; a change counts after two equal readings: it can read wrong once while
 *   plugging in),
 * - stops charging (PWM off) on a charger or battery over-voltage or a hot battery, and marks
 *   the supply unhealthy until the charger is unplugged,
 * - reports online/status/current/voltage as a power_supply (the fuel gauge's supplier).
 * The charge current can be set through the power_supply (constant_charge_current, up to
 * 1.5 A: a wall charger; no USB charger type detection here, so it starts with the
 * bootloader's value, safe for a PC port). The charge voltage is only read: no temperature
 * reading here (the NTC is on the PMIC's ADC), so the bootloader's conservative value stays.
 *
 * Register layout from MediaTek's MT6795 kernel (charging_hw_mt_sw_charger.c, upmu_hw.h).
 */

#include <linux/devm-helpers.h>
#include <linux/mfd/mt6397/core.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/power_supply.h>
#include <linux/regmap.h>
#include <linux/workqueue.h>

/* MT6331 */
#define MT6331_TEST_OUT			0x0108
#define MT6331_TEST_CON0		0x010a
#define MT6331_TEST_CON0_CHRDET		0x0117	/* [11:8] = 1, [7:0] = 0x17: the CHRDET mux */
#define MT6331_TEST_OUT_CHRDET		BIT(1)

/* MT6332 charger */
#define MT6332_STA_CON2			0x8056
#define MT6332_RGS_BAT_OV		BIT(9)
#define MT6332_RGS_BATON_HT		BIT(10)
#define MT6332_STA_CON5			0x805e
#define MT6332_RGS_M3_EN		BIT(2)
#define MT6332_RGS_PWM_EN		BIT(6)
#define MT6332_RGS_CHARGE_COMPLETE	BIT(10)
#define MT6332_STA_CON6			0x8060
#define MT6332_RGS_CHR_HV_DET		BIT(15)
#define MT6332_STA_CON7			0x8062
#define MT6332_RGS_CHRWDT_FLAG		BIT(0)
#define MT6332_RGS_USB_IN_OV		BIT(9)
#define MT6332_CHR_CON2			0x8068
#define MT6332_RG_PWM_EN		BIT(0)
#define MT6332_CHR_CON8			0x8074
#define MT6332_RG_ICH_SEL_SWEN		BIT(12)
#define MT6332_CHR_CON10		0x8078
#define MT6332_RG_ICH_SEL		GENMASK(4, 0)
#define MT6332_CHR_CON11		0x807a
#define MT6332_RG_CV_SEL		GENMASK(4, 0)
#define MT6332_CHRWDT_CON0		0x80e0
#define MT6332_RG_CHRWDT_EN		BIT(0)
#define MT6332_RG_CHRWDT_WR		BIT(7)

#define MT6332_POLL_MS			5000
#define MT6332_ICH_MAX_UA		1500000

struct mt6332_charger {
	struct device *dev;
	struct regmap *regmap;
	struct power_supply *psy;
	struct delayed_work work;
	struct mutex lock;
	bool online;
	bool detected;		/* the last reading: online changes after two equal ones */
	bool fault;		/* charging stopped on a fault, until unplugged */
	unsigned int sta5;
};

/* RG_ICH_SEL: 100, 125, 200, 300, 450, 500 mA, then 600 to 3100 mA in 100 mA steps */
static int mt6332_ich_to_ua(unsigned int sel)
{
	static const unsigned int low[] = { 100, 125, 200, 300, 450, 500 };

	if (sel < ARRAY_SIZE(low))
		return low[sel] * 1000;
	return (600 + (sel - 6) * 100) * 1000;
}

static unsigned int mt6332_ua_to_ich(int ua)
{
	unsigned int sel;

	/* the largest step not above the request */
	for (sel = 31; sel > 0; sel--)
		if (mt6332_ich_to_ua(sel) <= ua)
			break;
	return sel;
}

static bool mt6332_charger_detect(struct mt6332_charger *chg)
{
	unsigned int val;

	if (regmap_write(chg->regmap, MT6331_TEST_CON0, MT6331_TEST_CON0_CHRDET) ||
	    regmap_read(chg->regmap, MT6331_TEST_OUT, &val))
		return false;
	return val & MT6331_TEST_OUT_CHRDET;
}

static void mt6332_charger_poll(struct work_struct *work)
{
	struct mt6332_charger *chg = container_of(to_delayed_work(work),
						  struct mt6332_charger, work);
	struct regmap *map = chg->regmap;
	unsigned int sta2 = 0, sta5 = 0, sta6 = 0, sta7 = 0;
	bool online, changed;

	mutex_lock(&chg->lock);

	/* the watchdog first: enable, then the kick */
	regmap_update_bits(map, MT6332_CHRWDT_CON0, MT6332_RG_CHRWDT_EN, MT6332_RG_CHRWDT_EN);
	regmap_update_bits(map, MT6332_CHRWDT_CON0, MT6332_RG_CHRWDT_WR, MT6332_RG_CHRWDT_WR);

	/* debounced: a plug in or out can read wrong once (seen right after plugging in) */
	online = mt6332_charger_detect(chg);
	if (online != chg->detected) {
		chg->detected = online;
		online = chg->online;
	}
	regmap_read(map, MT6332_STA_CON2, &sta2);
	regmap_read(map, MT6332_STA_CON5, &sta5);
	regmap_read(map, MT6332_STA_CON6, &sta6);
	regmap_read(map, MT6332_STA_CON7, &sta7);

	if (!online)
		chg->fault = false;	/* unplugged: a new start with the next charger */

	if (online && !chg->fault &&
	    ((sta6 & MT6332_RGS_CHR_HV_DET) || (sta7 & MT6332_RGS_USB_IN_OV) ||
	     (sta2 & (MT6332_RGS_BAT_OV | MT6332_RGS_BATON_HT)))) {
		regmap_update_bits(map, MT6332_CHR_CON2, MT6332_RG_PWM_EN, 0);
		chg->fault = true;
		dev_warn(chg->dev, "charging stopped: %s%s%s%s\n",
			 sta6 & MT6332_RGS_CHR_HV_DET ? "charger over-voltage " : "",
			 sta7 & MT6332_RGS_USB_IN_OV ? "USB input over-voltage " : "",
			 sta2 & MT6332_RGS_BAT_OV ? "battery over-voltage " : "",
			 sta2 & MT6332_RGS_BATON_HT ? "battery hot" : "");
	} else if (online && !chg->fault && (sta5 & MT6332_RGS_M3_EN)) {
		/* on only with the battery switch on: no pre-charge of a deeply drained battery here */
		regmap_update_bits(map, MT6332_CHR_CON2, MT6332_RG_PWM_EN, MT6332_RG_PWM_EN);
	}

	if (sta7 & MT6332_RGS_CHRWDT_FLAG)
		dev_warn_once(chg->dev, "the charger watchdog had expired\n");

	changed = online != chg->online ||
		  (sta5 & (MT6332_RGS_PWM_EN | MT6332_RGS_CHARGE_COMPLETE)) !=
		  (chg->sta5 & (MT6332_RGS_PWM_EN | MT6332_RGS_CHARGE_COMPLETE));
	if (online != chg->online) {
		if (online)
			pm_stay_awake(chg->dev);
		else
			pm_relax(chg->dev);
		dev_info(chg->dev, "charger %s\n", online ? "plugged in" : "unplugged");
	}
	chg->online = online;
	chg->sta5 = sta5;

	mutex_unlock(&chg->lock);

	if (changed)
		power_supply_changed(chg->psy);

	schedule_delayed_work(&chg->work, msecs_to_jiffies(MT6332_POLL_MS));
}

static int mt6332_charger_get_property(struct power_supply *psy,
				       enum power_supply_property psp,
				       union power_supply_propval *val)
{
	struct mt6332_charger *chg = power_supply_get_drvdata(psy);
	unsigned int reg;
	int ret = 0;

	mutex_lock(&chg->lock);
	switch (psp) {
	case POWER_SUPPLY_PROP_ONLINE:
		val->intval = chg->online;
		break;
	case POWER_SUPPLY_PROP_STATUS:
		if (!chg->online)
			val->intval = POWER_SUPPLY_STATUS_DISCHARGING;
		else if (chg->sta5 & MT6332_RGS_CHARGE_COMPLETE)
			val->intval = POWER_SUPPLY_STATUS_FULL;
		else if (!chg->fault && (chg->sta5 & MT6332_RGS_PWM_EN))
			val->intval = POWER_SUPPLY_STATUS_CHARGING;
		else
			val->intval = POWER_SUPPLY_STATUS_NOT_CHARGING;
		break;
	case POWER_SUPPLY_PROP_HEALTH:
		val->intval = chg->fault ? POWER_SUPPLY_HEALTH_OVERVOLTAGE :
					   POWER_SUPPLY_HEALTH_GOOD;
		break;
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT:
		ret = regmap_read(chg->regmap, MT6332_CHR_CON10, &reg);
		if (!ret)
			val->intval = mt6332_ich_to_ua(reg & MT6332_RG_ICH_SEL);
		break;
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT_MAX:
		val->intval = MT6332_ICH_MAX_UA;
		break;
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE:
		ret = regmap_read(chg->regmap, MT6332_CHR_CON11, &reg);
		if (!ret)	/* 4.6 V less 50 mV per step */
			val->intval = 4600000 - (int)(reg & MT6332_RG_CV_SEL) * 50000;
		break;
	default:
		ret = -EINVAL;
	}
	mutex_unlock(&chg->lock);

	return ret;
}

static int mt6332_charger_set_property(struct power_supply *psy,
				       enum power_supply_property psp,
				       const union power_supply_propval *val)
{
	struct mt6332_charger *chg = power_supply_get_drvdata(psy);
	unsigned int sel;
	int ret;

	if (psp != POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT)
		return -EINVAL;
	if (val->intval < mt6332_ich_to_ua(0) || val->intval > MT6332_ICH_MAX_UA)
		return -EINVAL;

	sel = mt6332_ua_to_ich(val->intval);
	mutex_lock(&chg->lock);
	/* software chooses the current, then the current (MediaTek's swchr_flow_normal) */
	ret = regmap_update_bits(chg->regmap, MT6332_CHR_CON8, MT6332_RG_ICH_SEL_SWEN,
				 MT6332_RG_ICH_SEL_SWEN);
	if (!ret)
		ret = regmap_update_bits(chg->regmap, MT6332_CHR_CON10, MT6332_RG_ICH_SEL, sel);
	mutex_unlock(&chg->lock);
	if (!ret)
		dev_info(chg->dev, "charge current %d mA\n", mt6332_ich_to_ua(sel) / 1000);

	return ret;
}

static int mt6332_charger_property_is_writeable(struct power_supply *psy,
						enum power_supply_property psp)
{
	return psp == POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT;
}

static const enum power_supply_property mt6332_charger_properties[] = {
	POWER_SUPPLY_PROP_ONLINE,
	POWER_SUPPLY_PROP_STATUS,
	POWER_SUPPLY_PROP_HEALTH,
	POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT,
	POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT_MAX,
	POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE,
};

static const struct power_supply_desc mt6332_charger_desc = {
	.name = "mt6332-charger",
	.type = POWER_SUPPLY_TYPE_USB,
	.properties = mt6332_charger_properties,
	.num_properties = ARRAY_SIZE(mt6332_charger_properties),
	.get_property = mt6332_charger_get_property,
	.set_property = mt6332_charger_set_property,
	.property_is_writeable = mt6332_charger_property_is_writeable,
};

static int mt6332_charger_probe(struct platform_device *pdev)
{
	struct mt6397_chip *mt6397 = dev_get_drvdata(pdev->dev.parent);
	struct power_supply_config cfg = {};
	struct mt6332_charger *chg;
	unsigned int ich = 0, cv = 0;
	int ret;

	chg = devm_kzalloc(&pdev->dev, sizeof(*chg), GFP_KERNEL);
	if (!chg)
		return -ENOMEM;

	chg->dev = &pdev->dev;
	chg->regmap = mt6397->regmap;
	if (!chg->regmap)
		return -ENODEV;
	mutex_init(&chg->lock);
	platform_set_drvdata(pdev, chg);
	chg->detected = chg->online = mt6332_charger_detect(chg);

	cfg.drv_data = chg;
	cfg.fwnode = dev_fwnode(&pdev->dev);
	chg->psy = devm_power_supply_register(&pdev->dev, &mt6332_charger_desc, &cfg);
	if (IS_ERR(chg->psy))
		return dev_err_probe(&pdev->dev, PTR_ERR(chg->psy),
				     "failed to register the power supply\n");

	device_init_wakeup(&pdev->dev, true);
	if (chg->online)
		pm_stay_awake(&pdev->dev);

	regmap_read(chg->regmap, MT6332_CHR_CON10, &ich);
	regmap_read(chg->regmap, MT6332_CHR_CON11, &cv);
	dev_info(&pdev->dev, "charger %s; as the bootloader left it: %d mA, %d mV\n",
		 chg->online ? "plugged in" : "unplugged",
		 mt6332_ich_to_ua(ich & MT6332_RG_ICH_SEL) / 1000,
		 (int)(4600000 - (cv & MT6332_RG_CV_SEL) * 50000) / 1000);

	ret = devm_delayed_work_autocancel(&pdev->dev, &chg->work, mt6332_charger_poll);
	if (ret)
		return ret;
	schedule_delayed_work(&chg->work, 0);

	return 0;
}

static const struct of_device_id mt6332_charger_of_match[] = {
	{ .compatible = "mediatek,mt6332-charger" },
	{ }
};
MODULE_DEVICE_TABLE(of, mt6332_charger_of_match);

static struct platform_driver mt6332_charger_driver = {
	.driver = {
		.name = "mt6332-charger",
		.of_match_table = mt6332_charger_of_match,
	},
	.probe = mt6332_charger_probe,
};
module_platform_driver(mt6332_charger_driver);

MODULE_DESCRIPTION("MediaTek MT6332 charger (minimal)");
MODULE_LICENSE("GPL");
