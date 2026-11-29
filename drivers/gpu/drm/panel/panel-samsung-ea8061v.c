// SPDX-License-Identifier: GPL-2.0
/*
 * Samsung EA8061V AMOLED panel (720x1280, MIPI DSI video mode), as in the Galaxy S5 mini
 * (SM-G800F; Samsung Display "SDC_300297", ID 30 02 97).
 *
 * The command sequences follow the downstream driver (LineageOS 14.1, kernel/samsung/kminilte:
 * drivers/video/backlight/ea8061v_mipi_lcd.c, ea8061v_param.h). Downstream computes gamma, AID and
 * ELVSS per brightness level from the panel's calibration ("dynamic AID"); this first version
 * sends one level, 183 cd/m2 (downstream's default), with the gamma values downstream computed for
 * this panel (rev. E, ID byte 0x97) and printed through its gamma_table attribute.
 */

#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/regulator/consumer.h>

#include <drm/drm_mipi_dsi.h>
#include <drm/drm_modes.h>
#include <drm/drm_panel.h>
#include <drm/drm_probe_helper.h>

struct ea8061v {
	struct drm_panel panel;
	struct mipi_dsi_device *dsi;
	struct regulator_bulk_data supplies[2];
	struct gpio_desc *reset_gpio;
};

static inline struct ea8061v *to_ea8061v(struct drm_panel *panel)
{
	return container_of(panel, struct ea8061v, panel);
}

/* 720x1280, HFP/HBP/HSYNC 5, VFP 14, VBP 8, VSYNC 2: 57.5 MHz, 60 Hz (downstream board file) */
static const struct drm_display_mode ea8061v_mode = {
	.clock = 735 * 1304 * 60 / 1000,
	.hdisplay = 720,
	.hsync_start = 720 + 5,
	.hsync_end = 720 + 5 + 5,
	.htotal = 720 + 5 + 5 + 5,
	.vdisplay = 1280,
	.vsync_start = 1280 + 14,
	.vsync_end = 1280 + 14 + 2,
	.vtotal = 1280 + 14 + 2 + 8,
	.width_mm = 56,
	.height_mm = 99,
	.type = DRM_MODE_TYPE_DRIVER | DRM_MODE_TYPE_PREFERRED,
};

/* downstream's arrays as they are: 3 bytes or more go out as DCS long writes */
static const u8 seq_level2_unlock[] = { 0xf0, 0x5a, 0x5a };
static const u8 seq_mtp_unlock[] = { 0xf1, 0x5a, 0x5a };
static const u8 seq_mtp_lock[] = { 0xf1, 0xa5, 0xa5 };
static const u8 seq_level3_unlock[] = { 0xfc, 0x5a, 0x5a };
static const u8 seq_level3_lock[] = { 0xfc, 0xa5, 0xa5 };
static const u8 seq_dcdc_set[] = { 0xb8, 0x19, 0x10 };
static const u8 seq_source_control[] = { 0xba, 0x57, 0x00 };
static const u8 seq_global_para_12th[] = { 0xb0, 0x0b, 0x00 };
static const u8 seq_err_fg_output_set1[] = { 0xd2, 0x00, 0x85 };
static const u8 seq_global_para_6th[] = { 0xb0, 0x05, 0x00 };
static const u8 seq_err_fg_output_set2[] = { 0xfe, 0x0c, 0x00 };
static const u8 seq_dsi_err_out[] = { 0xcb, 0x70, 0x00 };
static const u8 seq_gamma_update[] = { 0xf7, 0x01, 0x00 };
static const u8 seq_acl_opr_16frame[] = { 0xb5, 0x21 };
static const u8 seq_acl_off[] = { 0x55, 0x00, 0x00 };
static const u8 seq_sleep_out[] = { 0x11, 0x00, 0x00 };
static const u8 seq_sleep_in[] = { 0x10, 0x00, 0x00 };
static const u8 seq_display_on[] = { 0x29, 0x00, 0x00 };
static const u8 seq_display_off[] = { 0x28, 0x00, 0x00 };

/* 183 cd/m2: gamma (downstream's computed table, level 53), AID (aor_cmd_RevE[53]), ELVSS (RevE) */
static const u8 seq_gamma_183[] = {
	0xca, 0x00, 0xe6, 0x00, 0xe9, 0x00, 0xde, 0x84, 0x84, 0x85, 0x83, 0x83,
	0x83, 0x82, 0x82, 0x82, 0x81, 0x83, 0x82, 0x7f, 0x82, 0x81, 0x7e, 0x81,
	0x80, 0x8a, 0x8b, 0x89, 0x88, 0x85, 0x8f, 0x00, 0x00,
};
static const u8 seq_aid_183[] = { 0xb2, 0x00, 0x06, 0x01, 0x6d };
static const u8 seq_elvss_183[] = { 0xb6, 0x5c, 0x8e };

#define ea8061v_write(ctx, seq) mipi_dsi_dcs_write_buffer_multi(ctx, seq, ARRAY_SIZE(seq))

static void ea8061v_brightness(struct mipi_dsi_multi_context *ctx)
{
	ea8061v_write(ctx, seq_mtp_unlock);
	ea8061v_write(ctx, seq_gamma_183);
	ea8061v_write(ctx, seq_aid_183);
	ea8061v_write(ctx, seq_elvss_183);
	ea8061v_write(ctx, seq_acl_opr_16frame);
	ea8061v_write(ctx, seq_acl_off);
	ea8061v_write(ctx, seq_gamma_update);
	ea8061v_write(ctx, seq_mtp_lock);
}

static int ea8061v_prepare(struct drm_panel *panel)
{
	struct ea8061v *ea = to_ea8061v(panel);
	struct mipi_dsi_multi_context ctx = { .dsi = ea->dsi };
	int ret;

	ret = regulator_bulk_enable(ARRAY_SIZE(ea->supplies), ea->supplies);
	if (ret)
		return ret;
	msleep(10);

	/* downstream reset_lcd(): high, 5 ms low, high; then its reset and power-on delays */
	gpiod_set_value_cansleep(ea->reset_gpio, 0);
	usleep_range(5000, 6000);
	gpiod_set_value_cansleep(ea->reset_gpio, 1);
	usleep_range(5000, 6000);
	gpiod_set_value_cansleep(ea->reset_gpio, 0);
	msleep(10);

	/* downstream ea8061v_ldi_init() */
	ea8061v_write(&ctx, seq_level2_unlock);
	ea8061v_write(&ctx, seq_dcdc_set);
	ea8061v_write(&ctx, seq_source_control);
	ea8061v_write(&ctx, seq_level3_unlock);
	ea8061v_write(&ctx, seq_global_para_12th);
	ea8061v_write(&ctx, seq_err_fg_output_set1);
	ea8061v_write(&ctx, seq_global_para_6th);
	ea8061v_write(&ctx, seq_err_fg_output_set2);
	ea8061v_write(&ctx, seq_dsi_err_out);
	ea8061v_write(&ctx, seq_level3_lock);
	ea8061v_brightness(&ctx);
	ea8061v_write(&ctx, seq_sleep_out);
	mipi_dsi_msleep(&ctx, 120);

	if (ctx.accum_err) {
		gpiod_set_value_cansleep(ea->reset_gpio, 1);
		regulator_bulk_disable(ARRAY_SIZE(ea->supplies), ea->supplies);
	}

	return ctx.accum_err;
}

static int ea8061v_enable(struct drm_panel *panel)
{
	struct ea8061v *ea = to_ea8061v(panel);
	struct mipi_dsi_multi_context ctx = { .dsi = ea->dsi };

	ea8061v_write(&ctx, seq_display_on);

	return ctx.accum_err;
}

static int ea8061v_disable(struct drm_panel *panel)
{
	struct ea8061v *ea = to_ea8061v(panel);
	struct mipi_dsi_multi_context ctx = { .dsi = ea->dsi };

	ea8061v_write(&ctx, seq_display_off);
	mipi_dsi_msleep(&ctx, 35);

	return ctx.accum_err;
}

static int ea8061v_unprepare(struct drm_panel *panel)
{
	struct ea8061v *ea = to_ea8061v(panel);
	struct mipi_dsi_multi_context ctx = { .dsi = ea->dsi };

	ea8061v_write(&ctx, seq_sleep_in);
	mipi_dsi_msleep(&ctx, 120);

	gpiod_set_value_cansleep(ea->reset_gpio, 1);
	regulator_bulk_disable(ARRAY_SIZE(ea->supplies), ea->supplies);

	return 0;
}

static int ea8061v_get_modes(struct drm_panel *panel, struct drm_connector *connector)
{
	return drm_connector_helper_get_modes_fixed(connector, &ea8061v_mode);
}

static const struct drm_panel_funcs ea8061v_funcs = {
	.prepare = ea8061v_prepare,
	.enable = ea8061v_enable,
	.disable = ea8061v_disable,
	.unprepare = ea8061v_unprepare,
	.get_modes = ea8061v_get_modes,
};

static int ea8061v_probe(struct mipi_dsi_device *dsi)
{
	struct device *dev = &dsi->dev;
	struct ea8061v *ea;
	int ret;

	ea = devm_drm_panel_alloc(dev, struct ea8061v, panel, &ea8061v_funcs,
				  DRM_MODE_CONNECTOR_DSI);
	if (IS_ERR(ea))
		return PTR_ERR(ea);

	ea->dsi = dsi;
	mipi_dsi_set_drvdata(dsi, ea);

	/* downstream: 4 lanes, burst, RGB888, EOT off; its live DSIM CONFIG has the HFP mode bit set */
	dsi->lanes = 4;
	dsi->format = MIPI_DSI_FMT_RGB888;
	dsi->mode_flags = MIPI_DSI_MODE_VIDEO | MIPI_DSI_MODE_VIDEO_BURST |
			  MIPI_DSI_MODE_VIDEO_SYNC_PULSE | MIPI_DSI_MODE_VIDEO_NO_HFP |
			  MIPI_DSI_MODE_NO_EOT_PACKET;

	ea->supplies[0].supply = "vdd";	/* VLCD_1.8V */
	ea->supplies[1].supply = "vci";	/* VLCD_3.0V */
	ret = devm_regulator_bulk_get(dev, ARRAY_SIZE(ea->supplies), ea->supplies);
	if (ret)
		return dev_err_probe(dev, ret, "failed to get regulators\n");

	/* active low: asserted (1) holds the panel in reset */
	ea->reset_gpio = devm_gpiod_get(dev, "reset", GPIOD_ASIS);
	if (IS_ERR(ea->reset_gpio))
		return dev_err_probe(dev, PTR_ERR(ea->reset_gpio), "failed to get reset GPIO\n");

	ea->panel.prepare_prev_first = true;

	drm_panel_add(&ea->panel);

	ret = mipi_dsi_attach(dsi);
	if (ret) {
		drm_panel_remove(&ea->panel);
		return dev_err_probe(dev, ret, "failed to attach to DSI host\n");
	}

	return 0;
}

static void ea8061v_remove(struct mipi_dsi_device *dsi)
{
	struct ea8061v *ea = mipi_dsi_get_drvdata(dsi);

	mipi_dsi_detach(dsi);
	drm_panel_remove(&ea->panel);
}

static const struct of_device_id ea8061v_of_match[] = {
	{ .compatible = "samsung,ea8061v" },
	{ }
};
MODULE_DEVICE_TABLE(of, ea8061v_of_match);

static struct mipi_dsi_driver ea8061v_driver = {
	.probe = ea8061v_probe,
	.remove = ea8061v_remove,
	.driver = {
		.name = "panel-samsung-ea8061v",
		.of_match_table = ea8061v_of_match,
	},
};
module_mipi_dsi_driver(ea8061v_driver);

MODULE_DESCRIPTION("Samsung EA8061V AMOLED panel (Galaxy S5 mini)");
MODULE_LICENSE("GPL");
