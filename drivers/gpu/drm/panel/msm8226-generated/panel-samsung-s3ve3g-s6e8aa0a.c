// SPDX-License-Identifier: GPL-2.0-only
// Samsung S6E8AA0A 720x1280 AMOLED (video mode) of the Samsung Galaxy S III Neo (s3ve3g).
// In the style of linux-mdss-dsi-panel-driver-generator's drivers, written from the vendor device
// tree (LineageOS android_kernel_samsung_msm8226, dsi-panel-s6e8aa0a-720p-video.dtsi):
// the init sequence; brightness by gamma tables (mainline panel-samsung-s6e8aa0.c, panel version 96).
//   Copyright (c) 2013, The Linux Foundation. All rights reserved.

#include <linux/backlight.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>

#include <video/mipi_display.h>

#include <drm/drm_mipi_dsi.h>
#include <drm/drm_modes.h>
#include <drm/drm_panel.h>
#include <drm/drm_probe_helper.h>

/* bring-up: leave the panel as the bootloader set it up (no reset, no init sequence) */
static bool skip_init;
module_param(skip_init, bool, 0644);
MODULE_PARM_DESC(skip_init, "Don't reset and initialize the panel (keep the bootloader's setup)");

/* bring-up: send the init sequence without power cycle and reset, logging the power mode */
static bool no_reset;
module_param(no_reset, bool, 0644);
MODULE_PARM_DESC(no_reset, "Init sequence without power cycle/reset, power mode after each command");

struct s6e8aa0a {
	struct drm_panel panel;
	struct mipi_dsi_device *dsi;
	struct gpio_desc *reset_gpio;
	struct gpio_desc *enable_gpio;
	bool on;
	bool blanked;	/* display off and sleep in through the backlight device (bl_power) */
};

#define GAMMA_LEVEL_NUM 25
#define GAMMA_TABLE_LEN 26

/*
 * Gamma tables per brightness level of mainline's panel-samsung-s6e8aa0.c for panel version 96
 * (id[1] = 0x60, as this panel reports: a2 60 90); level 24 is close to the vendor's fixed table.
 */
static const u8 s6e8aa0a_gamma_tables[GAMMA_LEVEL_NUM][GAMMA_TABLE_LEN] = {
	{
		0xfa, 0x01, 0x1f, 0x1f, 0x1f, 0xff, 0x00, 0xff,
		0xdf, 0x1f, 0xd7, 0xdc, 0xb7, 0xe1, 0xc0, 0xaf,
		0xc4, 0xd2, 0xd0, 0xcf, 0x00, 0x4d, 0x00, 0x40,
		0x00, 0x5f,
	}, {
		0xfa, 0x01, 0x1f, 0x1f, 0x1f, 0xff, 0x00, 0xff,
		0xd5, 0x35, 0xcf, 0xdc, 0xc1, 0xe1, 0xbf, 0xb3,
		0xc1, 0xd2, 0xd1, 0xce,	0x00, 0x53, 0x00, 0x46,
		0x00, 0x67,
	}, {
		0xfa, 0x01, 0x1f, 0x1f, 0x1f, 0xff, 0x00, 0xff,
		0xd2, 0x64, 0xcf, 0xdb, 0xc6, 0xe1, 0xbd, 0xb3,
		0xbd, 0xd2, 0xd2, 0xce,	0x00, 0x59, 0x00, 0x4b,
		0x00, 0x6e,
	}, {
		0xfa, 0x01, 0x1f, 0x1f, 0x1f, 0xff, 0x00, 0xff,
		0xd0, 0x7c, 0xcf, 0xdb, 0xc9, 0xe0, 0xbc, 0xb4,
		0xbb, 0xcf, 0xd1, 0xcc, 0x00, 0x5f, 0x00, 0x50,
		0x00, 0x75,
	}, {
		0xfa, 0x01, 0x1f, 0x1f, 0x1f, 0xff, 0x00, 0xff,
		0xd0, 0x8e, 0xd1, 0xdb, 0xcc, 0xdf, 0xbb, 0xb6,
		0xb9, 0xd0, 0xd1, 0xcd,	0x00, 0x63, 0x00, 0x54,
		0x00, 0x7a,
	}, {
		0xfa, 0x01, 0x1f, 0x1f, 0x1f, 0xff, 0x00, 0xff,
		0xd1, 0x9e, 0xd5, 0xda, 0xcd, 0xdd, 0xbb, 0xb7,
		0xb9, 0xce, 0xce, 0xc9,	0x00, 0x68, 0x00, 0x59,
		0x00, 0x81,
	}, {
		0xfa, 0x01, 0x1f, 0x1f, 0x1f, 0xff, 0x00, 0xff,
		0xd0, 0xa5, 0xd6, 0xda, 0xcf, 0xdd, 0xbb, 0xb7,
		0xb8, 0xcc, 0xcd, 0xc7,	0x00, 0x6c, 0x00, 0x5c,
		0x00, 0x86,
	}, {
		0xfa, 0x01, 0x1f, 0x1f, 0x1f, 0xff, 0x1f, 0xfe,
		0xd0, 0xae, 0xd7, 0xd9, 0xd0, 0xdb, 0xb9, 0xb6,
		0xb5, 0xca, 0xcc, 0xc5,	0x00, 0x74, 0x00, 0x63,
		0x00, 0x90,
	}, {
		0xfa, 0x01, 0x1f, 0x1f, 0x1f, 0xff, 0x1f, 0xf9,
		0xcf, 0xb0, 0xd6, 0xd9, 0xd1, 0xdb, 0xb9, 0xb6,
		0xb4, 0xca, 0xcb, 0xc5,	0x00, 0x77, 0x00, 0x66,
		0x00, 0x94,
	}, {
		0xfa, 0x01, 0x1f, 0x1f, 0x1f, 0xff, 0x1f, 0xf7,
		0xcf, 0xb3, 0xd7, 0xd8, 0xd1, 0xd9, 0xb7, 0xb6,
		0xb3, 0xc9, 0xca, 0xc3,	0x00, 0x7b, 0x00, 0x69,
		0x00, 0x99,

	}, {
		0xfa, 0x01, 0x1f, 0x1f, 0x1f, 0xfd, 0x2f, 0xf7,
		0xdf, 0xb5, 0xd6, 0xd8, 0xd1, 0xd8, 0xb6, 0xb5,
		0xb2, 0xca, 0xcb, 0xc4,	0x00, 0x7e, 0x00, 0x6c,
		0x00, 0x9d,
	}, {
		0xfa, 0x01, 0x1f, 0x1f, 0x1f, 0xfa, 0x2f, 0xf5,
		0xce, 0xb6, 0xd5, 0xd7, 0xd2, 0xd8, 0xb6, 0xb4,
		0xb0, 0xc7, 0xc9, 0xc1,	0x00, 0x84, 0x00, 0x71,
		0x00, 0xa5,
	}, {
		0xfa, 0x01, 0x1f, 0x1f, 0x1f, 0xf7, 0x2f, 0xf2,
		0xce, 0xb9, 0xd5, 0xd8, 0xd2, 0xd8, 0xb4, 0xb4,
		0xaf, 0xc7, 0xc9, 0xc1,	0x00, 0x87, 0x00, 0x73,
		0x00, 0xa8,
	}, {
		0xfa, 0x01, 0x1f, 0x1f, 0x1f, 0xf5, 0x2f, 0xf0,
		0xdf, 0xba, 0xd5, 0xd7, 0xd2, 0xd7, 0xb4, 0xb4,
		0xaf, 0xc5, 0xc7, 0xbf,	0x00, 0x8a, 0x00, 0x76,
		0x00, 0xac,
	}, {
		0xfa, 0x01, 0x1f, 0x1f, 0x1f, 0xf2, 0x2f, 0xed,
		0xcE, 0xbb, 0xd4, 0xd6, 0xd2, 0xd6, 0xb5, 0xb4,
		0xaF, 0xc5, 0xc7, 0xbf,	0x00, 0x8c, 0x00, 0x78,
		0x00, 0xaf,
	}, {
		0xfa, 0x01, 0x1f, 0x1f, 0x1f, 0xef, 0x2f, 0xeb,
		0xcd, 0xbb, 0xd2, 0xd7, 0xd3, 0xd6, 0xb3, 0xb4,
		0xae, 0xc5, 0xc6, 0xbe,	0x00, 0x91, 0x00, 0x7d,
		0x00, 0xb6,
	}, {
		0xfa, 0x01, 0x1f, 0x1f, 0x1f, 0xee, 0x2f, 0xea,
		0xce, 0xbd, 0xd4, 0xd6, 0xd2, 0xd5, 0xb2, 0xb3,
		0xad, 0xc3, 0xc4, 0xbb,	0x00, 0x94, 0x00, 0x7f,
		0x00, 0xba,
	}, {
		0xfa, 0x01, 0x1f, 0x1f, 0x1f, 0xec, 0x2f, 0xe8,
		0xce, 0xbe, 0xd3, 0xd6, 0xd3, 0xd5, 0xb2, 0xb2,
		0xac, 0xc3, 0xc5, 0xbc,	0x00, 0x96, 0x00, 0x81,
		0x00, 0xbd,
	}, {
		0xfa, 0x01, 0x1f, 0x1f, 0x1f, 0xeb, 0x2f, 0xe7,
		0xce, 0xbf, 0xd3, 0xd6, 0xd2, 0xd5, 0xb1, 0xb2,
		0xab, 0xc2, 0xc4, 0xbb,	0x00, 0x99, 0x00, 0x83,
		0x00, 0xc0,
	}, {
		0xfa, 0x01, 0x1f, 0x1f, 0x1f, 0xef, 0x5f, 0xe9,
		0xca, 0xbf, 0xd3, 0xd5, 0xd2, 0xd4, 0xb2, 0xb2,
		0xab, 0xc1, 0xc4, 0xba,	0x00, 0x9b, 0x00, 0x85,
		0x00, 0xc3,
	}, {
		0xfa, 0x01, 0x1f, 0x1f, 0x1f, 0xea, 0x5f, 0xe8,
		0xee, 0xbf, 0xd2, 0xd5, 0xd2, 0xd4, 0xb1, 0xb2,
		0xab, 0xc1, 0xc2, 0xb9,	0x00, 0x9D, 0x00, 0x87,
		0x00, 0xc6,
	}, {
		0xfa, 0x01, 0x1f, 0x1f, 0x1f, 0xe9, 0x5f, 0xe7,
		0xcd, 0xbf, 0xd2, 0xd6, 0xd2, 0xd4, 0xb1, 0xb2,
		0xab, 0xbe, 0xc0, 0xb7,	0x00, 0xa1, 0x00, 0x8a,
		0x00, 0xca,
	}, {
		0xfa, 0x01, 0x1f, 0x1f, 0x1f, 0xe8, 0x61, 0xe6,
		0xcd, 0xbf, 0xd1, 0xd6, 0xd3, 0xd4, 0xaf, 0xb0,
		0xa9, 0xbe, 0xc1, 0xb7,	0x00, 0xa3, 0x00, 0x8b,
		0x00, 0xce,
	}, {
		0xfa, 0x01, 0x1f, 0x1f, 0x1f, 0xe8, 0x62, 0xe5,
		0xcc, 0xc0, 0xd0, 0xd6, 0xd2, 0xd4, 0xaf, 0xb1,
		0xa9, 0xbd, 0xc0, 0xb6,	0x00, 0xa5, 0x00, 0x8d,
		0x00, 0xd0,
	}, {
		0xfa, 0x01, 0x1f, 0x1f, 0x1f, 0xe7, 0x7f, 0xe3,
		0xcc, 0xc1, 0xd0, 0xd5, 0xd3, 0xd3, 0xae, 0xaf,
		0xa8, 0xbe, 0xc0, 0xb7,	0x00, 0xa8, 0x00, 0x90,
		0x00, 0xd3,
	}
};

static inline struct s6e8aa0a *to_s6e8aa0a(struct drm_panel *panel)
{
	return container_of(panel, struct s6e8aa0a, panel);
}

/* qcom,platform-reset-sequence = <1 20 0 20 1 20>, the reset line active low */
static void s6e8aa0a_reset(struct s6e8aa0a *ctx)
{
	gpiod_set_value_cansleep(ctx->reset_gpio, 0);
	msleep(20);
	gpiod_set_value_cansleep(ctx->reset_gpio, 1);
	msleep(20);
	gpiod_set_value_cansleep(ctx->reset_gpio, 0);
	msleep(20);
}

/* The vendor kernel's init sequence (dsi-panel-s6e8aa0a-720p-video.dtsi) */
static int s6e8aa0a_on(struct s6e8aa0a *ctx)
{
	struct mipi_dsi_multi_context dsi_ctx = { .dsi = ctx->dsi };

	ctx->dsi->mode_flags |= MIPI_DSI_MODE_LPM;

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x5a, 0x5a);
	mipi_dsi_usleep_range(&dsi_ctx, 1000, 2000);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf1, 0x5a, 0x5a);
	mipi_dsi_usleep_range(&dsi_ctx, 1000, 2000);
	mipi_dsi_dcs_exit_sleep_mode_multi(&dsi_ctx);
	mipi_dsi_msleep(&dsi_ctx, 10);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf8, 0x59, 0x35, 0x00, 0x00, 0x00,
				     0x94, 0x00, 0x3c, 0x7d, 0x10, 0x27, 0x08, 0x6e, 0x00, 0x00, 0x00,
				     0x00, 0x42, 0x08, 0x6e, 0x00, 0x00, 0x00, 0x00, 0x08, 0x08, 0x23,
				     0x37, 0xc0, 0xc1, 0x01, 0x81, 0xc1, 0x00, 0xc3, 0xf6, 0xf6, 0xc1);
	mipi_dsi_usleep_range(&dsi_ctx, 1000, 2000);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf2, 0x80, 0x03, 0x0d);
	mipi_dsi_usleep_range(&dsi_ctx, 1000, 2000);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xfa, 0x01, 0x3f, 0x12, 0x41, 0xb6,
				     0xca, 0xb6, 0xb5, 0xc6, 0xb5, 0xc6, 0xd0, 0xc4, 0x9d, 0xa9, 0x9a,
				     0xb5, 0xbd, 0xb4, 0x00, 0x9a, 0x00, 0x91, 0x00, 0xb0);
	mipi_dsi_usleep_range(&dsi_ctx, 1000, 2000);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf7, 0x03, 0x00);
	mipi_dsi_usleep_range(&dsi_ctx, 1000, 2000);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf6, 0x00, 0x02, 0x00);
	mipi_dsi_usleep_range(&dsi_ctx, 1000, 2000);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb6, 0x0c, 0x02, 0x03, 0x32, 0xc0,
				     0x44, 0x44, 0xc0, 0x00);
	mipi_dsi_usleep_range(&dsi_ctx, 1000, 2000);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xd9, 0x14, 0x40, 0x0c, 0xcb, 0xce,
				     0x6e, 0xc4, 0x07, 0xc0, 0x41, 0xc1, 0x00, 0x60, 0x19);
	mipi_dsi_usleep_range(&dsi_ctx, 1000, 2000);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf4, 0xcf, 0x0a, 0x15, 0x10, 0x19,
				     0x33, 0x02);
	mipi_dsi_usleep_range(&dsi_ctx, 1000, 2000);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb1, 0x04, 0x65);
	mipi_dsi_msleep(&dsi_ctx, 120);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xc1, 0x00, 0x00, 0x00, 0x00, 0x00,
				     0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
				     0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00);
	mipi_dsi_usleep_range(&dsi_ctx, 1000, 2000);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xc0, 0x01, 0x00);
	mipi_dsi_usleep_range(&dsi_ctx, 1000, 2000);
	/* display on: in enable, with the video stream running */

	return dsi_ctx.accum_err;
}


/* the manufacturer id (downstream samsung,panel-manufacture-id-read-cmds; lcd_id= of the bootloader) */
static void s6e8aa0a_read_id(struct s6e8aa0a *ctx)
{
	struct device *dev = &ctx->dsi->dev;
	u8 id[3] = { 0 };
	int ret[3], i;

	ctx->dsi->mode_flags |= MIPI_DSI_MODE_LPM;
	for (i = 0; i < 3; i++)
		ret[i] = mipi_dsi_dcs_read(ctx->dsi, 0xda + i, &id[i], 1);
	dev_info(dev, "panel id %02x %02x %02x (read: %d %d %d)\n",
		 id[0], id[1], id[2], ret[0], ret[1], ret[2]);
}

static int s6e8aa0a_set_brightness(struct s6e8aa0a *ctx, int level)
{
	struct mipi_dsi_multi_context dsi_ctx = { .dsi = ctx->dsi };

	ctx->dsi->mode_flags |= MIPI_DSI_MODE_LPM;
	mipi_dsi_dcs_write_buffer_multi(&dsi_ctx, s6e8aa0a_gamma_tables[level], GAMMA_TABLE_LEN);
	/* gamma update */
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf7, 0x03);

	return dsi_ctx.accum_err;
}

static int s6e8aa0a_bl_update_status(struct backlight_device *bl)
{
	struct s6e8aa0a *ctx = bl_get_data(bl);
	struct mipi_dsi_multi_context dsi_ctx = { .dsi = ctx->dsi };

	/* sent with the panel on only; enable applies the current level */
	if (!ctx->on)
		return 0;

	/*
	 * Blanked (bl_power, or the display being disabled): the AMOLED dark and asleep while the
	 * video stream goes on, so that the screen can be switched off without DRM master (e.g. by
	 * the power key while a Qt eglfs application owns the display)
	 */
	if (backlight_is_blank(bl)) {
		if (ctx->blanked)
			return 0;
		ctx->dsi->mode_flags |= MIPI_DSI_MODE_LPM;
		mipi_dsi_dcs_set_display_off_multi(&dsi_ctx);
		mipi_dsi_msleep(&dsi_ctx, 20);
		mipi_dsi_dcs_enter_sleep_mode_multi(&dsi_ctx);
		mipi_dsi_msleep(&dsi_ctx, 120);
		ctx->blanked = true;
		return dsi_ctx.accum_err;
	}
	if (ctx->blanked) {
		ctx->dsi->mode_flags |= MIPI_DSI_MODE_LPM;
		mipi_dsi_dcs_exit_sleep_mode_multi(&dsi_ctx);
		mipi_dsi_msleep(&dsi_ctx, 120);
		mipi_dsi_dcs_set_display_on_multi(&dsi_ctx);
		ctx->blanked = false;
		if (dsi_ctx.accum_err)
			return dsi_ctx.accum_err;
	}

	return s6e8aa0a_set_brightness(ctx, backlight_get_brightness(bl));
}

static const struct backlight_ops s6e8aa0a_bl_ops = {
	.update_status = s6e8aa0a_bl_update_status,
};

static int s6e8aa0a_prepare(struct drm_panel *panel)
{
	struct s6e8aa0a *ctx = to_s6e8aa0a(panel);
	struct device *dev = &ctx->dsi->dev;
	int ret;

	if (skip_init) {
		dev_info(dev, "skip_init: keeping the bootloader's panel setup\n");
		s6e8aa0a_read_id(ctx);
		return 0;
	}

	/* qcom,disp-on-gpio: the panel's power */
	gpiod_set_value_cansleep(ctx->enable_gpio, 1);
	msleep(20);

	if (!no_reset)
		s6e8aa0a_reset(ctx);

	ret = s6e8aa0a_on(ctx);
	dev_info(dev, "init sequence sent: %d\n", ret);
	if (ret < 0) {
		dev_err(dev, "Failed to initialize panel: %d\n", ret);
		gpiod_set_value_cansleep(ctx->reset_gpio, 1);
		gpiod_set_value_cansleep(ctx->enable_gpio, 0);
		return ret;
	}

	return 0;
}

static void s6e8aa0a_log_power_mode(struct s6e8aa0a *ctx, const char *when)
{
	u8 mode = 0;
	int ret;

	ret = mipi_dsi_dcs_get_power_mode(ctx->dsi, &mode);
	dev_info(&ctx->dsi->dev, "power mode %s: %#04x (%d)%s%s\n", when, mode, ret,
		 mode & BIT(4) ? " sleep-out" : "",
		 mode & BIT(2) ? " display-on" : "");
}

static int s6e8aa0a_enable(struct drm_panel *panel)
{
	struct s6e8aa0a *ctx = to_s6e8aa0a(panel);
	struct mipi_dsi_multi_context dsi_ctx = { .dsi = ctx->dsi };

	s6e8aa0a_log_power_mode(ctx, "before display on");
	mipi_dsi_dcs_set_display_on_multi(&dsi_ctx);
	mipi_dsi_msleep(&dsi_ctx, 20);
	s6e8aa0a_log_power_mode(ctx, "after display on");
	if (dsi_ctx.accum_err)
		return dsi_ctx.accum_err;

	/* drm_panel_enable() then calls backlight_enable(), which sends the current level */
	ctx->on = true;
	ctx->blanked = false;

	return 0;
}

static int s6e8aa0a_disable(struct drm_panel *panel)
{
	struct s6e8aa0a *ctx = to_s6e8aa0a(panel);
	struct mipi_dsi_multi_context dsi_ctx = { .dsi = ctx->dsi };

	/* drm_panel_disable() called backlight_disable() before */
	ctx->on = false;
	mipi_dsi_dcs_set_display_off_multi(&dsi_ctx);
	mipi_dsi_msleep(&dsi_ctx, 50);
	/* sleep in here, with the video stream still running: in unprepare msm waits for a video done */
	mipi_dsi_dcs_enter_sleep_mode_multi(&dsi_ctx);
	mipi_dsi_msleep(&dsi_ctx, 120);

	return dsi_ctx.accum_err;
}

static int s6e8aa0a_unprepare(struct drm_panel *panel)
{
	struct s6e8aa0a *ctx = to_s6e8aa0a(panel);

	/* display off and sleep in were sent in disable */
	gpiod_set_value_cansleep(ctx->reset_gpio, 1);
	gpiod_set_value_cansleep(ctx->enable_gpio, 0);

	return 0;
}

/* 60 Hz; porches from the vendor device tree; 60 x 106 mm */
static const struct drm_display_mode s6e8aa0a_mode = {
	.clock = (720 + 315 + 2 + 25) * (1280 + 13 + 1 + 2) * 60 / 1000,
	.hdisplay = 720,
	.hsync_start = 720 + 315,
	.hsync_end = 720 + 315 + 2,
	.htotal = 720 + 315 + 2 + 25,
	.vdisplay = 1280,
	.vsync_start = 1280 + 13,
	.vsync_end = 1280 + 13 + 1,
	.vtotal = 1280 + 13 + 1 + 2,
	.width_mm = 60,
	.height_mm = 106,
	.type = DRM_MODE_TYPE_DRIVER,
};

static int s6e8aa0a_get_modes(struct drm_panel *panel,
			      struct drm_connector *connector)
{
	return drm_connector_helper_get_modes_fixed(connector, &s6e8aa0a_mode);
}

static const struct drm_panel_funcs s6e8aa0a_panel_funcs = {
	.prepare = s6e8aa0a_prepare,
	.enable = s6e8aa0a_enable,
	.disable = s6e8aa0a_disable,
	.unprepare = s6e8aa0a_unprepare,
	.get_modes = s6e8aa0a_get_modes,
};

static int s6e8aa0a_probe(struct mipi_dsi_device *dsi)
{
	struct device *dev = &dsi->dev;
	struct s6e8aa0a *ctx;
	int ret;

	ctx = devm_drm_panel_alloc(dev, struct s6e8aa0a, panel,
				   &s6e8aa0a_panel_funcs,
				   DRM_MODE_CONNECTOR_DSI);
	if (IS_ERR(ctx))
		return PTR_ERR(ctx);

	/* as the bootloader left them (splash on): reset deasserted, power on */
	ctx->reset_gpio = devm_gpiod_get(dev, "reset", GPIOD_OUT_LOW);
	if (IS_ERR(ctx->reset_gpio))
		return dev_err_probe(dev, PTR_ERR(ctx->reset_gpio),
				     "Failed to get reset-gpios\n");

	ctx->enable_gpio = devm_gpiod_get(dev, "enable", GPIOD_OUT_HIGH);
	if (IS_ERR(ctx->enable_gpio))
		return dev_err_probe(dev, PTR_ERR(ctx->enable_gpio),
				     "Failed to get enable-gpios\n");

	ctx->dsi = dsi;
	mipi_dsi_set_drvdata(dsi, ctx);

	ctx->panel.backlight = devm_backlight_device_register(dev, dev_name(dev), dev, ctx,
				&s6e8aa0a_bl_ops, &(const struct backlight_properties) {
					.type = BACKLIGHT_RAW,
					.brightness = GAMMA_LEVEL_NUM - 1,
					.max_brightness = GAMMA_LEVEL_NUM - 1,
				});
	if (IS_ERR(ctx->panel.backlight))
		return dev_err_probe(dev, PTR_ERR(ctx->panel.backlight),
				     "Failed to register backlight device\n");

	/*
	 * 4 lanes, burst video mode (qcom,mdss-dsi-traffic-mode = <2>), continuous clock
	 * (qcom,mdss-force-clk-lane-hs), no EOT packet (no qcom,mdss-dsi-tx-eot-append), no sync
	 * pulses (qcom,mdss-dsi-h-sync-pulse = <0>)
	 */
	dsi->lanes = 4;
	dsi->format = MIPI_DSI_FMT_RGB888;
	/* continuous clock (qcom,mdss-force-clk-lane-hs); msm keeps it in LP-11 until after prepare */
	dsi->mode_flags = MIPI_DSI_MODE_VIDEO | MIPI_DSI_MODE_VIDEO_BURST |
			  MIPI_DSI_MODE_NO_EOT_PACKET;

	ctx->panel.prepare_prev_first = true;

	drm_panel_add(&ctx->panel);

	ret = mipi_dsi_attach(dsi);
	if (ret < 0) {
		drm_panel_remove(&ctx->panel);
		return dev_err_probe(dev, ret, "Failed to attach to DSI host\n");
	}

	return 0;
}

static void s6e8aa0a_remove(struct mipi_dsi_device *dsi)
{
	struct s6e8aa0a *ctx = mipi_dsi_get_drvdata(dsi);
	int ret;

	ret = mipi_dsi_detach(dsi);
	if (ret < 0)
		dev_err(&dsi->dev, "Failed to detach from DSI host: %d\n", ret);

	drm_panel_remove(&ctx->panel);
}

static const struct of_device_id s6e8aa0a_of_match[] = {
	{ .compatible = "samsung,s3ve3g-panel-s6e8aa0a" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, s6e8aa0a_of_match);

static struct mipi_dsi_driver s6e8aa0a_driver = {
	.probe = s6e8aa0a_probe,
	.remove = s6e8aa0a_remove,
	.driver = {
		.name = "panel-samsung-s3ve3g-s6e8aa0a",
		.of_match_table = s6e8aa0a_of_match,
	},
};
module_mipi_dsi_driver(s6e8aa0a_driver);

MODULE_DESCRIPTION("DRM driver for the Samsung Galaxy S III Neo's S6E8AA0A video mode DSI panel");
MODULE_LICENSE("GPL");
