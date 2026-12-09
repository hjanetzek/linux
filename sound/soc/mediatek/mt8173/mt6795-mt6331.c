// SPDX-License-Identifier: GPL-2.0-only
/*
 * MT6795 machine driver: the AFE (MT8173 type) with the MT6331 PMIC codec on its ADDA link,
 * an optional speaker amplifier on the codec's line-out (Xiaomi Redmi Note 2: AW8736-type,
 * pulse-count mode via a GPIO) and an optional headphone jack switch on a GPIO (hp-det-gpios:
 * the "Headphones Jack" control and input event; userspace (UCM) switches the outputs).
 */

#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <sound/jack.h>
#include <sound/soc.h>

static const struct snd_soc_dapm_widget mt6795_mt6331_widgets[] = {
	SND_SOC_DAPM_SPK("Speaker", NULL),
	SND_SOC_DAPM_HP("Headphones", NULL),
};

static const struct snd_soc_dapm_route mt6795_mt6331_routes[] = {
	{ "Headphones", NULL, "HPL" },
	{ "Headphones", NULL, "HPR" },
};

static const struct snd_soc_dapm_route mt6795_mt6331_amp_routes[] = {
	{ "Speaker Amp IN", NULL, "LINEOUT" },
	{ "Speaker", NULL, "Speaker Amp OUT" },
};

static const struct snd_soc_dapm_route mt6795_mt6331_noamp_routes[] = {
	{ "Speaker", NULL, "LINEOUT" },
};

static const struct snd_kcontrol_new mt6795_mt6331_controls[] = {
	SOC_DAPM_PIN_SWITCH("Speaker"),
	SOC_DAPM_PIN_SWITCH("Headphones"),
};

SND_SOC_DAILINK_DEFS(playback,
	DAILINK_COMP_ARRAY(COMP_CPU("DL1")),
	DAILINK_COMP_ARRAY(COMP_DUMMY()),
	DAILINK_COMP_ARRAY(COMP_EMPTY()));

SND_SOC_DAILINK_DEFS(capture,
	DAILINK_COMP_ARRAY(COMP_CPU("VUL")),
	DAILINK_COMP_ARRAY(COMP_DUMMY()),
	DAILINK_COMP_ARRAY(COMP_EMPTY()));

SND_SOC_DAILINK_DEFS(adda,
	DAILINK_COMP_ARRAY(COMP_CPU("ADDA")),
	DAILINK_COMP_ARRAY(COMP_CODEC(NULL, "mt6331-snd-codec-aif1")),
	DAILINK_COMP_ARRAY(COMP_EMPTY()));

static struct snd_soc_dai_link mt6795_mt6331_dais[] = {
	/* front ends */
	{
		.name = "Playback",
		.stream_name = "Playback",
		.trigger = { SND_SOC_DPCM_TRIGGER_POST, SND_SOC_DPCM_TRIGGER_POST },
		.dynamic = 1,
		.playback_only = 1,
		SND_SOC_DAILINK_REG(playback),
	},
	{
		.name = "Capture",
		.stream_name = "Capture",
		.trigger = { SND_SOC_DPCM_TRIGGER_POST, SND_SOC_DPCM_TRIGGER_POST },
		.dynamic = 1,
		.capture_only = 1,
		SND_SOC_DAILINK_REG(capture),
	},
	/* back end */
	{
		.name = "Codec",
		.no_pcm = 1,
		SND_SOC_DAILINK_REG(adda),
	},
};

static struct snd_soc_jack mt6795_mt6331_hp_jack;
static struct snd_soc_jack_gpio mt6795_mt6331_hp_gpio = {
	.name = "hp-det",		/* hp-det-gpios */
	.report = SND_JACK_HEADPHONE,
	.debounce_time = 150,
};

static int mt6795_mt6331_late_probe(struct snd_soc_card *card)
{
	int ret;

	if (!of_property_present(card->dev->of_node, "hp-det-gpios"))
		return 0;

	ret = snd_soc_card_jack_new(card, "Headphones Jack", SND_JACK_HEADPHONE,
				    &mt6795_mt6331_hp_jack);
	if (ret)
		return ret;

	mt6795_mt6331_hp_gpio.gpiod_dev = card->dev;
	return snd_soc_jack_add_gpiods(card->dev, &mt6795_mt6331_hp_jack, 1,
				       &mt6795_mt6331_hp_gpio);
}

static struct snd_soc_aux_dev mt6795_mt6331_amp;
static struct snd_soc_codec_conf mt6795_mt6331_amp_conf = {
	.name_prefix = "Speaker Amp",
};

static struct snd_soc_card mt6795_mt6331_card = {
	.name = "mt6795-mt6331",
	.owner = THIS_MODULE,
	.dai_link = mt6795_mt6331_dais,
	.num_links = ARRAY_SIZE(mt6795_mt6331_dais),
	.controls = mt6795_mt6331_controls,
	.num_controls = ARRAY_SIZE(mt6795_mt6331_controls),
	.dapm_widgets = mt6795_mt6331_widgets,
	.num_dapm_widgets = ARRAY_SIZE(mt6795_mt6331_widgets),
	.dapm_routes = mt6795_mt6331_routes,
	.num_dapm_routes = ARRAY_SIZE(mt6795_mt6331_routes),
	.late_probe = mt6795_mt6331_late_probe,
};

static int mt6795_mt6331_dev_probe(struct platform_device *pdev)
{
	struct snd_soc_card *card = &mt6795_mt6331_card;
	struct device *dev = &pdev->dev;
	struct device_node *platform_node, *codec_node, *amp_node;
	struct snd_soc_dai_link *dai_link;
	int i, ret;

	platform_node = of_parse_phandle(dev->of_node, "mediatek,platform", 0);
	if (!platform_node)
		return dev_err_probe(dev, -EINVAL, "property 'mediatek,platform' missing\n");

	codec_node = of_parse_phandle(dev->of_node, "mediatek,audio-codec", 0);
	if (!codec_node) {
		of_node_put(platform_node);
		return dev_err_probe(dev, -EINVAL, "property 'mediatek,audio-codec' missing\n");
	}

	for_each_card_prelinks(card, i, dai_link) {
		if (!dai_link->platforms->name)
			dai_link->platforms->of_node = platform_node;
		if (dai_link->num_codecs && !dai_link->codecs->name &&
		    dai_link->codecs->dai_name &&
		    !strcmp(dai_link->codecs->dai_name, "mt6331-snd-codec-aif1"))
			dai_link->codecs->of_node = codec_node;
	}

	amp_node = of_parse_phandle(dev->of_node, "mediatek,speaker-amplifier", 0);
	if (amp_node) {
		mt6795_mt6331_amp.dlc.of_node = amp_node;
		mt6795_mt6331_amp_conf.dlc.of_node = amp_node;
		card->aux_dev = &mt6795_mt6331_amp;
		card->num_aux_devs = 1;
		card->codec_conf = &mt6795_mt6331_amp_conf;
		card->num_configs = 1;
		card->of_dapm_routes = mt6795_mt6331_amp_routes;
		card->num_of_dapm_routes = ARRAY_SIZE(mt6795_mt6331_amp_routes);
	} else {
		card->of_dapm_routes = mt6795_mt6331_noamp_routes;
		card->num_of_dapm_routes = ARRAY_SIZE(mt6795_mt6331_noamp_routes);
	}

	card->dev = dev;
	ret = devm_snd_soc_register_card(dev, card);

	of_node_put(platform_node);
	of_node_put(codec_node);
	of_node_put(amp_node);
	return ret;
}

static const struct of_device_id mt6795_mt6331_dt_match[] = {
	{ .compatible = "mediatek,mt6795-mt6331-sound" },
	{ }
};
MODULE_DEVICE_TABLE(of, mt6795_mt6331_dt_match);

static struct platform_driver mt6795_mt6331_driver = {
	.driver = {
		.name = "mt6795-mt6331",
		.of_match_table = mt6795_mt6331_dt_match,
		.pm = &snd_soc_pm_ops,
	},
	.probe = mt6795_mt6331_dev_probe,
};
module_platform_driver(mt6795_mt6331_driver);

MODULE_DESCRIPTION("MT6795 ALSA SoC machine driver with the MT6331 codec");
MODULE_LICENSE("GPL");
