// SPDX-License-Identifier: GPL-2.0-only
/*
 * The AUXADC of the MediaTek MT6332 PMIC (MT6795 phones): the battery's voltage, the charger
 * current sense, the battery NTC (BATON), the PMIC's temperature sensor and the charger input.
 *
 * A conversion: the channel's request bit cleared and set (AUXADC_RQST0_CLR/_SET), then its
 * result register's ready bit (15) polled; 12 bits over 3.2 V, some channels behind a divider.
 * From MediaTek's MT6795 kernel (pmic_auxadc.c: PMIC_IMM_GetOneChannelValue).
 */

#include <linux/bits.h>
#include <linux/delay.h>
#include <linux/iio/iio.h>
#include <linux/mfd/mt6397/core.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>

#define MT6332_AUXADC_ADC(ch)		(0x8800 + 2 * (ch))
#define MT6332_AUXADC_READY		BIT(15)
#define MT6332_AUXADC_DATA		GENMASK(11, 0)
#define MT6332_AUXADC_RQST0_SET		0x885e
#define MT6332_AUXADC_RQST0_CLR		0x8860
#define MT6332_AUXADC_CON9		0x887a
#define MT6332_RG_VBUF_EN		BIT(7)
#define MT6332_LDO_CON2			0x8cb8
#define MT6332_RG_VBIF28_EN		BIT(10)

#define MT6332_AUXADC_FULL_MV		3200
#define MT6332_AUXADC_BITS		12

struct mt6332_auxadc {
	struct regmap *regmap;
	struct mutex lock;
};

/* the channel's divider: the input in mV is raw * div * 3200 / 4096 */
#define MT6332_CHANNEL(ch, name, div) {				\
	.type = IIO_VOLTAGE,					\
	.indexed = 1,						\
	.channel = (ch),					\
	.address = (div),					\
	.datasheet_name = (name),				\
	.extend_name = (name),					\
	.info_mask_separate = BIT(IIO_CHAN_INFO_RAW) |		\
			      BIT(IIO_CHAN_INFO_SCALE),		\
}

static const struct iio_chan_spec mt6332_auxadc_channels[] = {
	MT6332_CHANNEL(0, "batsns", 2),		/* the battery */
	MT6332_CHANNEL(1, "isense", 2),		/* the charger's current sense */
	MT6332_CHANNEL(2, "vbif", 1),
	MT6332_CHANNEL(3, "baton", 1),		/* the battery NTC (pulled up to VBIF28) */
	MT6332_CHANNEL(4, "tsense", 1),		/* the PMIC's temperature sensor */
	MT6332_CHANNEL(5, "vchrin", 10),	/* the charger input */
};

static int mt6332_auxadc_read(struct mt6332_auxadc *adc, unsigned int ch, int *val)
{
	unsigned int reg = 0;
	int i, ret;

	mutex_lock(&adc->lock);
	/* a new request: cleared, set */
	ret = regmap_write(adc->regmap, MT6332_AUXADC_RQST0_CLR, BIT(ch));
	if (!ret)
		ret = regmap_write(adc->regmap, MT6332_AUXADC_RQST0_CLR, 0);
	if (!ret)
		ret = regmap_write(adc->regmap, MT6332_AUXADC_RQST0_SET, BIT(ch));
	if (ret)
		goto out;
	udelay(10);

	ret = -ETIMEDOUT;
	for (i = 0; i < 100; i++) {
		if (regmap_read(adc->regmap, MT6332_AUXADC_ADC(ch), &reg))
			break;
		if (reg & MT6332_AUXADC_READY) {
			*val = reg & MT6332_AUXADC_DATA;
			ret = 0;
			break;
		}
		udelay(10);
	}
out:
	mutex_unlock(&adc->lock);

	return ret;
}

static int mt6332_auxadc_read_raw(struct iio_dev *indio_dev,
				  struct iio_chan_spec const *chan,
				  int *val, int *val2, long mask)
{
	struct mt6332_auxadc *adc = iio_priv(indio_dev);
	int ret;

	switch (mask) {
	case IIO_CHAN_INFO_RAW:
		ret = mt6332_auxadc_read(adc, chan->channel, val);
		return ret ? ret : IIO_VAL_INT;
	case IIO_CHAN_INFO_SCALE:
		*val = MT6332_AUXADC_FULL_MV * chan->address;
		*val2 = MT6332_AUXADC_BITS;
		return IIO_VAL_FRACTIONAL_LOG2;
	default:
		return -EINVAL;
	}
}

static const struct iio_info mt6332_auxadc_info = {
	.read_raw = mt6332_auxadc_read_raw,
};

static int mt6332_auxadc_probe(struct platform_device *pdev)
{
	struct mt6397_chip *mt6397 = dev_get_drvdata(pdev->dev.parent);
	struct iio_dev *indio_dev;
	struct mt6332_auxadc *adc;

	indio_dev = devm_iio_device_alloc(&pdev->dev, sizeof(*adc));
	if (!indio_dev)
		return -ENOMEM;

	adc = iio_priv(indio_dev);
	adc->regmap = mt6397->regmap;
	if (!adc->regmap)
		return -ENODEV;
	mutex_init(&adc->lock);

	/* the NTC's pull-up supply and the ADC's input buffer on (pmic_auxadc_init) */
	regmap_update_bits(adc->regmap, MT6332_LDO_CON2, MT6332_RG_VBIF28_EN,
			   MT6332_RG_VBIF28_EN);
	regmap_update_bits(adc->regmap, MT6332_AUXADC_CON9, MT6332_RG_VBUF_EN, MT6332_RG_VBUF_EN);

	indio_dev->name = "mt6332-auxadc";
	indio_dev->info = &mt6332_auxadc_info;
	indio_dev->modes = INDIO_DIRECT_MODE;
	indio_dev->channels = mt6332_auxadc_channels;
	indio_dev->num_channels = ARRAY_SIZE(mt6332_auxadc_channels);

	return devm_iio_device_register(&pdev->dev, indio_dev);
}

static const struct of_device_id mt6332_auxadc_of_match[] = {
	{ .compatible = "mediatek,mt6332-auxadc" },
	{ }
};
MODULE_DEVICE_TABLE(of, mt6332_auxadc_of_match);

static struct platform_driver mt6332_auxadc_driver = {
	.driver = {
		.name = "mt6332-auxadc",
		.of_match_table = mt6332_auxadc_of_match,
	},
	.probe = mt6332_auxadc_probe,
};
module_platform_driver(mt6332_auxadc_driver);

MODULE_DESCRIPTION("MediaTek MT6332 AUXADC");
MODULE_LICENSE("GPL");
