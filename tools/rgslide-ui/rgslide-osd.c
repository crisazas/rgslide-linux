/* rgslide-osd: Ultra-lightweight Wayland wlr-layer-shell OSD daemon for RG Slide.
 *
 * Uses only libwayland-client (zero GTK/Cairo bloat). Listens on a Unix datagram
 * socket (/run/rgslide/osd.sock) for single-line updates:
 *   vol <0-100>       Volume pill (shows MUTE at 0%)
 *   bri <0-100>       Brightness pill
 *   hz <text>         Display refresh-rate toast (e.g. "90 Hz", "auto (120/60 Hz)")
 *   perf <text>       Performance profile toast
 *   fan <text>        Fan mode toast
 *   bt <text>         Bluetooth status toast
 *   usb <text>        USB-C mode toast
 *   shot <text>       Screenshot saved toast
 *   bat <text>        Battery alert toast
 *   msg <text>        Generic status toast
 *
 * Also checks battery capacity every 30 s while idle and emits low-battery
 * (<=15%) and critical-battery (<=5%) warnings once per discharge cycle.
 *
 * Helper mode:
 *   rgslide-osd --send "vol 65"
 *
 * Renders an ARGB8888 rounded translucent pill in ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY
 * with keyboard_interactivity=NONE and an empty input region so it never steals
 * focus or touch. After 1.6 s (or 3.0 s for battery warnings) of inactivity,
 * destroys its layer surface and wl_surface so wlroots immediately resumes
 * zero-copy Direct Scanout.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#include "lang.h"
#include "theme.h"

#define OSD_SOCK "/run/rgslide/osd.sock"
#define PANEL_OPEN_MARKER "/run/rgslide/panel.open"
#define HUD_CONF_PATH "/etc/default/rgslide-hud"
#define OSD_W 480
#define OSD_H 74
#define HUD_COMPACT_W 340
#define HUD_FULL_W 576
#define HUD_H 42
#define HUD_TICK_MS 1000
#define OSD_HIDE_MS 1700
#define OSD_ALERT_MS 3200
#define BAT_POLL_MS 30000

enum { HUD_OFF = 0, HUD_COMPACT = 1, HUD_FULL = 2 };

/* ---- Minimal inline zwlr_layer_shell_v1 / zwlr_layer_surface_v1 client bindings ---- */
struct zwlr_layer_shell_v1;
struct zwlr_layer_surface_v1;

enum {
	ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY = 3,
	ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP = 1,
	ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT = 4,
};

struct zwlr_layer_surface_v1_listener {
	void (*configure)(void *data, struct zwlr_layer_surface_v1 *surface,
			  uint32_t serial, uint32_t width, uint32_t height);
	void (*closed)(void *data, struct zwlr_layer_surface_v1 *surface);
};

static const struct wl_interface zwlr_layer_surface_v1_interface;

static const struct wl_interface *layer_shell_types[] = {
	&zwlr_layer_surface_v1_interface,
	&wl_surface_interface,
	&wl_output_interface,
	NULL,
	NULL,
};

static const struct wl_message zwlr_layer_shell_v1_requests[] = {
	{ "get_layer_surface", "no?ous", layer_shell_types },
	{ "destroy", "3", layer_shell_types + 3 },
};

static const struct wl_interface zwlr_layer_shell_v1_interface = {
	"zwlr_layer_shell_v1", 4,
	2, zwlr_layer_shell_v1_requests,
	0, NULL,
};

static const struct wl_interface *layer_surface_null_types[] = {
	NULL, NULL, NULL, NULL,
};

static const struct wl_message zwlr_layer_surface_v1_requests[] = {
	{ "set_size", "uu", layer_surface_null_types },
	{ "set_anchor", "u", layer_surface_null_types },
	{ "set_exclusive_zone", "i", layer_surface_null_types },
	{ "set_margin", "iiii", layer_surface_null_types },
	{ "set_keyboard_interactivity", "u", layer_surface_null_types },
	{ "get_popup", "o", layer_surface_null_types },
	{ "ack_configure", "u", layer_surface_null_types },
	{ "destroy", "", layer_surface_null_types },
};

static const struct wl_message zwlr_layer_surface_v1_events[] = {
	{ "configure", "uuu", layer_surface_null_types },
	{ "closed", "", layer_surface_null_types },
};

static const struct wl_interface zwlr_layer_surface_v1_interface = {
	"zwlr_layer_surface_v1", 4,
	8, zwlr_layer_surface_v1_requests,
	2, zwlr_layer_surface_v1_events,
};

static struct zwlr_layer_surface_v1 *
zwlr_layer_shell_v1_get_layer_surface(struct zwlr_layer_shell_v1 *shell,
				      struct wl_surface *surface,
				      struct wl_output *output,
				      uint32_t layer, const char *ns)
{
	return (struct zwlr_layer_surface_v1 *)wl_proxy_marshal_flags(
		(struct wl_proxy *)shell, 0, &zwlr_layer_surface_v1_interface,
		wl_proxy_get_version((struct wl_proxy *)shell), 0,
		NULL, surface, output, layer, ns);
}

static void zwlr_layer_surface_v1_set_size(struct zwlr_layer_surface_v1 *s, uint32_t w, uint32_t h)
{
	wl_proxy_marshal_flags((struct wl_proxy *)s, 0, NULL, wl_proxy_get_version((struct wl_proxy *)s), 0, w, h);
}

static void zwlr_layer_surface_v1_set_anchor(struct zwlr_layer_surface_v1 *s, uint32_t anchor)
{
	wl_proxy_marshal_flags((struct wl_proxy *)s, 1, NULL, wl_proxy_get_version((struct wl_proxy *)s), 0, anchor);
}

static void zwlr_layer_surface_v1_set_exclusive_zone(struct zwlr_layer_surface_v1 *s, int32_t zone)
{
	wl_proxy_marshal_flags((struct wl_proxy *)s, 2, NULL, wl_proxy_get_version((struct wl_proxy *)s), 0, zone);
}

static void zwlr_layer_surface_v1_set_margin(struct zwlr_layer_surface_v1 *s,
					     int32_t top, int32_t right, int32_t bottom, int32_t left)
{
	wl_proxy_marshal_flags((struct wl_proxy *)s, 3, NULL, wl_proxy_get_version((struct wl_proxy *)s), 0,
			       top, right, bottom, left);
}

static void zwlr_layer_surface_v1_set_keyboard_interactivity(struct zwlr_layer_surface_v1 *s, uint32_t mode)
{
	wl_proxy_marshal_flags((struct wl_proxy *)s, 4, NULL, wl_proxy_get_version((struct wl_proxy *)s), 0, mode);
}

static void zwlr_layer_surface_v1_ack_configure(struct zwlr_layer_surface_v1 *s, uint32_t serial)
{
	wl_proxy_marshal_flags((struct wl_proxy *)s, 6, NULL, wl_proxy_get_version((struct wl_proxy *)s), 0, serial);
}

static void zwlr_layer_surface_v1_destroy(struct zwlr_layer_surface_v1 *s)
{
	wl_proxy_marshal_flags((struct wl_proxy *)s, 7, NULL, wl_proxy_get_version((struct wl_proxy *)s),
			       WL_MARSHAL_FLAG_DESTROY);
}

static int zwlr_layer_surface_v1_add_listener(struct zwlr_layer_surface_v1 *s,
					      const struct zwlr_layer_surface_v1_listener *l, void *data)
{
	return wl_proxy_add_listener((struct wl_proxy *)s, (void (**)(void))l, data);
}

/* ---- State & rendering ---- */
static volatile sig_atomic_t g_stop = 0;
static struct wl_display *g_dpy;
static struct wl_compositor *g_comp;
static struct wl_shm *g_shm;
static struct zwlr_layer_shell_v1 *g_layer_shell;

static struct wl_surface *g_surf;
static struct zwlr_layer_surface_v1 *g_lsurf;
static struct wl_buffer *g_buf;
static uint32_t *g_pixels;
static size_t g_buf_size;
static int g_configured;
static int g_visible;
static int g_left_dock;
static int g_osd_top_margin;

/* Optional top-left performance HUD surface (destroyed when HUD_OFF) */
static struct wl_surface *g_hud_surf;
static struct zwlr_layer_surface_v1 *g_hud_lsurf;
static struct wl_buffer *g_hud_buf;
static uint32_t *g_hud_pixels;
static size_t g_hud_buf_size;
static int g_hud_w;
static int g_hud_configured;
static int g_hud_mode = HUD_OFF;

/* Active drawing canvas target (shared between OSD pill and HUD bar) */
static uint32_t *g_canvas;
static int g_cw = OSD_W, g_ch = OSD_H;

/* CPU delta state for /proc/stat */
static unsigned long long g_prev_total = 0, g_prev_idle = 0;
static int g_cpu_pct = 0;

static unsigned char *g_font_data;
static stbtt_fontinfo g_font;
static int g_has_font;

static char g_kind[16] = "vol";
static char g_text[96] = "";
static int g_pct = -1;
static const RgTheme *g_th = &RG_THEMES[0];

static int g_bat_warned_15 = 0;
static int g_bat_warned_5 = 0;

static uint64_t now_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL;
}

static void on_sig(int sig) { (void)sig; g_stop = 1; }

static void load_font(void)
{
	static const char *cands[] = {
		"/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
		"/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
		"/usr/share/fonts/noto/NotoSans-Bold.ttf",
		"/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf",
		"/usr/share/fonts/TTF/DejaVuSansMono-Bold.ttf",
		"/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf",
		NULL
	};
	for (int i = 0; cands[i]; i++) {
		FILE *f = fopen(cands[i], "rb");
		if (!f) continue;
		fseek(f, 0, SEEK_END);
		long sz = ftell(f);
		fseek(f, 0, SEEK_SET);
		if (sz <= 0 || sz > (16 << 20)) { fclose(f); continue; }
		g_font_data = malloc((size_t)sz);
		if (!g_font_data) { fclose(f); return; }
		if (fread(g_font_data, 1, (size_t)sz, f) == (size_t)sz &&
		    stbtt_InitFont(&g_font, g_font_data, 0)) {
			g_has_font = 1;
			fclose(f);
			return;
		}
		free(g_font_data);
		g_font_data = NULL;
		fclose(f);
	}
}

static int utf8_next(const char **p)
{
	const unsigned char *s = (const unsigned char *)*p;
	if (!*s) return 0;
	if (*s < 0x80) { *p += 1; return *s; }
	if ((*s & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) {
		int cp = ((*s & 0x1F) << 6) | (s[1] & 0x3F);
		*p += 2;
		return cp;
	}
	if ((*s & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
		int cp = ((*s & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F);
		*p += 3;
		return cp;
	}
	if ((*s & 0xF8) == 0xF0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80) {
		int cp = ((*s & 0x07) << 18) | ((s[1] & 0x3F) << 12) | ((s[2] & 0x3F) << 6) | (s[3] & 0x3F);
		*p += 4;
		return cp;
	}
	*p += 1;
	return '?';
}

static inline void blend_px(int x, int y, uint8_t a, uint8_t r, uint8_t g, uint8_t b)
{
	if (!g_canvas || x < 0 || y < 0 || x >= g_cw || y >= g_ch || !a) return;
	uint32_t dst = g_canvas[y * g_cw + x];
	uint8_t da = (dst >> 24) & 0xff, dr = (dst >> 16) & 0xff, dg = (dst >> 8) & 0xff, db = dst & 0xff;
	uint8_t inv = 255 - a;
	uint8_t oa = (uint8_t)(a + (da * inv + 127) / 255);
	uint8_t or_ = (uint8_t)((r * a + dr * inv + 127) / 255);
	uint8_t og = (uint8_t)((g * a + dg * inv + 127) / 255);
	uint8_t ob = (uint8_t)((b * a + db * inv + 127) / 255);
	g_canvas[y * g_cw + x] = ((uint32_t)oa << 24) | ((uint32_t)or_ << 16) | ((uint32_t)og << 8) | ob;
}

static void fill_rrect(int rx, int ry, int rw, int rh, int rad, uint8_t a, uint8_t r, uint8_t g, uint8_t b)
{
	if (rw <= 0 || rh <= 0) return;
	if (rad * 2 > rw) rad = rw / 2;
	if (rad * 2 > rh) rad = rh / 2;
	for (int y = ry; y < ry + rh; y++) {
		for (int x = rx; x < rx + rw; x++) {
			int dx = 0, dy = 0;
			if (x < rx + rad) dx = (rx + rad) - x;
			else if (x >= rx + rw - rad) dx = x - (rx + rw - rad - 1);
			if (y < ry + rad) dy = (ry + rad) - y;
			else if (y >= ry + rh - rad) dy = y - (ry + rh - rad - 1);
			if (dx * dx + dy * dy <= rad * rad)
				blend_px(x, y, a, r, g, b);
		}
	}
}

static float measure_text(float px, const char *s)
{
	if (!g_has_font || !s) return 0.0f;
	float scale = stbtt_ScaleForPixelHeight(&g_font, px);
	float w = 0.0f;
	while (*s) {
		int cp = utf8_next(&s);
		int adv, lsb;
		stbtt_GetCodepointHMetrics(&g_font, cp, &adv, &lsb);
		w += adv * scale;
	}
	return w;
}

static void draw_text_clipped(int x, int baseline_y, float px, int max_x, const char *s,
			      uint8_t r, uint8_t g, uint8_t b)
{
	if (!g_has_font || !s) return;
	float scale = stbtt_ScaleForPixelHeight(&g_font, px);
	float cur_x = (float)x;
	while (*s) {
		int cp = utf8_next(&s);
		int adv, lsb, x0, y0, x1, y1;
		stbtt_GetCodepointHMetrics(&g_font, cp, &adv, &lsb);
		stbtt_GetCodepointBitmapBox(&g_font, cp, scale, scale, &x0, &y0, &x1, &y1);
		if (max_x > 0 && cur_x + adv * scale > (float)max_x) break;
		int gw = x1 - x0, gh = y1 - y0;
		if (gw > 0 && gh > 0) {
			unsigned char *bmp = malloc((size_t)(gw * gh));
			if (bmp) {
				stbtt_MakeCodepointBitmap(&g_font, bmp, gw, gh, gw, scale, scale, cp);
				for (int py = 0; py < gh; py++)
					for (int px_i = 0; px_i < gw; px_i++) {
						uint8_t al = bmp[py * gw + px_i];
						if (al) blend_px((int)cur_x + x0 + px_i, baseline_y + y0 + py, al, r, g, b);
					}
				free(bmp);
			}
		}
		cur_x += adv * scale;
	}
}

static void badge_style(const char *kind, const char **tag, uint8_t *r, uint8_t *g, uint8_t *b)
{
	if (!strcmp(kind, "hz"))         { *tag = "HZ";    *r = 72;  *g = 210; *b = 255; }
	else if (!strcmp(kind, "perf"))  { *tag = "PERF";  *r = 255; *g = 172; *b = 64;  }
	else if (!strcmp(kind, "fan"))   { *tag = "FAN";   *r = 76;  *g = 224; *b = 186; }
	else if (!strcmp(kind, "bt"))    { *tag = "BT";    *r = 96;  *g = 164; *b = 255; }
	else if (!strcmp(kind, "usb"))   { *tag = "USB";   *r = 188; *g = 136; *b = 255; }
	else if (!strcmp(kind, "shot"))  { *tag = "SHOT";  *r = 104; *g = 232; *b = 148; }
	else if (!strcmp(kind, "bat"))   { *tag = "BAT";   *r = 255; *g = 96;  *b = 96;  }
	else if (!strcmp(kind, "theme")) { *tag = "THEME"; *r = g_th->accent.r; *g = g_th->accent.g; *b = g_th->accent.b; }
	else                             { *tag = NULL;    *r = g_th->accent.r; *g = g_th->accent.g; *b = g_th->accent.b; }
}

static void draw_osd(void)
{
	if (!g_pixels) return;
	g_canvas = g_pixels;
	g_cw = OSD_W;
	g_ch = OSD_H;
	memset(g_pixels, 0, g_buf_size);

	uint8_t br = g_th->border.r, bg = g_th->border.g, bb = g_th->border.b;
	const char *tag = NULL;
	uint8_t ar = g_th->accent.r, ag = g_th->accent.g, ab = g_th->accent.b;
	if (g_pct < 0) {
		badge_style(g_kind, &tag, &ar, &ag, &ab);
		if (!strcmp(g_kind, "bat")) { br = 210; bg = 68; bb = 68; }
		else if (tag && strcmp(g_kind, "theme") != 0) {
			br = (uint8_t)(ar / 2 + 24);
			bg = (uint8_t)(ag / 2 + 24);
			bb = (uint8_t)(ab / 2 + 24);
		}
	}

	/* Outer border + translucent themed glass pill */
	fill_rrect(0, 0, OSD_W, OSD_H, 20, 232, br, bg, bb);
	fill_rrect(2, 2, OSD_W - 4, OSD_H - 4, 18, 240,
		   g_th->modal_bg.r, g_th->modal_bg.g, g_th->modal_bg.b);

	if (g_pct >= 0) {
		int pct = g_pct < 0 ? 0 : (g_pct > 100 ? 100 : g_pct);
		int is_bri = (strcmp(g_kind, "bri") == 0);
		int is_mute = (!is_bri && pct == 0);
		const char *ltag = is_bri ? "BRI" : (is_mute ? "MUTE" : "VOL");

		draw_text_clipped(22, 46, 25.0f, 108, ltag,
				  is_mute ? 250 : (is_bri ? 255 : g_th->accent.r),
				  is_mute ? 112 : (is_bri ? 214 : g_th->accent.g),
				  is_mute ? 112 : (is_bri ? 92  : g_th->accent.b));

		int bx = 112, by = 27, bw = 270, bh = 20;
		fill_rrect(bx, by, bw, bh, 10, 255,
			   g_th->track_bg.r + 18, g_th->track_bg.g + 22, g_th->track_bg.b + 28);
		int fw = (bw * pct) / 100;
		if (fw > 0) {
			if (fw < 18) fw = 18;
			if (fw > bw) fw = bw;
			if (is_bri)
				fill_rrect(bx, by, fw, bh, 10, 255, 250, 198, 74);
			else
				fill_rrect(bx, by, fw, bh, 10, 255,
					   g_th->accent.r, g_th->accent.g, g_th->accent.b);
		}

		char pbuf[16];
		snprintf(pbuf, sizeof pbuf, "%3d%%", pct);
		draw_text_clipped(394, 46, 25.0f, OSD_W - 16, pbuf,
				  g_th->text_hi.r, g_th->text_hi.g, g_th->text_hi.b);
	} else if (tag) {
		/* Accent badge on the left + crisp label text */
		int bw = (int)measure_text(21.0f, tag) + 30;
		if (bw < 76) bw = 76;
		if (bw > 118) bw = 118;
		fill_rrect(18, 17, bw, 40, 12, 62, ar, ag, ab);
		float tw = measure_text(21.0f, tag);
		int tx = 18 + (bw - (int)tw) / 2;
		draw_text_clipped(tx, 44, 21.0f, 18 + bw - 4, tag, ar, ag, ab);

		int lx = 18 + bw + 18;
		float fsz = 25.0f;
		if (measure_text(fsz, g_text) > (float)(OSD_W - lx - 18))
			fsz = 21.0f;
		draw_text_clipped(lx, 46, fsz, OSD_W - 16, g_text,
				  g_th->text_hi.r, g_th->text_hi.g, g_th->text_hi.b);
	} else {
		float fsz = 25.0f;
		float tw = measure_text(fsz, g_text);
		if (tw > (float)(OSD_W - 44)) {
			fsz = 21.0f;
			tw = measure_text(fsz, g_text);
		}
		int tx = (tw < (float)(OSD_W - 44)) ? (OSD_W - (int)tw) / 2 : 22;
		draw_text_clipped(tx, 46, fsz, OSD_W - 18, g_text,
				  g_th->text_hi.r, g_th->text_hi.g, g_th->text_hi.b);
	}
}

static int create_shm_buffer(void)
{
	if (g_buf) return 0;
	int stride = OSD_W * 4;
	g_buf_size = (size_t)stride * OSD_H;
	int fd = memfd_create("rgslide-osd", MFD_CLOEXEC);
	if (fd < 0) return -1;
	if (ftruncate(fd, (off_t)g_buf_size) < 0) { close(fd); return -1; }
	g_pixels = mmap(NULL, g_buf_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (g_pixels == MAP_FAILED) { g_pixels = NULL; close(fd); return -1; }
	struct wl_shm_pool *pool = wl_shm_create_pool(g_shm, fd, (int32_t)g_buf_size);
	g_buf = wl_shm_pool_create_buffer(pool, 0, OSD_W, OSD_H, stride, WL_SHM_FORMAT_ARGB8888);
	wl_shm_pool_destroy(pool);
	close(fd);
	return g_buf ? 0 : -1;
}

static void hide_osd(void)
{
	if (!g_visible) return;
	if (g_lsurf) { zwlr_layer_surface_v1_destroy(g_lsurf); g_lsurf = NULL; }
	if (g_surf) { wl_surface_destroy(g_surf); g_surf = NULL; }
	g_configured = 0;
	g_visible = 0;
	wl_display_flush(g_dpy);
}

static void on_configure(void *data, struct zwlr_layer_surface_v1 *s,
			 uint32_t serial, uint32_t w, uint32_t h)
{
	(void)data; (void)w; (void)h;
	zwlr_layer_surface_v1_ack_configure(s, serial);
	g_configured = 1;
	if (g_surf && g_buf) {
		draw_osd();
		wl_surface_attach(g_surf, g_buf, 0, 0);
		wl_surface_damage_buffer(g_surf, 0, 0, OSD_W, OSD_H);
		wl_surface_commit(g_surf);
	}
}

static void on_closed(void *data, struct zwlr_layer_surface_v1 *s)
{
	(void)data; (void)s;
	hide_osd();
}

static const struct zwlr_layer_surface_v1_listener g_lsurf_listener = {
	.configure = on_configure,
	.closed = on_closed,
};

static void show_osd(void)
{
	if (!g_comp || !g_shm || !g_layer_shell) return;
	if (create_shm_buffer() < 0) return;

	/* Dock cleanly on the free left half whenever rgslide-panel is open so
	 * notifications NEVER overlap the right-side Quick Access drawer. */
	int want_left = (access(PANEL_OPEN_MARKER, F_OK) == 0);
	int want_top = (g_hud_mode != HUD_OFF) ? 68 : 24;
	if (g_visible && (want_left != g_left_dock || want_top != g_osd_top_margin))
		hide_osd();

	if (!g_visible) {
		g_surf = wl_compositor_create_surface(g_comp);
		if (!g_surf) return;
		/* Empty input region so touch/pointer always passes through to the game */
		struct wl_region *empty = wl_compositor_create_region(g_comp);
		if (empty) {
			wl_surface_set_input_region(g_surf, empty);
			wl_region_destroy(empty);
		}
		g_lsurf = zwlr_layer_shell_v1_get_layer_surface(
			g_layer_shell, g_surf, NULL, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "rgslide-osd");
		if (!g_lsurf) { wl_surface_destroy(g_surf); g_surf = NULL; return; }
		zwlr_layer_surface_v1_set_size(g_lsurf, OSD_W, OSD_H);
		if (want_left) {
			zwlr_layer_surface_v1_set_anchor(
				g_lsurf, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT);
			zwlr_layer_surface_v1_set_margin(g_lsurf, want_top, 0, 0, 60);
		} else {
			zwlr_layer_surface_v1_set_anchor(g_lsurf, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP);
			zwlr_layer_surface_v1_set_margin(g_lsurf, want_top, 0, 0, 0);
		}
		zwlr_layer_surface_v1_set_exclusive_zone(g_lsurf, 0);
		zwlr_layer_surface_v1_set_keyboard_interactivity(g_lsurf, 0);
		zwlr_layer_surface_v1_add_listener(g_lsurf, &g_lsurf_listener, NULL);
		wl_surface_commit(g_surf);
		g_visible = 1;
		g_left_dock = want_left;
		g_osd_top_margin = want_top;
		g_configured = 0;
		wl_display_flush(g_dpy);
	} else if (g_configured && g_surf && g_buf) {
		draw_osd();
		wl_surface_attach(g_surf, g_buf, 0, 0);
		wl_surface_damage_buffer(g_surf, 0, 0, OSD_W, OSD_H);
		wl_surface_commit(g_surf);
		wl_display_flush(g_dpy);
	}
}

static int read_sysfs_str(const char *path, char *out, size_t cap)
{
	FILE *f = fopen(path, "r");
	if (!f) return -1;
	if (!fgets(out, (int)cap, f)) { fclose(f); return -1; }
	fclose(f);
	out[strcspn(out, "\r\n")] = '\0';
	return 0;
}

static int check_battery_alert(uint64_t *hide_at)
{
	static const char *ps_dirs[] = {
		"/sys/class/power_supply/battery",
		"/sys/class/power_supply/sc27xx-fgu",
		NULL
	};
	char cap_s[16], st_s[32], path[128];
	int cap = -1;
	int discharging = 0;

	for (int i = 0; ps_dirs[i]; i++) {
		snprintf(path, sizeof path, "%s/capacity", ps_dirs[i]);
		if (read_sysfs_str(path, cap_s, sizeof cap_s) != 0) continue;
		cap = atoi(cap_s);
		snprintf(path, sizeof path, "%s/status", ps_dirs[i]);
		if (read_sysfs_str(path, st_s, sizeof st_s) == 0 &&
		    !strcasecmp(st_s, "Discharging"))
			discharging = 1;
		break;
	}
	if (cap < 0) return 0;

	if (!discharging) {
		if (cap > 8) g_bat_warned_5 = 0;
		if (cap > 18) g_bat_warned_15 = 0;
		return 0;
	}

	if (cap <= 5 && !g_bat_warned_5) {
		g_bat_warned_5 = 1;
		g_bat_warned_15 = 1;
		strcpy(g_kind, "bat");
		g_pct = -1;
		snprintf(g_text, sizeof g_text, "%s (%d%%)", tr("Bateria critica"), cap);
		*hide_at = now_ms() + OSD_ALERT_MS;
		show_osd();
		return 1;
	}
	if (cap <= 15 && !g_bat_warned_15) {
		g_bat_warned_15 = 1;
		strcpy(g_kind, "bat");
		g_pct = -1;
		snprintf(g_text, sizeof g_text, "%s (%d%%)", tr("Bateria baja"), cap);
		*hide_at = now_ms() + OSD_ALERT_MS;
		show_osd();
		return 1;
	}
	return 0;
}

static void on_global(void *data, struct wl_registry *reg, uint32_t name,
		      const char *iface, uint32_t ver)
{
	(void)data;
	if (!strcmp(iface, wl_compositor_interface.name))
		g_comp = wl_registry_bind(reg, name, &wl_compositor_interface, ver < 4 ? ver : 4);
	else if (!strcmp(iface, wl_shm_interface.name))
		g_shm = wl_registry_bind(reg, name, &wl_shm_interface, 1);
	else if (!strcmp(iface, zwlr_layer_shell_v1_interface.name))
		g_layer_shell = wl_registry_bind(reg, name, &zwlr_layer_shell_v1_interface, ver < 4 ? ver : 4);
}

static void on_global_remove(void *data, struct wl_registry *reg, uint32_t name)
{
	(void)data; (void)reg; (void)name;
}

static const struct wl_registry_listener g_reg_listener = {
	.global = on_global,
	.global_remove = on_global_remove,
};

static int send_msg(const char *msg)
{
	int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK, 0);
	if (fd < 0) return 1;
	struct sockaddr_un sa;
	memset(&sa, 0, sizeof sa);
	sa.sun_family = AF_UNIX;
	strncpy(sa.sun_path, OSD_SOCK, sizeof sa.sun_path - 1);
	(void)sendto(fd, msg, strlen(msg), MSG_DONTWAIT, (struct sockaddr *)&sa, sizeof sa);
	close(fd);
	return 0;
}

static int parse_hud_mode(const char *s)
{
	if (!s) return HUD_OFF;
	if (!strcmp(s, "compact")) return HUD_COMPACT;
	if (!strcmp(s, "full")) return HUD_FULL;
	return HUD_OFF;
}

static int load_hud_mode(void)
{
	char line[128], val[32] = "";
	FILE *f = fopen(HUD_CONF_PATH, "r");
	if (f) {
		while (fgets(line, sizeof line, f)) {
			if (!strncmp(line, "HUD=", 4)) {
				snprintf(val, sizeof val, "%.31s", line + 4);
				val[strcspn(val, " \t\r\n\"'")] = '\0';
			}
		}
		fclose(f);
	}
	return parse_hud_mode(val);
}

static void sample_cpu_pct(void)
{
	FILE *f = fopen("/proc/stat", "r");
	if (!f) return;
	unsigned long long u = 0, ni = 0, sy = 0, id = 0, io = 0, ir = 0, si = 0, st = 0;
	if (fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu",
		   &u, &ni, &sy, &id, &io, &ir, &si, &st) >= 4) {
		unsigned long long idle = id + io;
		unsigned long long total = u + ni + sy + idle + ir + si + st;
		if (g_prev_total > 0 && total > g_prev_total) {
			unsigned long long dt = total - g_prev_total;
			unsigned long long di = idle - g_prev_idle;
			int pct = (int)(((dt - di) * 100ULL + dt / 2) / dt);
			if (pct < 0) pct = 0;
			if (pct > 100) pct = 100;
			g_cpu_pct = pct;
		}
		g_prev_total = total;
		g_prev_idle = idle;
	}
	fclose(f);
}

static int read_thermal_c(const char *wanted_prefix)
{
	char path[128], typ[64], val[32];
	for (int i = 0; i < 16; i++) {
		snprintf(path, sizeof path, "/sys/class/thermal/thermal_zone%d/type", i);
		if (read_sysfs_str(path, typ, sizeof typ) != 0) continue;
		if (strncmp(typ, wanted_prefix, strlen(wanted_prefix)) == 0) {
			snprintf(path, sizeof path, "/sys/class/thermal/thermal_zone%d/temp", i);
			if (read_sysfs_str(path, val, sizeof val) == 0)
				return atoi(val) / 1000;
		}
	}
	return -1;
}

static int read_max_cpu_mhz(void)
{
	static const int cpus[3] = { 0, 4, 7 };
	int mx = 0;
	char path[96], val[32];
	for (int i = 0; i < 3; i++) {
		snprintf(path, sizeof path, "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_cur_freq", cpus[i]);
		if (read_sysfs_str(path, val, sizeof val) == 0) {
			int mhz = atoi(val) / 1000;
			if (mhz > mx) mx = mhz;
		}
	}
	return mx;
}

static void read_battery_metrics(int *cap_out, int *mw_out, int *chg_out)
{
	static const char *ps_dirs[] = {
		"/sys/class/power_supply/battery",
		"/sys/class/power_supply/sc27xx-fgu",
		NULL
	};
	*cap_out = -1;
	*mw_out = 0;
	*chg_out = 0;
	char path[128], s[32];
	for (int i = 0; ps_dirs[i]; i++) {
		snprintf(path, sizeof path, "%s/capacity", ps_dirs[i]);
		if (read_sysfs_str(path, s, sizeof s) != 0) continue;
		*cap_out = atoi(s);
		snprintf(path, sizeof path, "%s/status", ps_dirs[i]);
		if (read_sysfs_str(path, s, sizeof s) == 0 && !strcasecmp(s, "Charging"))
			*chg_out = 1;
		long long uv = 0, ua = 0;
		snprintf(path, sizeof path, "%s/voltage_now", ps_dirs[i]);
		if (read_sysfs_str(path, s, sizeof s) == 0) uv = atoll(s);
		snprintf(path, sizeof path, "%s/current_now", ps_dirs[i]);
		if (read_sysfs_str(path, s, sizeof s) == 0) ua = atoll(s);
		if (uv > 0 && ua != 0) {
			long long mw = (uv / 1000) * (llabs(ua) / 1000) / 1000;
			*mw_out = (int)mw;
		}
		return;
	}
}

static int read_ram_used_mb(void)
{
	FILE *f = fopen("/proc/meminfo", "r");
	if (!f) return -1;
	unsigned long long total = 0, avail = 0;
	char line[128];
	while (fgets(line, sizeof line, f)) {
		if (!strncmp(line, "MemTotal:", 9)) sscanf(line + 9, "%llu", &total);
		else if (!strncmp(line, "MemAvailable:", 13)) sscanf(line + 13, "%llu", &avail);
	}
	fclose(f);
	if (total == 0 || avail > total) return -1;
	return (int)((total - avail) / 1024ULL);
}

static void draw_hud(void)
{
	if (!g_hud_pixels || g_hud_w <= 0) return;
	sample_cpu_pct();
	int soc_c = read_thermal_c("big7-thmzone");
	if (soc_c < 0) soc_c = read_thermal_c("soc-thmzone");
	int cpu_mhz = read_max_cpu_mhz();
	int ram_mb = read_ram_used_mb();
	int bat_cap = -1, bat_mw = 0, bat_chg = 0;
	read_battery_metrics(&bat_cap, &bat_mw, &bat_chg);

	g_canvas = g_hud_pixels;
	g_cw = g_hud_w;
	g_ch = HUD_H;
	memset(g_hud_pixels, 0, g_hud_buf_size);

	/* Sleek translucent bar themed with active theme */
	fill_rrect(0, 0, g_hud_w, HUD_H, 12, 200, g_th->border.r, g_th->border.g, g_th->border.b);
	fill_rrect(1, 1, g_hud_w - 2, HUD_H - 2, 11, 215,
		   g_th->modal_bg.r, g_th->modal_bg.g, g_th->modal_bg.b);

	uint8_t tr_c = g_th->text_hi.r, tg_c = g_th->text_hi.g, tb_c = g_th->text_hi.b;
	uint8_t ar = g_th->accent.r, ag = g_th->accent.g, ab = g_th->accent.b;
	uint8_t temp_r = tr_c, temp_g = tg_c, temp_b = tb_c;
	if (soc_c >= 82) { temp_r = 255; temp_g = 96; temp_b = 96; }
	else if (soc_c >= 70) { temp_r = 255; temp_g = 196; temp_b = 84; }

	char seg[64];
	int x = 14;
	if (g_hud_mode == HUD_COMPACT) {
		draw_text_clipped(x, 27, 18.0f, g_hud_w - 10, "CPU", ar, ag, ab);
		x += 44;
		snprintf(seg, sizeof seg, "%2d%%", g_cpu_pct);
		draw_text_clipped(x, 27, 18.0f, g_hud_w - 10, seg, tr_c, tg_c, tb_c);
		x += 58;

		snprintf(seg, sizeof seg, "%dC", soc_c >= 0 ? soc_c : 0);
		draw_text_clipped(x, 27, 18.0f, g_hud_w - 10, "SOC", ar, ag, ab);
		x += 44;
		draw_text_clipped(x, 27, 18.0f, g_hud_w - 10, seg, temp_r, temp_g, temp_b);
		x += 58;

		draw_text_clipped(x, 27, 18.0f, g_hud_w - 10, "BAT", ar, ag, ab);
		x += 42;
		snprintf(seg, sizeof seg, "%d%%", bat_cap >= 0 ? bat_cap : 0);
		draw_text_clipped(x, 27, 18.0f, g_hud_w - 10, seg, tr_c, tg_c, tb_c);
	} else {
		draw_text_clipped(x, 27, 16.5f, g_hud_w - 10, "CPU", ar, ag, ab);
		x += 38;
		snprintf(seg, sizeof seg, "%2d%% %.1fGHz", g_cpu_pct, (double)cpu_mhz / 1000.0);
		draw_text_clipped(x, 27, 16.5f, g_hud_w - 10, seg, tr_c, tg_c, tb_c);
		x += 120;

		draw_text_clipped(x, 27, 16.5f, g_hud_w - 10, "SOC", ar, ag, ab);
		x += 38;
		snprintf(seg, sizeof seg, "%dC", soc_c >= 0 ? soc_c : 0);
		draw_text_clipped(x, 27, 16.5f, g_hud_w - 10, seg, temp_r, temp_g, temp_b);
		x += 46;

		draw_text_clipped(x, 27, 16.5f, g_hud_w - 10, "RAM", ar, ag, ab);
		x += 42;
		if (ram_mb >= 1024)
			snprintf(seg, sizeof seg, "%.1fG", (double)ram_mb / 1024.0);
		else if (ram_mb >= 0)
			snprintf(seg, sizeof seg, "%dM", ram_mb);
		else
			snprintf(seg, sizeof seg, "?");
		draw_text_clipped(x, 27, 16.5f, g_hud_w - 10, seg, tr_c, tg_c, tb_c);
		x += 62;

		draw_text_clipped(x, 27, 16.5f, g_hud_w - 10, "BAT", ar, ag, ab);
		x += 38;
		if (bat_mw > 0)
			snprintf(seg, sizeof seg, "%d%% %c%.1fW", bat_cap >= 0 ? bat_cap : 0,
				 bat_chg ? '+' : '-', (double)bat_mw / 1000.0);
		else
			snprintf(seg, sizeof seg, "%d%%", bat_cap >= 0 ? bat_cap : 0);
		draw_text_clipped(x, 27, 16.5f, g_hud_w - 10, seg, tr_c, tg_c, tb_c);
	}
}

static void hide_hud(void)
{
	if (g_hud_lsurf) { zwlr_layer_surface_v1_destroy(g_hud_lsurf); g_hud_lsurf = NULL; }
	if (g_hud_surf) { wl_surface_destroy(g_hud_surf); g_hud_surf = NULL; }
	if (g_hud_buf) { wl_buffer_destroy(g_hud_buf); g_hud_buf = NULL; }
	if (g_hud_pixels) { munmap(g_hud_pixels, g_hud_buf_size); g_hud_pixels = NULL; }
	g_hud_buf_size = 0;
	g_hud_w = 0;
	g_hud_configured = 0;
	if (g_dpy) wl_display_flush(g_dpy);
}

static void on_hud_configure(void *data, struct zwlr_layer_surface_v1 *s,
			     uint32_t serial, uint32_t w, uint32_t h)
{
	(void)data; (void)w; (void)h;
	zwlr_layer_surface_v1_ack_configure(s, serial);
	g_hud_configured = 1;
	if (g_hud_surf && g_hud_buf) {
		draw_hud();
		wl_surface_attach(g_hud_surf, g_hud_buf, 0, 0);
		wl_surface_damage_buffer(g_hud_surf, 0, 0, g_hud_w, HUD_H);
		wl_surface_commit(g_hud_surf);
	}
}

static void on_hud_closed(void *data, struct zwlr_layer_surface_v1 *s)
{
	(void)data; (void)s;
	g_hud_mode = HUD_OFF;
	hide_hud();
}

static const struct zwlr_layer_surface_v1_listener g_hud_listener = {
	.configure = on_hud_configure,
	.closed = on_hud_closed,
};

static void update_hud(void)
{
	if (!g_comp || !g_shm || !g_layer_shell) return;
	if (g_hud_mode == HUD_OFF) {
		if (g_hud_surf) hide_hud();
		return;
	}
	int want_w = (g_hud_mode == HUD_FULL) ? HUD_FULL_W : HUD_COMPACT_W;
	if (g_hud_surf && g_hud_w != want_w)
		hide_hud();

	if (!g_hud_surf) {
		int stride = want_w * 4;
		g_hud_buf_size = (size_t)stride * HUD_H;
		int fd = memfd_create("rgslide-hud", MFD_CLOEXEC);
		if (fd < 0) return;
		if (ftruncate(fd, (off_t)g_hud_buf_size) < 0) { close(fd); return; }
		g_hud_pixels = mmap(NULL, g_hud_buf_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
		if (g_hud_pixels == MAP_FAILED) { g_hud_pixels = NULL; close(fd); return; }
		struct wl_shm_pool *pool = wl_shm_create_pool(g_shm, fd, (int32_t)g_hud_buf_size);
		g_hud_buf = wl_shm_pool_create_buffer(pool, 0, want_w, HUD_H, stride, WL_SHM_FORMAT_ARGB8888);
		wl_shm_pool_destroy(pool);
		close(fd);
		if (!g_hud_buf) { hide_hud(); return; }
		g_hud_w = want_w;

		g_hud_surf = wl_compositor_create_surface(g_comp);
		if (!g_hud_surf) { hide_hud(); return; }
		struct wl_region *empty = wl_compositor_create_region(g_comp);
		if (empty) {
			wl_surface_set_input_region(g_hud_surf, empty);
			wl_region_destroy(empty);
		}
		g_hud_lsurf = zwlr_layer_shell_v1_get_layer_surface(
			g_layer_shell, g_hud_surf, NULL, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "rgslide-hud");
		if (!g_hud_lsurf) { hide_hud(); return; }
		zwlr_layer_surface_v1_set_size(g_hud_lsurf, (uint32_t)want_w, HUD_H);
		zwlr_layer_surface_v1_set_anchor(
			g_hud_lsurf, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT);
		zwlr_layer_surface_v1_set_margin(g_hud_lsurf, 14, 0, 0, 16);
		zwlr_layer_surface_v1_set_exclusive_zone(g_hud_lsurf, 0);
		zwlr_layer_surface_v1_set_keyboard_interactivity(g_hud_lsurf, 0);
		zwlr_layer_surface_v1_add_listener(g_hud_lsurf, &g_hud_listener, NULL);
		wl_surface_commit(g_hud_surf);
		g_hud_configured = 0;
		wl_display_flush(g_dpy);
	} else if (g_hud_configured && g_hud_buf) {
		draw_hud();
		wl_surface_attach(g_hud_surf, g_hud_buf, 0, 0);
		wl_surface_damage_buffer(g_hud_surf, 0, 0, g_hud_w, HUD_H);
		wl_surface_commit(g_hud_surf);
		wl_display_flush(g_dpy);
	}
}

int main(int argc, char **argv)
{
	(void)lang_cols;
	if (argc >= 3 && !strcmp(argv[1], "--send"))
		return send_msg(argv[2]);

	signal(SIGINT, on_sig);
	signal(SIGTERM, on_sig);
	signal(SIGPIPE, SIG_IGN);

	lang_init();
	g_th = rg_theme_load();
	g_hud_mode = load_hud_mode();
	load_font();

	g_dpy = wl_display_connect(NULL);
	if (!g_dpy) {
		fprintf(stderr, "rgslide-osd: cannot connect to Wayland display\n");
		return 1;
	}
	struct wl_registry *reg = wl_display_get_registry(g_dpy);
	wl_registry_add_listener(reg, &g_reg_listener, NULL);
	wl_display_roundtrip(g_dpy);
	if (!g_comp || !g_shm || !g_layer_shell) {
		fprintf(stderr, "rgslide-osd: compositor lacks wlr-layer-shell or wl_shm\n");
		wl_display_disconnect(g_dpy);
		return 1;
	}

	mkdir("/run/rgslide", 0775);
	unlink(OSD_SOCK);
	int sfd = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
	if (sfd < 0) return 1;
	struct sockaddr_un sa;
	memset(&sa, 0, sizeof sa);
	sa.sun_family = AF_UNIX;
	strncpy(sa.sun_path, OSD_SOCK, sizeof sa.sun_path - 1);
	if (bind(sfd, (struct sockaddr *)&sa, sizeof sa) < 0) {
		fprintf(stderr, "rgslide-osd: bind(%s): %s\n", OSD_SOCK, strerror(errno));
		close(sfd);
		return 1;
	}
	chmod(OSD_SOCK, 0666);

	int wlfd = wl_display_get_fd(g_dpy);
	uint64_t hide_at = 0;
	uint64_t next_bat = now_ms() + 10000;
	uint64_t next_hud = now_ms();
	if (g_hud_mode != HUD_OFF) {
		sample_cpu_pct();
		update_hud();
		next_hud = now_ms() + HUD_TICK_MS;
	}

	while (!g_stop) {
		while (wl_display_prepare_read(g_dpy) != 0)
			wl_display_dispatch_pending(g_dpy);
		if (wl_display_flush(g_dpy) < 0 && errno != EAGAIN) {
			wl_display_cancel_read(g_dpy);
			break;
		}

		uint64_t t = now_ms();
		int timeout = (t >= next_bat) ? 0 : (int)(next_bat - t);
		if (g_visible) {
			int rem = (t >= hide_at) ? 0 : (int)(hide_at - t);
			if (rem < timeout) timeout = rem;
		}
		if (g_hud_mode != HUD_OFF) {
			int rem = (t >= next_hud) ? 0 : (int)(next_hud - t);
			if (rem < timeout) timeout = rem;
		}

		struct pollfd pfds[2] = {
			{ .fd = wlfd, .events = POLLIN },
			{ .fd = sfd, .events = POLLIN },
		};
		int pr = poll(pfds, 2, timeout);
		if (pr < 0) {
			wl_display_cancel_read(g_dpy);
			if (errno == EINTR) continue;
			break;
		}

		if (pfds[0].revents & (POLLERR | POLLHUP)) {
			wl_display_cancel_read(g_dpy);
			break;
		}
		if (pfds[0].revents & POLLIN) {
			if (wl_display_read_events(g_dpy) < 0) break;
			if (wl_display_dispatch_pending(g_dpy) < 0) break;
		} else {
			wl_display_cancel_read(g_dpy);
		}

		if (pfds[1].revents & POLLIN) {
			char buf[160];
			ssize_t n;
			int updated = 0;
			int dur = OSD_HIDE_MS;
			while ((n = recv(sfd, buf, sizeof buf - 1, MSG_DONTWAIT)) > 0) {
				buf[n] = '\0';
				while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) buf[--n] = '\0';
				char *sp = strchr(buf, ' ');
				if (!sp || sp == buf) continue;
				*sp = '\0';
				const char *kind = buf;
				const char *arg = sp + 1;
				if (!strcmp(kind, "vol") || !strcmp(kind, "bri")) {
					snprintf(g_kind, sizeof g_kind, "%.15s", kind);
					g_pct = atoi(arg);
					updated = 1;
					dur = OSD_HIDE_MS;
				} else if (!strcmp(kind, "theme")) {
					g_th = rg_theme_find(arg);
					strcpy(g_kind, "theme");
					g_pct = -1;
					snprintf(g_text, sizeof g_text, "%.95s", tr(arg));
					updated = 1;
					dur = OSD_HIDE_MS;
					if (g_hud_mode != HUD_OFF) update_hud();
				} else if (!strcmp(kind, "hud")) {
					g_hud_mode = parse_hud_mode(arg);
					if (g_hud_mode != HUD_OFF) {
						sample_cpu_pct();
						update_hud();
						next_hud = now_ms() + HUD_TICK_MS;
					} else {
						hide_hud();
					}
					strcpy(g_kind, "perf");
					g_pct = -1;
					snprintf(g_text, sizeof g_text, "HUD: %.60s", tr(arg));
					updated = 1;
					dur = OSD_HIDE_MS;
				} else if (!strcmp(kind, "hz") || !strcmp(kind, "perf") ||
					   !strcmp(kind, "fan") || !strcmp(kind, "bt") ||
					   !strcmp(kind, "usb") || !strcmp(kind, "shot") ||
					   !strcmp(kind, "bat") || !strcmp(kind, "msg")) {
					snprintf(g_kind, sizeof g_kind, "%.15s", kind);
					g_pct = -1;
					snprintf(g_text, sizeof g_text, "%.95s", arg);
					updated = 1;
					dur = (!strcmp(kind, "bat") || !strcmp(kind, "shot"))
						? OSD_ALERT_MS : OSD_HIDE_MS;
				}
			}
			if (updated) {
				hide_at = now_ms() + (uint64_t)dur;
				show_osd();
			}
		}

		t = now_ms();
		if (g_visible && t >= hide_at)
			hide_osd();
		if (g_hud_mode != HUD_OFF && t >= next_hud) {
			next_hud = t + HUD_TICK_MS;
			update_hud();
		}
		if (t >= next_bat) {
			next_bat = t + BAT_POLL_MS;
			if (!g_visible)
				check_battery_alert(&hide_at);
		}
	}

	hide_hud();
	hide_osd();
	if (g_buf) wl_buffer_destroy(g_buf);
	if (g_pixels) munmap(g_pixels, g_buf_size);
	unlink(OSD_SOCK);
	close(sfd);
	wl_display_disconnect(g_dpy);
	free(g_font_data);
	return 0;
}
