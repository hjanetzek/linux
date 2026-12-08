// SPDX-License-Identifier: GPL-2.0-only
/*
 * Tianma NT35596 1080x1920 video mode DSI panel of the Xiaomi Redmi Note 2 (hermes)
 *
 * The downstream kernel's "nt35596_fhd_tianma_phantom" LCM (nt35596_fhd_dsi_vdo_tianma.c,
 * ibilux/android_kernel_xiaomi_hermes): its init table, timings and power sequence. Bias
 * from a TPS65132 (+/-5.5 V, ENP/ENN), the backlight LED driver (KTD3116) enabled by a GPIO and
 * dimmed by the panel's PWM output (DCS brightness).
 */

#include <linux/backlight.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/regulator/consumer.h>

#include <drm/drm_mipi_dsi.h>
#include <drm/drm_modes.h>
#include <drm/drm_panel.h>

struct hermes_nt35596 {
	struct drm_panel panel;
	struct mipi_dsi_device *dsi;
	struct regulator_bulk_data supplies[3];
	struct gpio_desc *reset_gpio;
	struct gpio_desc *backlight_gpio;
};

static inline struct hermes_nt35596 *to_hermes_nt35596(struct drm_panel *panel)
{
	return container_of(panel, struct hermes_nt35596, panel);
}

static void hermes_nt35596_reset(struct hermes_nt35596 *ctx)
{
	gpiod_set_value_cansleep(ctx->reset_gpio, 0);
	msleep(20);
	gpiod_set_value_cansleep(ctx->reset_gpio, 1);
	msleep(20);
	gpiod_set_value_cansleep(ctx->reset_gpio, 0);
	msleep(50);
}

static void hermes_nt35596_on(struct mipi_dsi_multi_context *dsi_ctx)
{
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xff, 0xee);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xfb, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x18, 0x40);
	mipi_dsi_msleep(dsi_ctx, 10);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x18, 0x00);
	mipi_dsi_msleep(dsi_ctx, 20);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x7c, 0x31);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xff, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xfb, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x00, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x01, 0x55);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x02, 0x40);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x05, 0x40);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x06, 0x0a);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x07, 0x14);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x08, 0x0c);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x0b, 0x7d);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x0c, 0x7d);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x0e, 0xab);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x0f, 0xa4);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x14, 0x14);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x15, 0x13);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x16, 0x13);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x18, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x19, 0x77);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x1a, 0x55);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x1b, 0x13);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x1c, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x1d, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x1e, 0x13);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x1f, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x35, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x66, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x58, 0x81);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x59, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x5a, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x5b, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x5c, 0x82);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x5d, 0x82);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x5e, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x5f, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x6d, 0x22);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x72, 0x31);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xff, 0x05);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xfb, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x00, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x01, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x02, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x03, 0x04);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x04, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x05, 0x11);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x06, 0x0c);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x07, 0x0b);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x08, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x09, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x0a, 0x18);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x0b, 0x16);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x0c, 0x14);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x0d, 0x17);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x0e, 0x15);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x0f, 0x13);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x10, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x11, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x12, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x13, 0x04);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x14, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x15, 0x11);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x16, 0x0c);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x17, 0x0b);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x18, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x19, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x1a, 0x18);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x1b, 0x16);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x1c, 0x14);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x1d, 0x17);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x1e, 0x15);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x1f, 0x13);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x20, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x21, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x22, 0x09);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x23, 0x67);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x24, 0x06);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x25, 0x1d);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x29, 0x58);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x2a, 0x11);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x2b, 0x04);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x2f, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x30, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x31, 0x49);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x32, 0x23);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x33, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x34, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x35, 0x6b);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x36, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x37, 0x1d);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x38, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x5d, 0x23);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x61, 0x15);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x65, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x69, 0x04);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x6c, 0x51);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x7a, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x7b, 0x80);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x7c, 0xd8);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x7d, 0x10);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x7e, 0x06);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x7f, 0x1b);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x81, 0x06);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x82, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x8a, 0x33);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x93, 0x06);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x94, 0x06);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x9b, 0x0f);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xa4, 0x0f);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xe7, 0x80);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xff, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xfb, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x75, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x76, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x77, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x78, 0x21);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x79, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x7a, 0x4a);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x7b, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x7c, 0x66);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x7d, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x7e, 0x7f);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x7f, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x80, 0x94);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x81, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x82, 0xa7);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x83, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x84, 0xb8);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x85, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x86, 0xc7);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x87, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x88, 0xfb);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x89, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x8a, 0x25);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x8b, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x8c, 0x61);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x8d, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x8e, 0x94);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x8f, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x90, 0xe2);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x91, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x92, 0x20);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x93, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x94, 0x22);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x95, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x96, 0x5c);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x97, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x98, 0x9e);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x99, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x9a, 0xc9);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x9b, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x9c, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x9d, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x9e, 0x28);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x9f, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xa0, 0x55);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xa2, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xa3, 0x62);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xa4, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xa5, 0x6f);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xa6, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xa7, 0x7e);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xa9, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xaa, 0x8f);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xab, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xac, 0x9c);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xad, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xae, 0xa2);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xaf, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xb0, 0xab);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xb1, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xb2, 0xb2);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xb3, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xb4, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xb5, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xb6, 0x21);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xb7, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xb8, 0x4a);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xb9, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xba, 0x66);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xbb, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xbc, 0x7f);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xbd, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xbe, 0x94);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xbf, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xc0, 0xa7);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xc1, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xc2, 0xb8);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xc3, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xc4, 0xc7);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xc5, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xc6, 0xfb);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xc7, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xc8, 0x25);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xc9, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xca, 0x61);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xcb, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xcc, 0x94);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xcd, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xce, 0xe2);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xcf, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xd0, 0x20);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xd1, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xd2, 0x22);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xd3, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xd4, 0x5c);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xd5, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xd6, 0x9e);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xd7, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xd8, 0xc9);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xd9, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xda, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xdb, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xdc, 0x28);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xdd, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xde, 0x55);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xdf, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xe0, 0x62);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xe1, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xe2, 0x6f);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xe3, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xe4, 0x7e);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xe5, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xe6, 0x8f);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xe7, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xe8, 0x9c);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xe9, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xea, 0xa2);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xeb, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xec, 0xab);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xed, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xee, 0xb2);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xef, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xf0, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xf1, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xf2, 0x21);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xf3, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xf4, 0x4a);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xf5, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xf6, 0x66);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xf7, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xf8, 0x7f);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xf9, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xfa, 0x94);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xff, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xfb, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x00, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x01, 0xa7);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x02, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x03, 0xb8);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x04, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x05, 0xc7);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x06, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x07, 0xfb);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x08, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x09, 0x25);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x0a, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x0b, 0x61);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x0c, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x0d, 0x94);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x0e, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x0f, 0xe2);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x10, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x11, 0x20);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x12, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x13, 0x22);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x14, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x15, 0x5c);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x16, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x17, 0x9e);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x18, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x19, 0xc9);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x1a, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x1b, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x1c, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x1d, 0x28);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x1e, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x1f, 0x55);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x20, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x21, 0x62);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x22, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x23, 0x6f);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x24, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x25, 0x7e);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x26, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x27, 0x8f);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x28, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x29, 0x9c);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x2a, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x2b, 0xa2);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x2d, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x2f, 0xab);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x30, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x31, 0xb2);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x32, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x33, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x34, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x35, 0x21);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x36, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x37, 0x4a);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x38, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x39, 0x66);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x3a, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x3b, 0x7f);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x3d, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x3f, 0x94);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x40, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x41, 0xa7);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x42, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x43, 0xb8);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x44, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x45, 0xc7);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x46, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x47, 0xfb);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x48, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x49, 0x25);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x4a, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x4b, 0x61);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x4c, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x4d, 0x94);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x4e, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x4f, 0xe2);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x50, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x51, 0x20);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x52, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x53, 0x22);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x54, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x55, 0x5c);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x56, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x58, 0x9e);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x59, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x5a, 0xc9);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x5b, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x5c, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x5d, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x5e, 0x28);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x5f, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x60, 0x55);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x61, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x62, 0x62);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x63, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x64, 0x6f);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x65, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x66, 0x7e);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x67, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x68, 0x8f);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x69, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x6a, 0x9c);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x6b, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x6c, 0xa2);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x6d, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x6e, 0xab);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x6f, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x70, 0xb2);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x71, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x72, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x73, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x74, 0x1e);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x75, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x76, 0x48);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x77, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x78, 0x57);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x79, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x7a, 0x6a);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x7b, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x7c, 0x80);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x7d, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x7e, 0x90);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x7f, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x80, 0xa0);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x81, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x82, 0xae);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x83, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x84, 0xe3);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x85, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x86, 0x0e);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x87, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x88, 0x50);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x89, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x8a, 0x88);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x8b, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x8c, 0xda);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x8d, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x8e, 0x19);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x8f, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x90, 0x1b);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x91, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x92, 0x58);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x93, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x94, 0x9c);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x95, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x96, 0xc6);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x97, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x98, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x99, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x9a, 0x28);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x9b, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x9c, 0x55);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x9d, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x9e, 0x62);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x9f, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xa0, 0x6f);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xa2, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xa3, 0x7e);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xa4, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xa5, 0x8f);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xa6, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xa7, 0x9c);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xa9, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xaa, 0xa2);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xab, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xac, 0xab);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xad, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xae, 0xb2);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xaf, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xb0, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xb1, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xb2, 0x1e);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xb3, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xb4, 0x48);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xb5, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xb6, 0x57);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xb7, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xb8, 0x6a);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xb9, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xba, 0x80);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xbb, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xbc, 0x90);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xbd, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xbe, 0xa0);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xbf, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xc0, 0xae);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xc1, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xc2, 0xe3);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xc3, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xc4, 0x0e);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xc5, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xc6, 0x50);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xc7, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xc8, 0x88);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xc9, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xca, 0xda);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xcb, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xcc, 0x19);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xcd, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xce, 0x1b);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xcf, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xd0, 0x58);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xd1, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xd2, 0x9c);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xd3, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xd4, 0xc6);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xd5, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xd6, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xd7, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xd8, 0x28);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xd9, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xda, 0x55);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xdb, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xdc, 0x62);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xdd, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xde, 0x6f);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xdf, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xe0, 0x7e);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xe1, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xe2, 0x8f);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xe3, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xe4, 0x9c);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xe5, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xe6, 0xa2);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xe7, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xe8, 0xab);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xe9, 0x03);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xea, 0xb2);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xff, 0x05);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xfb, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xe7, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xff, 0x04);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xfb, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x08, 0x06);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xff, 0x00);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xfb, 0x01);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xd3, 0x06);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0xd4, 0x16);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x51, 0x20);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x53, 0x24);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x55, 0x00);
	mipi_dsi_dcs_exit_sleep_mode_multi(dsi_ctx);
	mipi_dsi_msleep(dsi_ctx, 120);
	mipi_dsi_dcs_set_display_on_multi(dsi_ctx);
	mipi_dsi_msleep(dsi_ctx, 20);
}

static void hermes_nt35596_off(struct mipi_dsi_multi_context *dsi_ctx)
{
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, 0x51, 0x00);
	mipi_dsi_dcs_set_display_off_multi(dsi_ctx);
	mipi_dsi_msleep(dsi_ctx, 20);
	mipi_dsi_dcs_enter_sleep_mode_multi(dsi_ctx);
	mipi_dsi_msleep(dsi_ctx, 120);
}

static int hermes_nt35596_prepare(struct drm_panel *panel)
{
	struct hermes_nt35596 *ctx = to_hermes_nt35596(panel);
	struct mipi_dsi_multi_context dsi_ctx = { .dsi = ctx->dsi };
	int ret;

	/* vddio, then VSP and VSN (the regulators carry the downstream 12 ms delays) */
	ret = regulator_bulk_enable(ARRAY_SIZE(ctx->supplies), ctx->supplies);
	if (ret)
		return ret;
	msleep(20);

	hermes_nt35596_reset(ctx);
	hermes_nt35596_on(&dsi_ctx);

	if (dsi_ctx.accum_err) {
		gpiod_set_value_cansleep(ctx->reset_gpio, 1);
		regulator_bulk_disable(ARRAY_SIZE(ctx->supplies), ctx->supplies);
	}

	return dsi_ctx.accum_err;
}

static int hermes_nt35596_enable(struct drm_panel *panel)
{
	struct hermes_nt35596 *ctx = to_hermes_nt35596(panel);

	gpiod_set_value_cansleep(ctx->backlight_gpio, 1);
	return 0;
}

static int hermes_nt35596_disable(struct drm_panel *panel)
{
	struct hermes_nt35596 *ctx = to_hermes_nt35596(panel);

	gpiod_set_value_cansleep(ctx->backlight_gpio, 0);
	return 0;
}

static int hermes_nt35596_unprepare(struct drm_panel *panel)
{
	struct hermes_nt35596 *ctx = to_hermes_nt35596(panel);
	struct mipi_dsi_multi_context dsi_ctx = { .dsi = ctx->dsi };

	hermes_nt35596_off(&dsi_ctx);

	gpiod_set_value_cansleep(ctx->reset_gpio, 1);
	msleep(10);
	regulator_bulk_disable(ARRAY_SIZE(ctx->supplies), ctx->supplies);

	return dsi_ctx.accum_err;
}

/* downstream: hfp 72, hsync 4, hbp 72; vfp 22, vsync 2, vbp 4; 60 Hz */
static const struct drm_display_mode hermes_nt35596_mode = {
	.clock = (1080 + 72 + 4 + 72) * (1920 + 22 + 2 + 4) * 60 / 1000,
	.hdisplay = 1080,
	.hsync_start = 1080 + 72,
	.hsync_end = 1080 + 72 + 4,
	.htotal = 1080 + 72 + 4 + 72,
	.vdisplay = 1920,
	.vsync_start = 1920 + 22,
	.vsync_end = 1920 + 22 + 2,
	.vtotal = 1920 + 22 + 2 + 4,
	.width_mm = 68,
	.height_mm = 121,
};

static int hermes_nt35596_get_modes(struct drm_panel *panel,
				    struct drm_connector *connector)
{
	struct drm_display_mode *mode;

	mode = drm_mode_duplicate(connector->dev, &hermes_nt35596_mode);
	if (!mode)
		return -ENOMEM;

	drm_mode_set_name(mode);
	mode->type = DRM_MODE_TYPE_DRIVER | DRM_MODE_TYPE_PREFERRED;
	connector->display_info.width_mm = mode->width_mm;
	connector->display_info.height_mm = mode->height_mm;
	drm_mode_probed_add(connector, mode);

	return 1;
}

static const struct drm_panel_funcs hermes_nt35596_panel_funcs = {
	.prepare = hermes_nt35596_prepare,
	.enable = hermes_nt35596_enable,
	.disable = hermes_nt35596_disable,
	.unprepare = hermes_nt35596_unprepare,
	.get_modes = hermes_nt35596_get_modes,
};

static int hermes_nt35596_bl_update_status(struct backlight_device *bl)
{
	struct mipi_dsi_device *dsi = bl_get_data(bl);
	u16 brightness = backlight_get_brightness(bl);
	int ret;

	dsi->mode_flags &= ~MIPI_DSI_MODE_LPM;
	ret = mipi_dsi_dcs_set_display_brightness(dsi, brightness);
	dsi->mode_flags |= MIPI_DSI_MODE_LPM;

	return ret < 0 ? ret : 0;
}

static const struct backlight_ops hermes_nt35596_bl_ops = {
	.update_status = hermes_nt35596_bl_update_status,
};

static int hermes_nt35596_probe(struct mipi_dsi_device *dsi)
{
	struct device *dev = &dsi->dev;
	const struct backlight_properties props = {
		.type = BACKLIGHT_RAW,
		.brightness = 128,
		.max_brightness = 255,
	};
	struct hermes_nt35596 *ctx;
	int ret;

	ctx = devm_drm_panel_alloc(dev, struct hermes_nt35596, panel,
				   &hermes_nt35596_panel_funcs, DRM_MODE_CONNECTOR_DSI);
	if (IS_ERR(ctx))
		return PTR_ERR(ctx);

	ctx->supplies[0].supply = "vddio";
	ctx->supplies[1].supply = "vsp";
	ctx->supplies[2].supply = "vsn";
	ret = devm_regulator_bulk_get(dev, ARRAY_SIZE(ctx->supplies), ctx->supplies);
	if (ret)
		return dev_err_probe(dev, ret, "failed to get regulators\n");

	/* LK leaves the panel running: keep it out of reset until prepare */
	ctx->reset_gpio = devm_gpiod_get(dev, "reset", GPIOD_OUT_LOW);
	if (IS_ERR(ctx->reset_gpio))
		return dev_err_probe(dev, PTR_ERR(ctx->reset_gpio), "failed to get reset-gpios\n");

	ctx->backlight_gpio = devm_gpiod_get_optional(dev, "backlight", GPIOD_OUT_HIGH);
	if (IS_ERR(ctx->backlight_gpio))
		return dev_err_probe(dev, PTR_ERR(ctx->backlight_gpio),
				     "failed to get backlight-gpios\n");

	ctx->dsi = dsi;
	mipi_dsi_set_drvdata(dsi, ctx);

	dsi->lanes = 4;
	dsi->format = MIPI_DSI_FMT_RGB888;
	dsi->mode_flags = MIPI_DSI_MODE_VIDEO | MIPI_DSI_MODE_VIDEO_BURST |
			  MIPI_DSI_CLOCK_NON_CONTINUOUS | MIPI_DSI_MODE_LPM;

	ctx->panel.backlight = devm_backlight_device_register(dev, dev_name(dev), dev, dsi,
							      &hermes_nt35596_bl_ops, &props);
	if (IS_ERR(ctx->panel.backlight))
		return dev_err_probe(dev, PTR_ERR(ctx->panel.backlight),
				     "failed to register backlight\n");

	drm_panel_add(&ctx->panel);

	ret = mipi_dsi_attach(dsi);
	if (ret) {
		drm_panel_remove(&ctx->panel);
		return dev_err_probe(dev, ret, "failed to attach to DSI host\n");
	}

	return 0;
}

static void hermes_nt35596_remove(struct mipi_dsi_device *dsi)
{
	struct hermes_nt35596 *ctx = mipi_dsi_get_drvdata(dsi);

	mipi_dsi_detach(dsi);
	drm_panel_remove(&ctx->panel);
}

static const struct of_device_id hermes_nt35596_of_match[] = {
	{ .compatible = "xiaomi,hermes-nt35596-tianma" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, hermes_nt35596_of_match);

static struct mipi_dsi_driver hermes_nt35596_driver = {
	.probe = hermes_nt35596_probe,
	.remove = hermes_nt35596_remove,
	.driver = {
		.name = "panel-xiaomi-hermes-nt35596",
		.of_match_table = hermes_nt35596_of_match,
	},
};
module_mipi_dsi_driver(hermes_nt35596_driver);

MODULE_DESCRIPTION("Tianma NT35596 1080p video mode DSI panel of the Xiaomi Redmi Note 2");
MODULE_LICENSE("GPL");
