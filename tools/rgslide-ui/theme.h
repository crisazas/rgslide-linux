/* Shared theme palette definitions for rgslide-panel and rgslide-osd.
 * Persisted in /etc/default/rgslide-theme as THEME=<name>.
 */
#ifndef RGSLIDE_THEME_H
#define RGSLIDE_THEME_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define THEME_CONF_PATH "/etc/default/rgslide-theme"

typedef struct {
	uint8_t r, g, b;
} RgColor;

typedef struct {
	const char *name;
	RgColor drawer_bg;     /* Main drawer frosted background */
	RgColor header_bg;     /* Header / title strip */
	RgColor card_bg;       /* Status card / row surface */
	RgColor footer_bg;     /* Footer strip */
	RgColor border;        /* Glowing drawer border & OSD border */
	RgColor sel_bg;        /* Selected row fill */
	RgColor accent;        /* Left selection pill, active slider, values */
	RgColor accent_soft;   /* Unselected slider fill / secondary highlight */
	RgColor track_bg;      /* Slider empty track */
	RgColor text_hi;       /* Primary crisp text */
	RgColor text_dim;      /* Secondary status/hint text */
	RgColor danger;        /* Confirm/destructive accent */
	RgColor modal_bg;      /* Modal card fill */
	RgColor pill_bg;       /* Close/Back button pill */
} RgTheme;

static const RgTheme RG_THEMES[] = {
	{
		/* SteamOS cobalt blue (default) */
		.name        = "blue",
		.drawer_bg   = { 14, 19, 31 },
		.header_bg   = { 20, 28, 46 },
		.card_bg     = { 22, 30, 46 },
		.footer_bg   = { 11, 15, 25 },
		.border      = { 74, 134, 224 },
		.sel_bg      = { 38, 92, 178 },
		.accent      = { 114, 206, 255 },
		.accent_soft = { 72, 168, 255 },
		.track_bg    = { 14, 20, 34 },
		.text_hi     = { 242, 246, 255 },
		.text_dim    = { 176, 194, 220 },
		.danger      = { 255, 136, 136 },
		.modal_bg    = { 15, 20, 32 },
		.pill_bg     = { 44, 58, 86 },
	},
	{
		/* Matrix phosphor terminal */
		.name        = "matrix",
		.drawer_bg   = { 4, 12, 6 },
		.header_bg   = { 7, 22, 10 },
		.card_bg     = { 9, 24, 12 },
		.footer_bg   = { 3, 9, 5 },
		.border      = { 0, 232, 92 },
		.sel_bg      = { 14, 96, 40 },
		.accent      = { 56, 255, 128 },
		.accent_soft = { 28, 196, 86 },
		.track_bg    = { 6, 18, 9 },
		.text_hi     = { 216, 255, 226 },
		.text_dim    = { 118, 204, 142 },
		.danger      = { 255, 118, 108 },
		.modal_bg    = { 5, 14, 8 },
		.pill_bg     = { 18, 56, 28 },
	},
	{
		/* Emerald / forest green */
		.name        = "green",
		.drawer_bg   = { 11, 24, 20 },
		.header_bg   = { 16, 36, 30 },
		.card_bg     = { 18, 38, 32 },
		.footer_bg   = { 8, 18, 15 },
		.border      = { 68, 206, 150 },
		.sel_bg      = { 28, 126, 88 },
		.accent      = { 116, 246, 188 },
		.accent_soft = { 66, 198, 144 },
		.track_bg    = { 10, 22, 18 },
		.text_hi     = { 236, 252, 244 },
		.text_dim    = { 162, 208, 188 },
		.danger      = { 255, 134, 124 },
		.modal_bg    = { 12, 26, 22 },
		.pill_bg     = { 32, 68, 56 },
	},
	{
		/* Crimson / gaming red */
		.name        = "red",
		.drawer_bg   = { 24, 13, 16 },
		.header_bg   = { 36, 18, 23 },
		.card_bg     = { 38, 21, 26 },
		.footer_bg   = { 18, 10, 12 },
		.border      = { 228, 74, 88 },
		.sel_bg      = { 164, 38, 52 },
		.accent      = { 255, 124, 134 },
		.accent_soft = { 224, 78, 92 },
		.track_bg    = { 22, 12, 15 },
		.text_hi     = { 254, 240, 242 },
		.text_dim    = { 214, 174, 180 },
		.danger      = { 255, 176, 102 },
		.modal_bg    = { 26, 14, 18 },
		.pill_bg     = { 72, 34, 42 },
	},
	{
		/* Synthwave purple */
		.name        = "purple",
		.drawer_bg   = { 20, 14, 32 },
		.header_bg   = { 30, 20, 48 },
		.card_bg     = { 32, 22, 50 },
		.footer_bg   = { 15, 10, 24 },
		.border      = { 168, 108, 255 },
		.sel_bg      = { 108, 54, 188 },
		.accent      = { 208, 152, 255 },
		.accent_soft = { 164, 104, 242 },
		.track_bg    = { 18, 12, 30 },
		.text_hi     = { 248, 240, 255 },
		.text_dim    = { 196, 176, 224 },
		.danger      = { 255, 126, 146 },
		.modal_bg    = { 22, 15, 35 },
		.pill_bg     = { 58, 40, 88 },
	},
	{
		/* Retro warm amber */
		.name        = "amber",
		.drawer_bg   = { 24, 18, 12 },
		.header_bg   = { 36, 27, 17 },
		.card_bg     = { 38, 29, 19 },
		.footer_bg   = { 18, 13, 9 },
		.border      = { 246, 172, 58 },
		.sel_bg      = { 168, 102, 24 },
		.accent      = { 255, 208, 102 },
		.accent_soft = { 232, 158, 52 },
		.track_bg    = { 22, 16, 10 },
		.text_hi     = { 255, 248, 234 },
		.text_dim    = { 216, 194, 158 },
		.danger      = { 255, 114, 102 },
		.modal_bg    = { 26, 20, 13 },
		.pill_bg     = { 72, 52, 30 },
	},
	{
		/* Electric cyan */
		.name        = "cyan",
		.drawer_bg   = { 10, 22, 28 },
		.header_bg   = { 14, 34, 42 },
		.card_bg     = { 16, 36, 46 },
		.footer_bg   = { 7, 16, 21 },
		.border      = { 54, 216, 232 },
		.sel_bg      = { 22, 124, 146 },
		.accent      = { 112, 244, 255 },
		.accent_soft = { 56, 196, 216 },
		.track_bg    = { 9, 20, 26 },
		.text_hi     = { 236, 252, 255 },
		.text_dim    = { 162, 208, 218 },
		.danger      = { 255, 132, 132 },
		.modal_bg    = { 11, 24, 30 },
		.pill_bg     = { 28, 64, 78 },
	},
	{
		/* Minimalist monochrome */
		.name        = "mono",
		.drawer_bg   = { 18, 19, 21 },
		.header_bg   = { 28, 30, 34 },
		.card_bg     = { 30, 32, 36 },
		.footer_bg   = { 14, 15, 17 },
		.border      = { 196, 202, 210 },
		.sel_bg      = { 86, 92, 102 },
		.accent      = { 244, 246, 250 },
		.accent_soft = { 184, 190, 200 },
		.track_bg    = { 16, 17, 19 },
		.text_hi     = { 246, 248, 250 },
		.text_dim    = { 174, 180, 188 },
		.danger      = { 255, 126, 126 },
		.modal_bg    = { 20, 21, 24 },
		.pill_bg     = { 54, 58, 64 },
	},
};

static const RgTheme *rg_theme_find(const char *name)
{
	if (name && *name) {
		size_t n = sizeof(RG_THEMES) / sizeof(RG_THEMES[0]);
		for (size_t i = 0; i < n; i++)
			if (!strcmp(RG_THEMES[i].name, name))
				return &RG_THEMES[i];
	}
	return &RG_THEMES[0];
}

static const RgTheme *rg_theme_load(void)
{
	char line[128], val[64] = "";
	FILE *fp = fopen(THEME_CONF_PATH, "r");
	if (fp) {
		while (fgets(line, sizeof line, fp)) {
			if (!strncmp(line, "THEME=", 6)) {
				snprintf(val, sizeof val, "%.63s", line + 6);
				val[strcspn(val, " \t\r\n\"'")] = '\0';
			}
		}
		fclose(fp);
	}
	return rg_theme_find(val);
}

#endif
