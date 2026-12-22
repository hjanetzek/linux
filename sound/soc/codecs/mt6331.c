// SPDX-License-Identifier: GPL-2.0-only
/*
 * MT6331 audio codec (the analog audio part of the MT6331 PMIC, MT6795 phones)
 *
 * Playback: the DAC behind the MT6795 AFE's ADDA link, a line-out buffer (LOL/LOR, to an external
 * speaker amplifier on the Redmi Note 2) and the headphone buffers (HPL/HPR). The register
 * sequences come from MediaTek's MT6795 kernel (mt_soc_codec_63xx.c: TurnOnDacPower,
 * Speaker_Amp_Change, Audio_Amp_Change), checked against register dumps of a running system.
 */

#include <linux/delay.h>
#include <linux/mfd/mt6397/core.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>

#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>
#include <sound/soc.h>
#include <sound/tlv.h>

/* top */
#define MT6331_TOP_CKPDN_CON0_SET	0x013a
#define MT6331_TOP_CKPDN_CON0_CLR	0x013c
#define MT6331_TOP_CLKSQ		0x015a

/* analog */
#define MT6331_ZCD_CON0			0x0400
#define MT6331_ZCD_CON1			0x0402	/* line-out gain */
#define MT6331_ZCD_CON2			0x0404	/* headphone gain */
#define MT6331_ZCD_CON3			0x0406	/* voice (handset) gain */
#define MT6331_AUDDAC_CFG0		0x0662
#define MT6331_AUDBUF_CFG0		0x0664
#define MT6331_AUDBUF_CFG1		0x0666
#define MT6331_AUDBUF_CFG2		0x0668
#define MT6331_AUDBUF_CFG4		0x066c
#define MT6331_AUDBUF_CFG5		0x066e
#define MT6331_AUDBUF_CFG6		0x0670
#define MT6331_AUDBUF_CFG7		0x0672
#define MT6331_IBIASDIST_CFG0		0x0676
#define MT6331_AUDCLKGEN_CFG0		0x0678
#define MT6331_AUDNVREGGLB_CFG0		0x0680
#define MT6331_AUDLDO_NVREG_CFG0	0x06aa
#define MT6331_AUDLDO_NVREG_CFG1	0x06ac
#define MT6331_AUDLDO_NVREG_CFG2	0x06ae
#define MT6331_AUDPREAMP_CFG0		0x0686
#define MT6331_AUDPREAMP_CFG1		0x0688
#define MT6331_AUDADC_CFG0		0x068c
#define MT6331_AUDMICBIAS_CFG0		0x069c
#define MT6331_AUDMICBIAS_CFG1		0x069e
#define MT6331_AUDPREAMPGAIN_CFG0	0x06a2

/* digital (the codec side of the ADDA link) */
#define MT6331_AFE_UL_DL_CON0		0x2000
#define MT6331_AFE_DL_SRC2_CON0_H	0x2002
#define MT6331_AFE_DL_SRC2_CON0_L	0x2004
#define MT6331_AFE_DL_SDM_CON1		0x2008
#define MT6331_AFE_UL_SRC0_CON0_H	0x200a
#define MT6331_AFE_UL_SRC0_CON0_L	0x200c
#define MT6331_PMIC_AFE_TOP_CON0	0x2012
#define MT6331_AFE_AUDIO_TOP_CON0	0x2014
#define MT6331_AFUNC_AUD_CON0		0x201c
#define MT6331_AFUNC_AUD_CON2		0x2020
#define MT6331_AFE_DL_DC_COMP_CFG0	0x2032
#define MT6331_AFE_DL_DC_COMP_CFG1	0x2034
#define MT6331_AFE_DL_DC_COMP_CFG2	0x2036
#define MT6331_AFE_PMIC_NEWIF_CFG0	0x2038
#define MT6331_AFE_PMIC_NEWIF_CFG2	0x203c
#define MT6331_AFE_ADDA2_UL_SRC_CON0_H	0x2044
#define MT6331_AFE_ADDA2_UL_SRC_CON0_L	0x2046
#define MT6331_AFE_ADDA2_UL_SRC_CON1_L	0x204a
#define MT6331_AFE_MIC_ARRAY_CFG	0x2056
#define MT6331_AFE_CLASSH_CFG(n)	(0x208a + 2 * (n))

struct mt6331_priv {
	struct device *dev;
	struct regmap *regmap;
	unsigned int dl_rate;
	unsigned int ul_rate;
	int common_users;	/* DL and UL: clocks, regulators, the digital interface */
	bool hp_on;
	bool lo_on;
	/* gain indices (0: +8 dB ... 18: -10 dB), left and right */
	unsigned int lo_gain[2];
	unsigned int hp_gain[2];
};

#define MT6331_GAIN_MAX		18	/* -10 dB */
#define MT6331_GAIN_0DB		8

static unsigned int mt6331_gain_reg(const unsigned int gain[2])
{
	return gain[1] << 7 | gain[0];
}

struct mt6331_reg_val {
	u16 reg;
	u16 val;
};

static void mt6331_write_seq(struct mt6331_priv *priv, const struct mt6331_reg_val *seq,
			     int n)
{
	int i;

	for (i = 0; i < n; i++)
		regmap_write(priv->regmap, seq[i].reg, seq[i].val);
}

/* class AB: the line-out (OpenClassAB) */
static const struct mt6331_reg_val mt6331_class_ab[] = {
	{ MT6331_AFE_CLASSH_CFG(7), 0x8909 }, { MT6331_AFE_CLASSH_CFG(8), 0x0909 },
	{ MT6331_AFE_CLASSH_CFG(9), 0x1309 }, { MT6331_AFE_CLASSH_CFG(10), 0x0909 },
	{ MT6331_AFE_CLASSH_CFG(11), 0x0915 }, { MT6331_AFE_CLASSH_CFG(12), 0x1414 },
	{ MT6331_AFE_CLASSH_CFG(13), 0x1414 }, { MT6331_AFE_CLASSH_CFG(14), 0x009c },
	{ MT6331_AFE_CLASSH_CFG(26), 0x9313 }, { MT6331_AFE_CLASSH_CFG(27), 0x1313 },
	{ MT6331_AFE_CLASSH_CFG(28), 0x1315 }, { MT6331_AFE_CLASSH_CFG(29), 0x1515 },
	{ MT6331_AFE_CLASSH_CFG(30), 0x1515 }, { MT6331_AFE_CLASSH_CFG(1), 0x0024 },
	{ MT6331_AFE_CLASSH_CFG(2), 0x2f90 }, { MT6331_AFE_CLASSH_CFG(3), 0x1104 },
	{ MT6331_AFE_CLASSH_CFG(4), 0x2412 }, { MT6331_AFE_CLASSH_CFG(5), 0x0201 },
	{ MT6331_AFE_CLASSH_CFG(6), 0x2800 }, { MT6331_AFE_CLASSH_CFG(21), 0xa108 },
	{ MT6331_AFE_CLASSH_CFG(22), 0x06db }, { MT6331_AFE_CLASSH_CFG(23), 0x0bd6 },
	{ MT6331_AFE_CLASSH_CFG(24), 0x1492 }, { MT6331_AFE_CLASSH_CFG(25), 0x1740 },
	{ MT6331_AFE_CLASSH_CFG(0), 0xd419 }, { MT6331_AFE_CLASSH_CFG(1), 0x0021 },
};

/* class H: the headphones (OpenClassH, without the two final CFG0 writes) */
static const struct mt6331_reg_val mt6331_class_h[] = {
	{ MT6331_AFE_CLASSH_CFG(7), 0xad2d }, { MT6331_AFE_CLASSH_CFG(8), 0x1313 },
	{ MT6331_AFE_CLASSH_CFG(9), 0x132d }, { MT6331_AFE_CLASSH_CFG(10), 0x2d13 },
	{ MT6331_AFE_CLASSH_CFG(11), 0x1315 }, { MT6331_AFE_CLASSH_CFG(12), 0x6464 },
	{ MT6331_AFE_CLASSH_CFG(13), 0x2a2a }, { MT6331_AFE_CLASSH_CFG(14), 0x009c },
	{ MT6331_AFE_CLASSH_CFG(26), 0x9313 }, { MT6331_AFE_CLASSH_CFG(27), 0x1313 },
	{ MT6331_AFE_CLASSH_CFG(28), 0x1315 }, { MT6331_AFE_CLASSH_CFG(29), 0x1515 },
	{ MT6331_AFE_CLASSH_CFG(30), 0x1515 }, { MT6331_AFE_CLASSH_CFG(1), 0xbf04 },
	{ MT6331_AFE_CLASSH_CFG(2), 0x5fbf }, { MT6331_AFE_CLASSH_CFG(3), 0x1104 },
	{ MT6331_AFE_CLASSH_CFG(4), 0x2412 }, { MT6331_AFE_CLASSH_CFG(5), 0x0201 },
	{ MT6331_AFE_CLASSH_CFG(6), 0x2800 }, { MT6331_AFE_CLASSH_CFG(14), 0x009c },
	{ MT6331_AFE_CLASSH_CFG(21), 0x2108 }, { MT6331_AFE_CLASSH_CFG(22), 0x06db },
	{ MT6331_AFE_CLASSH_CFG(23), 0xffff }, { MT6331_AFE_CLASSH_CFG(24), 0x0bd6 },
	{ MT6331_AFE_CLASSH_CFG(25), 0x1740 },
};

static unsigned int mt6331_dl_rate_index(unsigned int rate)
{
	static const unsigned int rates[] = {
		8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000,
	};
	int i;

	for (i = 0; i < ARRAY_SIZE(rates); i++)
		if (rates[i] == rate)
			return i;
	return 8;
}

static void mt6331_dc_compensation(struct mt6331_priv *priv, bool enable)
{
	/* untrimmed: no offset (downstream measures one with its trim hardware) */
	if (enable) {
		regmap_write(priv->regmap, MT6331_AFE_DL_DC_COMP_CFG1, 0);
		regmap_write(priv->regmap, MT6331_AFE_DL_DC_COMP_CFG0, 0);
	}
	regmap_update_bits(priv->regmap, MT6331_AFE_DL_DC_COMP_CFG2, 0x1, enable);
}

/* shared by the downlink and the uplink (under the DAPM mutex) */
static void mt6331_common_get(struct mt6331_priv *priv)
{
	struct regmap *map = priv->regmap;

	if (priv->common_users++)
		return;
	regmap_update_bits(map, MT6331_TOP_CLKSQ, 0x1, 0x1);
	regmap_write(map, MT6331_TOP_CKPDN_CON0_CLR, 0x3000);
	regmap_write(map, MT6331_AUDNVREGGLB_CFG0, 0x0000);
	regmap_write(map, MT6331_PMIC_AFE_TOP_CON0, 0x0000);	/* not the sine generator */
	regmap_write(map, MT6331_AFE_UL_DL_CON0, 0x0001);
}

static void mt6331_common_put(struct mt6331_priv *priv)
{
	struct regmap *map = priv->regmap;

	if (--priv->common_users)
		return;
	regmap_write(map, MT6331_AFE_UL_DL_CON0, 0x0000);
	udelay(250);
	regmap_update_bits(map, MT6331_TOP_CLKSQ, 0x1, 0x0);
	regmap_write(map, MT6331_TOP_CKPDN_CON0_SET, 0x3000);
	regmap_write(map, MT6331_AUDNVREGGLB_CFG0, 0x0001);
}

/* TurnOnDacPower / TurnOffDacPower: clocks, regulators and the digital downlink */
static int mt6331_dl_power_event(struct snd_soc_dapm_widget *w,
				 struct snd_kcontrol *kcontrol, int event)
{
	struct snd_soc_component *cmpnt = snd_soc_dapm_to_component(w->dapm);
	struct mt6331_priv *priv = snd_soc_component_get_drvdata(cmpnt);
	struct regmap *map = priv->regmap;
	unsigned int fs = mt6331_dl_rate_index(priv->dl_rate);

	switch (event) {
	case SND_SOC_DAPM_PRE_PMU:
		mt6331_common_get(priv);
		regmap_update_bits(map, MT6331_AFE_AUDIO_TOP_CON0, 0x0040, 0);	/* DL power */
		regmap_write(map, MT6331_AFUNC_AUD_CON2, 0x0006);
		regmap_write(map, MT6331_AFUNC_AUD_CON0, 0xc3a1);	/* SDM FIFO clock */
		regmap_write(map, MT6331_AFUNC_AUD_CON2, 0x0003);	/* SDM on */
		regmap_write(map, MT6331_AFUNC_AUD_CON2, 0x000b);	/* SDM FIFO on */
		regmap_write(map, MT6331_AFE_DL_SDM_CON1, 0x001e);
		regmap_write(map, MT6331_AFE_PMIC_NEWIF_CFG0, fs << 12 | 0x330);
		regmap_write(map, MT6331_AFE_DL_SRC2_CON0_H, fs << 12 | 0x330);
		regmap_write(map, MT6331_AFE_DL_SRC2_CON0_L, 0x1801);	/* unmute, DL on */
		break;
	case SND_SOC_DAPM_POST_PMD:
		regmap_write(map, MT6331_AFE_DL_SRC2_CON0_L, 0x0000);
		udelay(250);
		regmap_update_bits(map, MT6331_AFE_AUDIO_TOP_CON0, 0x0040, 0x0040);
		regmap_write(map, MT6331_AFE_CLASSH_CFG(1), 0x0024);
		regmap_write(map, MT6331_AFE_CLASSH_CFG(0), 0xd518);	/* class H off */
		regmap_write(map, MT6331_AUDLDO_NVREG_CFG0, 0x0000);
		mt6331_common_put(priv);
		break;
	}
	return 0;
}

static unsigned int mt6331_ul_rate_index(unsigned int rate)
{
	switch (rate) {
	case 8000:
		return 0;
	case 16000:
		return 1;
	case 32000:
		return 2;
	default:
		return 3;	/* 48 kHz */
	}
}

/*
 * TurnOnADcPowerACC for ADC1 and ADC2 (both microphones, ACC mode, normal power): the final
 * register values of a recording under MediaTek's kernel, in its order.
 */
static int mt6331_ul_power_event(struct snd_soc_dapm_widget *w,
				 struct snd_kcontrol *kcontrol, int event)
{
	struct snd_soc_component *cmpnt = snd_soc_dapm_to_component(w->dapm);
	struct mt6331_priv *priv = snd_soc_component_get_drvdata(cmpnt);
	struct regmap *map = priv->regmap;
	unsigned int fs = mt6331_ul_rate_index(priv->ul_rate);

	switch (event) {
	case SND_SOC_DAPM_PRE_PMU:
		regmap_update_bits(map, MT6331_AUDBUF_CFG4, 0x1, 0x0);	/* AVDD32_AUD normal */
		mt6331_common_get(priv);
		regmap_update_bits(map, MT6331_TOP_CLKSQ, 0x2, 0x2);	/* CLKSQ aux */
		regmap_write(map, MT6331_AUDADC_CFG0, 0x0400);		/* ADC clock */
		regmap_write(map, MT6331_AUDMICBIAS_CFG0, 0x0685);	/* bias 0/1, 1.9 V */
		regmap_write(map, MT6331_AUDMICBIAS_CFG1, 0x0205);
		regmap_write(map, MT6331_AUDLDO_NVREG_CFG1, 0x0007);	/* LCLDO18_ENC */
		regmap_write(map, MT6331_AUDLDO_NVREG_CFG2, 0x2277);	/* LCLDO19 ADC CH0-2 */
		regmap_write(map, MT6331_AUDPREAMPGAIN_CFG0, 0x3333);
		regmap_write(map, MT6331_AFE_ADDA2_UL_SRC_CON1_L, 0x0000);
		regmap_update_bits(map, MT6331_AFE_AUDIO_TOP_CON0, 0x003a, 0);	/* UL power */
		regmap_write(map, MT6331_AFE_MIC_ARRAY_CFG, 0x44e4);
		regmap_write(map, MT6331_AFE_PMIC_NEWIF_CFG2, 0x302f | fs << 10);
		regmap_update_bits(map, MT6331_AFE_UL_SRC0_CON0_H, 0x1f, fs << 3 | fs << 1);
		regmap_update_bits(map, MT6331_AFE_ADDA2_UL_SRC_CON0_H, 0x1f, fs << 3 | fs << 1);
		regmap_write(map, MT6331_AFE_ADDA2_UL_SRC_CON0_L, 0x0041);
		regmap_write(map, MT6331_AFE_UL_SRC0_CON0_L, 0x0041);	/* uplink on */
		regmap_write(map, MT6331_AUDPREAMP_CFG0, 0x0051);	/* PGA CH0/1 from ADC1 in */
		regmap_write(map, MT6331_AUDPREAMP_CFG1, 0x0055);	/* ADC CH0/1 from PGA */
		break;
	case SND_SOC_DAPM_POST_PMD:
		regmap_write(map, MT6331_AFE_UL_SRC0_CON0_L, 0x0000);
		regmap_write(map, MT6331_AFE_ADDA2_UL_SRC_CON0_L, 0x0000);
		regmap_write(map, MT6331_AUDPREAMP_CFG0, 0x0000);
		regmap_write(map, MT6331_AUDPREAMP_CFG1, 0x0000);
		regmap_write(map, MT6331_AUDADC_CFG0, 0x0000);
		regmap_update_bits(map, MT6331_AFE_AUDIO_TOP_CON0, 0x003a, 0x003a);
		regmap_write(map, MT6331_AFE_ADDA2_UL_SRC_CON1_L, 0xa000);
		regmap_write(map, MT6331_AUDMICBIAS_CFG0, 0x2640);	/* as idle */
		regmap_write(map, MT6331_AUDMICBIAS_CFG1, 0x2060);
		regmap_write(map, MT6331_AUDLDO_NVREG_CFG1, 0x0002);
		regmap_write(map, MT6331_AUDLDO_NVREG_CFG2, 0x2222);
		regmap_update_bits(map, MT6331_TOP_CLKSQ, 0x2, 0x0);
		mt6331_common_put(priv);
		break;
	}
	return 0;
}

/* Speaker_Amp_Change, the PMIC part */
static int mt6331_lineout_event(struct snd_soc_dapm_widget *w,
				struct snd_kcontrol *kcontrol, int event)
{
	struct snd_soc_component *cmpnt = snd_soc_dapm_to_component(w->dapm);
	struct mt6331_priv *priv = snd_soc_component_get_drvdata(cmpnt);
	struct regmap *map = priv->regmap;

	switch (event) {
	case SND_SOC_DAPM_PRE_PMU:
		mt6331_write_seq(priv, mt6331_class_ab, ARRAY_SIZE(mt6331_class_ab));
		regmap_write(map, MT6331_AUDLDO_NVREG_CFG0, 0x0028);	/* cap-less LDOs, 1.6 V */
		regmap_write(map, MT6331_AUDLDO_NVREG_CFG0, 0x0068);	/* NV regulator, -1.6 V */
		regmap_write(map, MT6331_AUDBUF_CFG5, 0x001f);		/* HP bias circuits */
		regmap_write(map, MT6331_ZCD_CON0, 0x0700);		/* ZCD off */
		regmap_write(map, MT6331_AUDBUF_CFG6, 0x00c0);
		regmap_write(map, MT6331_IBIASDIST_CFG0, 0x0092);	/* IBIST */
		regmap_write(map, MT6331_ZCD_CON1, 0x0f9f);		/* LO gain minimum */
		regmap_write(map, MT6331_AUDBUF_CFG7, 0x0102);
		regmap_write(map, MT6331_AUDCLKGEN_CFG0, 0x5501);	/* AUD_CLK */
		regmap_write(map, MT6331_AUDDAC_CFG0, 0x000f);		/* DAC */
		mt6331_dc_compensation(priv, true);
		regmap_write(map, MT6331_AUDBUF_CFG6, 0x00e8);		/* LO mux: DAC */
		regmap_write(map, MT6331_AUDBUF_CFG6, 0x00eb);		/* LOL/LOR on */
		regmap_write(map, MT6331_ZCD_CON1, mt6331_gain_reg(priv->lo_gain));
		priv->lo_on = true;
		break;
	case SND_SOC_DAPM_POST_PMD:
		priv->lo_on = false;
		regmap_write(map, MT6331_AUDBUF_CFG6, 0x00e8);
		regmap_write(map, MT6331_AUDBUF_CFG6, 0x0000);
		regmap_write(map, MT6331_AUDBUF_CFG7, 0x0900);
		if (priv->hp_on)
			break;
		regmap_write(map, MT6331_AUDDAC_CFG0, 0x0000);
		regmap_write(map, MT6331_AUDCLKGEN_CFG0, 0x5500);
		regmap_write(map, MT6331_IBIASDIST_CFG0, 0x0192);
		regmap_write(map, MT6331_AUDLDO_NVREG_CFG0, 0x0028);
		regmap_write(map, MT6331_AUDLDO_NVREG_CFG0, 0x0000);
		break;
	}
	return 0;
}

/* Audio_Amp_Change, both channels */
static int mt6331_hp_event(struct snd_soc_dapm_widget *w,
			   struct snd_kcontrol *kcontrol, int event)
{
	struct snd_soc_component *cmpnt = snd_soc_dapm_to_component(w->dapm);
	struct mt6331_priv *priv = snd_soc_component_get_drvdata(cmpnt);
	struct regmap *map = priv->regmap;

	switch (event) {
	case SND_SOC_DAPM_PRE_PMU:
		mt6331_write_seq(priv, mt6331_class_h, ARRAY_SIZE(mt6331_class_h));
		regmap_write(map, MT6331_AFE_CLASSH_CFG(0), 0xd608);
		udelay(100);
		regmap_write(map, MT6331_AFE_CLASSH_CFG(0), 0xd20d);
		udelay(100);
		regmap_write(map, MT6331_AUDLDO_NVREG_CFG0, 0x0028);
		regmap_write(map, MT6331_AUDLDO_NVREG_CFG0, 0x0068);
		regmap_write(map, MT6331_ZCD_CON0, 0x0000);
		regmap_write(map, MT6331_AUDBUF_CFG0, 0xe000);
		regmap_write(map, MT6331_AUDLDO_NVREG_CFG0, 0x8068);	/* AU_REFN short */
		regmap_write(map, MT6331_IBIASDIST_CFG0, 0x0092);
		regmap_update_bits(map, MT6331_AUDBUF_CFG5, 0x0007, 0x0007);
		regmap_write(map, MT6331_ZCD_CON2, 0x0489);		/* HP gain 0 dB first */
		regmap_write(map, MT6331_ZCD_CON3, 0x001f);		/* voice gain minimum */
		regmap_write(map, MT6331_AUDBUF_CFG1, 0x0900);
		regmap_write(map, MT6331_AUDBUF_CFG2, 0x0022);
		regmap_write(map, MT6331_AUDBUF_CFG0, 0xe001);
		regmap_write(map, MT6331_AUDBUF_CFG1, 0x0940);		/* pre-charge */
		regmap_write(map, MT6331_AUDCLKGEN_CFG0, 0x5501);
		regmap_update_bits(map, MT6331_AUDDAC_CFG0, 0x000f, 0x000f);
		udelay(100);
		regmap_write(map, MT6331_AUDBUF_CFG0, 0xe141);
		regmap_write(map, MT6331_ZCD_CON2, mt6331_gain_reg(priv->hp_gain));
		mt6331_dc_compensation(priv, true);
		udelay(100);
		regmap_write(map, MT6331_AUDBUF_CFG0, 0xe147);		/* HPL/HPR on */
		regmap_write(map, MT6331_AUDBUF_CFG0, 0xe14e);
		regmap_update_bits(map, MT6331_AUDBUF_CFG5, 0x0007, 0x0003);
		regmap_write(map, MT6331_AUDBUF_CFG1, 0x0900);
		regmap_write(map, MT6331_AUDBUF_CFG2, 0x0020);
		regmap_write(map, MT6331_AUDLDO_NVREG_CFG0, 0x0068);
		priv->hp_on = true;
		break;
	case SND_SOC_DAPM_POST_PMD:
		priv->hp_on = false;
		regmap_write(map, MT6331_AUDBUF_CFG0, 0xe148);		/* HPL/HPR off */
		regmap_update_bits(map, MT6331_AUDBUF_CFG5, 0x0003, 0x0000);
		if (priv->lo_on)
			break;
		regmap_write(map, MT6331_AUDDAC_CFG0, 0x0000);
		regmap_write(map, MT6331_AUDCLKGEN_CFG0, 0x5500);
		regmap_write(map, MT6331_IBIASDIST_CFG0, 0x0192);
		regmap_write(map, MT6331_AUDLDO_NVREG_CFG0, 0x0028);
		regmap_write(map, MT6331_AUDLDO_NVREG_CFG0, 0x0000);
		mt6331_dc_compensation(priv, false);
		break;
	}
	return 0;
}

/* volumes: kept here, written while the output is on (its power-up sequence sets the gains) */
static int mt6331_gain_get(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *cmpnt = snd_kcontrol_chip(kcontrol);
	struct mt6331_priv *priv = snd_soc_component_get_drvdata(cmpnt);
	unsigned int *gain = kcontrol->private_value ? priv->hp_gain : priv->lo_gain;

	ucontrol->value.integer.value[0] = MT6331_GAIN_MAX - gain[0];
	ucontrol->value.integer.value[1] = MT6331_GAIN_MAX - gain[1];
	return 0;
}

static int mt6331_gain_put(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *cmpnt = snd_kcontrol_chip(kcontrol);
	struct mt6331_priv *priv = snd_soc_component_get_drvdata(cmpnt);
	bool hp = kcontrol->private_value;
	unsigned int *gain = hp ? priv->hp_gain : priv->lo_gain;
	long l = ucontrol->value.integer.value[0], r = ucontrol->value.integer.value[1];
	unsigned int old0 = gain[0], old1 = gain[1];

	if (l < 0 || l > MT6331_GAIN_MAX || r < 0 || r > MT6331_GAIN_MAX)
		return -EINVAL;

	gain[0] = MT6331_GAIN_MAX - l;
	gain[1] = MT6331_GAIN_MAX - r;
	if (hp && priv->hp_on)
		regmap_update_bits(priv->regmap, MT6331_ZCD_CON2, 0xf9f, mt6331_gain_reg(gain));
	else if (!hp && priv->lo_on)
		regmap_update_bits(priv->regmap, MT6331_ZCD_CON1, 0xf9f, mt6331_gain_reg(gain));

	return gain[0] != old0 || gain[1] != old1;
}

static int mt6331_gain_info(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_info *uinfo)
{
	uinfo->type = SNDRV_CTL_ELEM_TYPE_INTEGER;
	uinfo->count = 2;
	uinfo->value.integer.min = 0;
	uinfo->value.integer.max = MT6331_GAIN_MAX;
	return 0;
}

static const DECLARE_TLV_DB_SCALE(mt6331_gain_tlv, -1000, 100, 0);

#define MT6331_GAIN_CONTROL(xname, hp) {					\
	.iface = SNDRV_CTL_ELEM_IFACE_MIXER, .name = xname,			\
	.access = SNDRV_CTL_ELEM_ACCESS_READWRITE | SNDRV_CTL_ELEM_ACCESS_TLV_READ, \
	.tlv.p = mt6331_gain_tlv, .info = mt6331_gain_info,			\
	.get = mt6331_gain_get, .put = mt6331_gain_put, .private_value = hp }

static const struct snd_kcontrol_new mt6331_controls[] = {
	MT6331_GAIN_CONTROL("Line Out Playback Volume", 0),
	MT6331_GAIN_CONTROL("Headphone Playback Volume", 1),
};

static const struct snd_kcontrol_new mt6331_lineout_switch =
	SOC_DAPM_SINGLE("Switch", SND_SOC_NOPM, 0, 1, 0);
static const struct snd_kcontrol_new mt6331_hp_switch =
	SOC_DAPM_SINGLE("Switch", SND_SOC_NOPM, 0, 1, 0);

static const struct snd_soc_dapm_widget mt6331_dapm_widgets[] = {
	SND_SOC_DAPM_AIF_IN("AIF1 RX", "AIF1 Playback", 0, SND_SOC_NOPM, 0, 0),
	SND_SOC_DAPM_SUPPLY("DL Power", SND_SOC_NOPM, 0, 0, mt6331_dl_power_event,
			    SND_SOC_DAPM_PRE_PMU | SND_SOC_DAPM_POST_PMD),
	SND_SOC_DAPM_DAC("DAC", NULL, SND_SOC_NOPM, 0, 0),

	SND_SOC_DAPM_SWITCH("Line Out", SND_SOC_NOPM, 0, 0, &mt6331_lineout_switch),
	SND_SOC_DAPM_SWITCH("Headphone", SND_SOC_NOPM, 0, 0, &mt6331_hp_switch),

	SND_SOC_DAPM_OUT_DRV_E("Line Out Driver", SND_SOC_NOPM, 0, 0, NULL, 0,
			       mt6331_lineout_event,
			       SND_SOC_DAPM_PRE_PMU | SND_SOC_DAPM_POST_PMD),
	SND_SOC_DAPM_OUT_DRV_E("HP Driver", SND_SOC_NOPM, 0, 0, NULL, 0, mt6331_hp_event,
			       SND_SOC_DAPM_PRE_PMU | SND_SOC_DAPM_POST_PMD),

	SND_SOC_DAPM_INPUT("MIC1"),
	SND_SOC_DAPM_INPUT("MIC2"),
	SND_SOC_DAPM_SUPPLY("UL Power", SND_SOC_NOPM, 0, 0, mt6331_ul_power_event,
			    SND_SOC_DAPM_PRE_PMU | SND_SOC_DAPM_POST_PMD),
	SND_SOC_DAPM_ADC("ADC", NULL, SND_SOC_NOPM, 0, 0),
	SND_SOC_DAPM_AIF_OUT("AIF1 TX", "AIF1 Capture", 0, SND_SOC_NOPM, 0, 0),

	SND_SOC_DAPM_OUTPUT("LINEOUT"),
	SND_SOC_DAPM_OUTPUT("HPL"),
	SND_SOC_DAPM_OUTPUT("HPR"),
};

static const struct snd_soc_dapm_route mt6331_dapm_routes[] = {
	{ "ADC", NULL, "MIC1" },
	{ "ADC", NULL, "MIC2" },
	{ "ADC", NULL, "UL Power" },
	{ "AIF1 TX", NULL, "ADC" },

	{ "DAC", NULL, "AIF1 RX" },
	{ "DAC", NULL, "DL Power" },

	{ "Line Out", "Switch", "DAC" },
	{ "Line Out Driver", NULL, "Line Out" },
	{ "LINEOUT", NULL, "Line Out Driver" },

	{ "Headphone", "Switch", "DAC" },
	{ "HP Driver", NULL, "Headphone" },
	{ "HPL", NULL, "HP Driver" },
	{ "HPR", NULL, "HP Driver" },
};

static int mt6331_codec_hw_params(struct snd_pcm_substream *substream,
				  struct snd_pcm_hw_params *params,
				  struct snd_soc_dai *dai)
{
	struct mt6331_priv *priv = snd_soc_component_get_drvdata(dai->component);

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK)
		priv->dl_rate = params_rate(params);
	else
		priv->ul_rate = params_rate(params);
	return 0;
}

static const struct snd_soc_dai_ops mt6331_codec_dai_ops = {
	.hw_params = mt6331_codec_hw_params,
};

static struct snd_soc_dai_driver mt6331_dai_driver[] = {
	{
		.name = "mt6331-snd-codec-aif1",
		.playback = {
			.stream_name = "AIF1 Playback",
			.channels_min = 1,
			.channels_max = 2,
			.rates = SNDRV_PCM_RATE_8000_48000,
			.formats = SNDRV_PCM_FMTBIT_S16_LE,
		},
		.capture = {
			.stream_name = "AIF1 Capture",
			.channels_min = 1,
			.channels_max = 2,
			.rates = SNDRV_PCM_RATE_8000 | SNDRV_PCM_RATE_16000 |
				 SNDRV_PCM_RATE_32000 | SNDRV_PCM_RATE_48000,
			.formats = SNDRV_PCM_FMTBIT_S16_LE,
		},
		.ops = &mt6331_codec_dai_ops,
	},
};

static const struct snd_soc_component_driver mt6331_component_driver = {
	.name = "mt6331-sound",
	.controls = mt6331_controls,
	.num_controls = ARRAY_SIZE(mt6331_controls),
	.dapm_widgets = mt6331_dapm_widgets,
	.num_dapm_widgets = ARRAY_SIZE(mt6331_dapm_widgets),
	.dapm_routes = mt6331_dapm_routes,
	.num_dapm_routes = ARRAY_SIZE(mt6331_dapm_routes),
	.endianness = 1,
};

static int mt6331_platform_driver_probe(struct platform_device *pdev)
{
	struct mt6397_chip *mt6397 = dev_get_drvdata(pdev->dev.parent);
	struct mt6331_priv *priv;

	priv = devm_kzalloc(&pdev->dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	priv->dev = &pdev->dev;
	priv->regmap = mt6397->regmap;
	priv->dl_rate = 48000;
	priv->ul_rate = 48000;
	priv->lo_gain[0] = priv->lo_gain[1] = MT6331_GAIN_0DB;
	priv->hp_gain[0] = priv->hp_gain[1] = MT6331_GAIN_0DB;
	if (IS_ERR_OR_NULL(priv->regmap))
		return -EINVAL;

	dev_set_drvdata(&pdev->dev, priv);

	return devm_snd_soc_register_component(&pdev->dev, &mt6331_component_driver,
					       mt6331_dai_driver,
					       ARRAY_SIZE(mt6331_dai_driver));
}

static const struct of_device_id mt6331_of_match[] = {
	{ .compatible = "mediatek,mt6331-sound" },
	{ }
};
MODULE_DEVICE_TABLE(of, mt6331_of_match);

static struct platform_driver mt6331_platform_driver = {
	.driver = {
		.name = "mt6331-sound",
		.of_match_table = mt6331_of_match,
	},
	.probe = mt6331_platform_driver_probe,
};
module_platform_driver(mt6331_platform_driver);

MODULE_DESCRIPTION("MT6331 audio codec driver");
MODULE_LICENSE("GPL");
