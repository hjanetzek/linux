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
 *   plugging in), and 0.5 s after each CHRDET interrupt: a cable moved within seconds is a
 *   new plug in (a new charger type),
 * - stops charging (PWM off) on a charger or battery over-voltage or a hot battery, and marks
 *   the supply unhealthy until the charger is unplugged,
 * - reports online/status/current/voltage as a power_supply (the fuel gauge's supplier).
 * - at boot and at each plug in: the USB charger type (BC1.2 on the MT6332, D+/D- switched over
 *   to it in the USB PHY for the ~0.7 s: a running USB connection drops briefly), and the
 *   charge current for it: a PC or hub data port (SDP) 450 mA, a charging port with data (CDP)
 *   1 A, a charger (DCP) 1.5 A, others 500 mA.
 * - with the battery NTC on the PMIC's AUXADC (io-channels "baton", the pull-up in the DT):
 *   the battery temperature; charging pauses above 55 C and below 0 C, and resumes below 47 C
 *   and above 6 C (MediaTek's limits).
 * The charge current can also be set through the power_supply (constant_charge_current, up to
 * 1.5 A). The charge voltage: 4.2 V (the bootloader's conservative value), set again in each
 * poll with a charger on: the PMIC goes back to its default 3.8 V when the charger is unplugged
 * (MediaTek's kernel sets it every 10 s, set_cv_volt).
 *
 * Register layout from MediaTek's MT6795 kernel (charging_hw_mt_sw_charger.c, upmu_hw.h).
 */

#include <linux/devm-helpers.h>
#include <linux/mfd/mt6397/core.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/bitfield.h>
#include <linux/delay.h>
#include <linux/iio/consumer.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>
#include <linux/power_supply.h>
#include <linux/regmap.h>
#include <linux/workqueue.h>

/* MT6331 */
#define MT6331_TEST_OUT			0x0108
#define MT6331_TEST_CON0		0x010a
#define MT6331_TEST_CON0_CHRDET		0x0117	/* [11:8] = 1, [7:0] = 0x17: the CHRDET mux */
#define MT6331_TEST_OUT_CHRDET		BIT(1)

/* MT6332 BC1.2 (USB charger type detection); values for chip IDs after E1 (0x3210) */
#define MT6332_SWCID			0x8002
#define MT6332_CORE_CON0		0x8034
#define MT6332_BC12_VSRC_EN		GENMASK(1, 0)
#define MT6332_BC12_VREF_VTH		GENMASK(3, 2)
#define MT6332_BC12_IPU_EN		GENMASK(5, 4)
#define MT6332_BC12_IPD_EN		GENMASK(7, 6)
#define MT6332_BC12_CMP_EN		GENMASK(9, 8)
#define MT6332_BC12_BIAS_EN		BIT(10)
#define MT6332_BC12_BB_CTRL		BIT(11)
#define MT6332_STA_CON0			0x8054
#define MT6332_RGS_BC12_CMP_OUT		BIT(0)
#define MT6332_CHR_CON16		0x8164
#define MT6332_RG_BC12_RST		BIT(0)
/* the USB PHY's U2 port: D+/D- to the PMIC's BC1.2 circuit */
#define U3P_USBPHYACR6			0x018
#define PA6_RG_U2_BC11_SW_EN		BIT(23)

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
#define MT6332_RG_CV_SEL		GENMASK(4, 0)	/* 4.6 V - 50 mV per step */
#define MT6332_CHR_CON13		0x807e
#define MT6332_RG_CV_PP_SEL		GENMASK(4, 0)
#define MT6332_CV_SEL_4V2		0x08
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
	void __iomem *u2phy;	/* NULL: no type detection */
	enum power_supply_usb_type usb_type;
	bool online;
	bool detected;		/* the last reading: online changes after two equal ones */
	bool fault;		/* charging stopped on a fault, until unplugged */
	bool replug;		/* a CHRDET interrupt since the last poll */
	struct iio_channel *baton;	/* NULL: no battery temperature */
	u32 ntc_pullup_ohm, ntc_pullup_uv;
	int temp;		/* 0.1 C */
	bool temp_pause;	/* charging paused: too hot or too cold */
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

/* the Xiaomi Redmi Note 2's 68 kOhm NTC (MediaTek's BAT_NTC_68 table): C, Ohm */
static const struct {
	int temp;
	int ohm;
} mt6332_ntc68[] = {
	{ -20, 667700 }, { -15, 502600 }, { -10, 381700 }, { -5, 292300 }, { 0, 225400 },
	{ 5, 175100 }, { 10, 136900 }, { 15, 107800 }, { 20, 85350 }, { 25, 68000 },
	{ 30, 54500 }, { 35, 43930 }, { 40, 35610 }, { 45, 29020 }, { 50, 23770 },
	{ 55, 19580 }, { 60, 16200 },
};

#define MT6332_TEMP_HOT		550	/* 0.1 C: pause above, resume below MT6332_TEMP_WARM */
#define MT6332_TEMP_WARM	470
#define MT6332_TEMP_COLD	0	/* pause below, resume above MT6332_TEMP_COOL */
#define MT6332_TEMP_COOL	60

/* the battery temperature in 0.1 C from the NTC's voltage, interpolated in the table */
static int mt6332_battery_temp(struct mt6332_charger *chg, int *temp)
{
	int mv, ret, i;
	s64 ohm;

	ret = iio_read_channel_processed(chg->baton, &mv);
	if (ret < 0)
		return ret;
	if (mv <= 0 || mv * 1000 >= chg->ntc_pullup_uv)
		return -ERANGE;		/* shorted or open: no battery NTC */

	ohm = div_s64((s64)chg->ntc_pullup_ohm * mv * 1000, chg->ntc_pullup_uv - mv * 1000);
	if (ohm >= mt6332_ntc68[0].ohm) {
		*temp = mt6332_ntc68[0].temp * 10;
		return 0;
	}
	for (i = 1; i < ARRAY_SIZE(mt6332_ntc68); i++) {
		if (ohm >= mt6332_ntc68[i].ohm) {
			int t0 = mt6332_ntc68[i - 1].temp * 10, t1 = mt6332_ntc68[i].temp * 10;
			int r0 = mt6332_ntc68[i - 1].ohm, r1 = mt6332_ntc68[i].ohm;

			*temp = t0 + div_s64((s64)(t1 - t0) * (r0 - ohm), r0 - r1);
			return 0;
		}
	}
	*temp = mt6332_ntc68[ARRAY_SIZE(mt6332_ntc68) - 1].temp * 10;
	return 0;
}

static bool mt6332_charger_detect(struct mt6332_charger *chg)
{
	unsigned int val;

	if (regmap_write(chg->regmap, MT6331_TEST_CON0, MT6331_TEST_CON0_CHRDET) ||
	    regmap_read(chg->regmap, MT6331_TEST_OUT, &val))
		return false;
	return val & MT6331_TEST_OUT_CHRDET;
}

static void mt6332_bc12_set(struct mt6332_charger *chg, unsigned int vsrc, unsigned int vref,
			    unsigned int ipu, unsigned int ipd, unsigned int cmp)
{
	regmap_update_bits(chg->regmap, MT6332_CORE_CON0,
			   MT6332_BC12_VSRC_EN | MT6332_BC12_VREF_VTH | MT6332_BC12_IPU_EN |
			   MT6332_BC12_IPD_EN | MT6332_BC12_CMP_EN,
			   FIELD_PREP(MT6332_BC12_VSRC_EN, vsrc) |
			   FIELD_PREP(MT6332_BC12_VREF_VTH, vref) |
			   FIELD_PREP(MT6332_BC12_IPU_EN, ipu) |
			   FIELD_PREP(MT6332_BC12_IPD_EN, ipd) |
			   FIELD_PREP(MT6332_BC12_CMP_EN, cmp));
}

/* one step: the sources and the comparator set, 80 ms, the comparator's output, all off */
static bool mt6332_bc12_step(struct mt6332_charger *chg, unsigned int vsrc, unsigned int vref,
			     unsigned int ipu, unsigned int ipd, unsigned int cmp)
{
	unsigned int sta = 0;

	mt6332_bc12_set(chg, vsrc, vref, ipu, ipd, cmp);
	msleep(80);
	regmap_read(chg->regmap, MT6332_STA_CON0, &sta);
	mt6332_bc12_set(chg, 0, 0, 0, 0, 0);

	return sta & MT6332_RGS_BC12_CMP_OUT;
}

/* hw_charging_get_charger_type() of MediaTek's MT6795 kernel (pmic_chr_type_det.c) */
static enum power_supply_usb_type mt6332_bc12_detect(struct mt6332_charger *chg)
{
	enum power_supply_usb_type type;
	u32 acr6;

	/* D+/D- to the PMIC (Charger_Detect_Init) */
	acr6 = readl(chg->u2phy + U3P_USBPHYACR6);
	writel(acr6 | PA6_RG_U2_BC11_SW_EN, chg->u2phy + U3P_USBPHYACR6);
	udelay(1);

	regmap_update_bits(chg->regmap, MT6332_CORE_CON0, MT6332_BC12_BIAS_EN,
			   MT6332_BC12_BIAS_EN);
	mt6332_bc12_set(chg, 0, 0, 0, 0, 0);
	regmap_update_bits(chg->regmap, MT6332_CHR_CON16, MT6332_RG_BC12_RST, MT6332_RG_BC12_RST);
	regmap_update_bits(chg->regmap, MT6332_CORE_CON0, MT6332_BC12_BB_CTRL,
			   MT6332_BC12_BB_CTRL);
	msleep(50);

	if (mt6332_bc12_step(chg, 0, 1, 2, 1, 2)) {
		/* DCD: no data contact: a proprietary charger (A1: Apple's 2.1 A, or another) */
		mt6332_bc12_step(chg, 0, 0, 0, 1, 1);
		type = POWER_SUPPLY_USB_TYPE_UNKNOWN;
	} else if (!mt6332_bc12_step(chg, 2, 0, 0, 1, 1)) {
		type = POWER_SUPPLY_USB_TYPE_SDP;	/* A2: a standard host or hub port */
	} else if (mt6332_bc12_step(chg, 0, 1, 2, 0, 1)) {
		type = POWER_SUPPLY_USB_TYPE_DCP;	/* B2: a charger */
	} else {
		type = POWER_SUPPLY_USB_TYPE_CDP;	/* a charging host or hub port */
	}

	/* hw_bc12_done(), Charger_Detect_Release() */
	mt6332_bc12_set(chg, 0, 0, 0, 0, 0);
	regmap_update_bits(chg->regmap, MT6332_CORE_CON0, MT6332_BC12_BIAS_EN, 0);
	writel(acr6 & ~PA6_RG_U2_BC11_SW_EN, chg->u2phy + U3P_USBPHYACR6);

	return type;
}

static int mt6332_usb_type_current(enum power_supply_usb_type type)
{
	switch (type) {
	case POWER_SUPPLY_USB_TYPE_SDP:
		return 450000;
	case POWER_SUPPLY_USB_TYPE_CDP:
		return 1000000;
	case POWER_SUPPLY_USB_TYPE_DCP:
		return 1500000;
	default:
		return 500000;
	}
}

static const char * const mt6332_usb_type_names[] = {
	[POWER_SUPPLY_USB_TYPE_UNKNOWN] = "unknown (proprietary charger?)",
	[POWER_SUPPLY_USB_TYPE_SDP] = "SDP (host/hub data port)",
	[POWER_SUPPLY_USB_TYPE_DCP] = "DCP (charger)",
	[POWER_SUPPLY_USB_TYPE_CDP] = "CDP (charging host/hub port)",
};

static int mt6332_set_current(struct mt6332_charger *chg, int ua)
{
	unsigned int sel = mt6332_ua_to_ich(ua);
	int ret;

	/* software chooses the current, then the current (MediaTek's swchr_flow_normal) */
	ret = regmap_update_bits(chg->regmap, MT6332_CHR_CON8, MT6332_RG_ICH_SEL_SWEN,
				 MT6332_RG_ICH_SEL_SWEN);
	if (!ret)
		ret = regmap_update_bits(chg->regmap, MT6332_CHR_CON10, MT6332_RG_ICH_SEL, sel);
	if (!ret)
		dev_info(chg->dev, "charge current %d mA\n", mt6332_ich_to_ua(sel) / 1000);
	return ret;
}

/* at a plug in (under the lock): the charger type and its current */
static void mt6332_charger_plugged(struct mt6332_charger *chg)
{
	if (!chg->u2phy)
		return;
	chg->usb_type = mt6332_bc12_detect(chg);
	dev_info(chg->dev, "charger type %s\n", mt6332_usb_type_names[chg->usb_type] ?: "?");
	mt6332_set_current(chg, mt6332_usb_type_current(chg->usb_type));
}

static void mt6332_charger_poll(struct work_struct *work)
{
	struct mt6332_charger *chg = container_of(to_delayed_work(work),
						  struct mt6332_charger, work);
	struct regmap *map = chg->regmap;
	unsigned int sta2 = 0, sta5 = 0, sta6 = 0, sta7 = 0;
	bool online, changed;

	mutex_lock(&chg->lock);

	/*
	 * the watchdog first: enable, then the kick. WR reads back as set after the first kick:
	 * regmap_write_bits, as regmap_update_bits would skip the write (then the watchdog
	 * expired 30 min after boot and stopped charging)
	 */
	regmap_update_bits(map, MT6332_CHRWDT_CON0, MT6332_RG_CHRWDT_EN, MT6332_RG_CHRWDT_EN);
	regmap_write_bits(map, MT6332_CHRWDT_CON0, MT6332_RG_CHRWDT_WR, MT6332_RG_CHRWDT_WR);

	/*
	 * debounced: a plug in or out can read wrong once (seen right after plugging in); after
	 * a CHRDET interrupt the reading counts at once, and a charger seen again is a new one
	 */
	online = mt6332_charger_detect(chg);
	if (chg->replug) {
		chg->replug = false;
		chg->detected = online;
		if (online && chg->online) {
			dev_info(chg->dev, "charger replugged\n");
			mt6332_charger_plugged(chg);
		}
	} else if (online != chg->detected) {
		chg->detected = online;
		online = chg->online;
	}
	regmap_read(map, MT6332_STA_CON2, &sta2);
	regmap_read(map, MT6332_STA_CON5, &sta5);
	regmap_read(map, MT6332_STA_CON6, &sta6);
	regmap_read(map, MT6332_STA_CON7, &sta7);

	if (!online)
		chg->fault = false;	/* unplugged: a new start with the next charger */

	/* the battery temperature: pause and resume with a hysteresis */
	if (chg->baton && !mt6332_battery_temp(chg, &chg->temp)) {
		if (!chg->temp_pause &&
		    (chg->temp > MT6332_TEMP_HOT || chg->temp < MT6332_TEMP_COLD)) {
			chg->temp_pause = true;
			dev_warn(chg->dev, "charging paused: battery at %d.%d C\n",
				 chg->temp / 10, abs(chg->temp % 10));
		} else if (chg->temp_pause &&
			   chg->temp < MT6332_TEMP_WARM && chg->temp > MT6332_TEMP_COOL) {
			chg->temp_pause = false;
			dev_info(chg->dev, "charging resumed: battery at %d.%d C\n",
				 chg->temp / 10, abs(chg->temp % 10));
		}
	}
	if (chg->temp_pause)
		regmap_update_bits(map, MT6332_CHR_CON2, MT6332_RG_PWM_EN, 0);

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
	} else if (online && !chg->fault && !chg->temp_pause && (sta5 & MT6332_RGS_M3_EN)) {
		regmap_update_bits(map, MT6332_CHR_CON11, MT6332_RG_CV_SEL, MT6332_CV_SEL_4V2);
		regmap_update_bits(map, MT6332_CHR_CON13, MT6332_RG_CV_PP_SEL, MT6332_CV_SEL_4V2);
		/* on only with the battery switch on: no pre-charge of a deeply drained battery here */
		regmap_update_bits(map, MT6332_CHR_CON2, MT6332_RG_PWM_EN, MT6332_RG_PWM_EN);
	}

	if (sta7 & MT6332_RGS_CHRWDT_FLAG)
		dev_warn_once(chg->dev, "the charger watchdog had expired\n");

	changed = online != chg->online ||
		  (sta5 & (MT6332_RGS_PWM_EN | MT6332_RGS_CHARGE_COMPLETE)) !=
		  (chg->sta5 & (MT6332_RGS_PWM_EN | MT6332_RGS_CHARGE_COMPLETE));
	if (online != chg->online) {
		if (online) {
			pm_stay_awake(chg->dev);
			mt6332_charger_plugged(chg);
		} else {
			chg->usb_type = POWER_SUPPLY_USB_TYPE_UNKNOWN;
		}
		if (!online)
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

static irqreturn_t mt6332_charger_chrdet_irq(int irq, void *data)
{
	struct mt6332_charger *chg = data;

	mutex_lock(&chg->lock);
	chg->replug = true;
	mutex_unlock(&chg->lock);
	mod_delayed_work(system_wq, &chg->work, msecs_to_jiffies(500));

	return IRQ_HANDLED;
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
	case POWER_SUPPLY_PROP_USB_TYPE:
		val->intval = chg->usb_type;
		break;
	case POWER_SUPPLY_PROP_HEALTH:
		if (chg->fault)
			val->intval = POWER_SUPPLY_HEALTH_OVERVOLTAGE;
		else if (chg->temp_pause)
			val->intval = chg->temp > MT6332_TEMP_HOT ? POWER_SUPPLY_HEALTH_OVERHEAT :
								    POWER_SUPPLY_HEALTH_COLD;
		else
			val->intval = POWER_SUPPLY_HEALTH_GOOD;
		break;
	case POWER_SUPPLY_PROP_TEMP:
		if (!chg->baton) {
			ret = -ENODATA;
			break;
		}
		val->intval = chg->temp;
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
	int ret;

	if (psp != POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT)
		return -EINVAL;
	if (val->intval < mt6332_ich_to_ua(0) || val->intval > MT6332_ICH_MAX_UA)
		return -EINVAL;

	mutex_lock(&chg->lock);
	ret = mt6332_set_current(chg, val->intval);
	mutex_unlock(&chg->lock);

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
	POWER_SUPPLY_PROP_USB_TYPE,
	POWER_SUPPLY_PROP_TEMP,
	POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT,
	POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT_MAX,
	POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE,
};

static const struct power_supply_desc mt6332_charger_desc = {
	.name = "mt6332-charger",
	.type = POWER_SUPPLY_TYPE_USB,
	.usb_types = BIT(POWER_SUPPLY_USB_TYPE_UNKNOWN) | BIT(POWER_SUPPLY_USB_TYPE_SDP) |
		     BIT(POWER_SUPPLY_USB_TYPE_DCP) | BIT(POWER_SUPPLY_USB_TYPE_CDP),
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
	unsigned int ich = 0, cv = 0, cid = 0;
	struct device_node *np;
	int irq, ret;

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

	/* the USB PHY's U2 port for the type detection (optional) */
	np = of_parse_phandle(pdev->dev.of_node, "mediatek,usb-phy", 0);
	if (np) {
		regmap_read(chg->regmap, MT6332_SWCID, &cid);
		if (cid > 0x3210)
			chg->u2phy = of_iomap(np, 0);
		else
			dev_warn(&pdev->dev, "MT6332 %#x: no type detection (E1 values unknown)\n",
				 cid);
		of_node_put(np);
	}

	/* the battery NTC (optional; deferred until the AUXADC is there) */
	chg->baton = devm_iio_channel_get(&pdev->dev, "baton");
	if (IS_ERR(chg->baton)) {
		if (PTR_ERR(chg->baton) == -EPROBE_DEFER)
			return -EPROBE_DEFER;
		chg->baton = NULL;
	} else if (device_property_read_u32(&pdev->dev, "mediatek,ntc-pullup-ohms",
					    &chg->ntc_pullup_ohm) ||
		   device_property_read_u32(&pdev->dev, "mediatek,ntc-pullup-microvolt",
					    &chg->ntc_pullup_uv)) {
		dev_warn(&pdev->dev, "NTC channel without its pull-up: no battery temperature\n");
		chg->baton = NULL;
	} else if (!mt6332_battery_temp(chg, &chg->temp)) {
		dev_info(&pdev->dev, "battery at %d.%d C\n", chg->temp / 10, abs(chg->temp % 10));
	}

	cfg.drv_data = chg;
	cfg.fwnode = dev_fwnode(&pdev->dev);
	chg->psy = devm_power_supply_register(&pdev->dev, &mt6332_charger_desc, &cfg);
	if (IS_ERR(chg->psy))
		return dev_err_probe(&pdev->dev, PTR_ERR(chg->psy),
				     "failed to register the power supply\n");

	regmap_read(chg->regmap, MT6332_CHR_CON10, &ich);
	regmap_read(chg->regmap, MT6332_CHR_CON11, &cv);
	dev_info(&pdev->dev, "charger %s; as the bootloader left it: %d mA, %d mV\n",
		 chg->online ? "plugged in" : "unplugged",
		 mt6332_ich_to_ua(ich & MT6332_RG_ICH_SEL) / 1000,
		 (int)(4600000 - (cv & MT6332_RG_CV_SEL) * 50000) / 1000);

	device_init_wakeup(&pdev->dev, true);
	if (chg->online) {
		pm_stay_awake(&pdev->dev);
		mutex_lock(&chg->lock);
		mt6332_charger_plugged(chg);
		mutex_unlock(&chg->lock);
	}

	ret = devm_delayed_work_autocancel(&pdev->dev, &chg->work, mt6332_charger_poll);
	if (ret)
		return ret;

	/* plug changes at once (else the 5 s poll alone) */
	irq = platform_get_irq_byname_optional(pdev, "chrdet");
	if (irq > 0) {
		ret = devm_request_threaded_irq(&pdev->dev, irq, NULL, mt6332_charger_chrdet_irq,
						IRQF_ONESHOT, "mt6332-charger", chg);
		if (ret)
			dev_warn(&pdev->dev, "no CHRDET interrupt: %d\n", ret);
	}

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
