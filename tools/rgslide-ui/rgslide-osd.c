/* rgslide-osd: Ultra-lightweight Wayland wlr-layer-shell OSD daemon for RG Slide.
 *
 * Uses only libwayland-client (zero GTK/Cairo bloat). Listens on a Unix datagram
 * socket (/run/rgslide/osd.sock) for single-line updates:
 *   vol <0-100>       Volume pill (shows MUTE at 0%)
 *   bri <0-100>       Brightness pill
 *   msg <text>        Generic short status toast (e.g. "120 Hz")
 *
 * Helper mode:
 *   rgslide-osd --send "vol 65"
 *
 * Renders an ARGB8888 rounded translucent pill in ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY
 * with keyboard_interactivity=NONE and an empty input region so it never steals
 * focus or touch. After 1.6 s of inactivity, destroys its layer surface and
 * wl_surface so wlroots immediately resumes zero-copy Direct Scanout.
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

#define OSD_SOCK "/run/rgslide/osd.sock"
#define OSD_W 380
#define OSD_H 64
#define OSD_HIDE_MS 1600

/* ---- Minimal inline zwlr_layer_shell_v1 / zwlr_layer_surface_v1 client bindings ---- */
struct zwlr_layer_shell_v1;
struct zwlr_layer_surface_v1;

enum {
	ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY = 3,
	ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP = 1,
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

static unsigned char *g_font_data;
static stbtt_fontinfo g_font;
static int g_has_font;

static char g_kind[16] = "vol";
static char g_text[64] = "";
static int g_pct = -1;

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

static inline uint32_t premul(uint8_t a, uint8_t r, uint8_t g, uint8_t b)
{
	r = (uint8_t)((r * a + 127) / 255);
	g = (uint8_t)((g * a + 127) / 255);
	b = (uint8_t)((b * a + 127) / 255);
	return ((uint32_t)a << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
}

static inline void blend_px(int x, int y, uint8_t a, uint8_t r, uint8_t g, uint8_t b)
{
	if (x < 0 || y < 0 || x >= OSD_W || y >= OSD_H || !a) return;
	uint32_t dst = g_pixels[y * OSD_W + x];
	uint8_t da = (dst >> 24) & 0xff, dr = (dst >> 16) & 0xff, dg = (dst >> 8) & 0xff, db = dst & 0xff;
	uint8_t inv = 255 - a;
	uint8_t oa = (uint8_t)(a + (da * inv + 127) / 255);
	uint8_t or_ = (uint8_t)((r * a + dr * inv + 127) / 255);
	uint8_t og = (uint8_t)((g * a + dg * inv + 127) / 255);
	uint8_t ob = (uint8_t)((b * a + db * inv + 127) / 255);
	g_pixels[y * OSD_W + x] = ((uint32_t)oa << 24) | ((uint32_t)or_ << 16) | ((uint32_t)og << 8) | ob;
}

static void fill_rrect(int rx, int ry, int rw, int rh, int rad, uint8_t a, uint8_t r, uint8_t g, uint8_t b)
{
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

static void draw_text(int x, int baseline_y, float px, const char *s, uint8_t r, uint8_t g, uint8_t b)
{
	if (!g_has_font || !s) return;
	float scale = stbtt_ScaleForPixelHeight(&g_font, px);
	float cur_x = (float)x;
	for (; *s; s++) {
		int ch = (unsigned char)*s;
		int adv, lsb, x0, y0, x1, y1;
		stbtt_GetCodepointHMetrics(&g_font, ch, &adv, &lsb);
		stbtt_GetCodepointBitmapBox(&g_font, ch, scale, scale, &x0, &y0, &x1, &y1);
		int gw = x1 - x0, gh = y1 - y0;
		if (gw > 0 && gh > 0) {
			unsigned char *bmp = malloc((size_t)(gw * gh));
			if (bmp) {
				stbtt_MakeCodepointBitmap(&g_font, bmp, gw, gh, gw, scale, scale, ch);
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

static void draw_osd(void)
{
	if (!g_pixels) return;
	memset(g_pixels, 0, g_buf_size);

	/* Outer border + translucent dark pill */
	fill_rrect(0, 0, OSD_W, OSD_H, 18, 220, 48, 72, 118);
	fill_rrect(2, 2, OSD_W - 4, OSD_H - 4, 16, 232, 16, 22, 34);

	if (g_pct >= 0) {
		int pct = g_pct < 0 ? 0 : (g_pct > 100 ? 100 : g_pct);
		int is_bri = (strcmp(g_kind, "bri") == 0);
		int is_mute = (!is_bri && pct == 0);
		const char *tag = is_bri ? "BRI" : (is_mute ? "MUTE" : "VOL");

		draw_text(20, 40, 21.0f, tag,
			  is_mute ? 245 : (is_bri ? 255 : 170),
			  is_mute ? 110 : (is_bri ? 210 : 215),
			  is_mute ? 110 : (is_bri ? 90 : 255));

		int bx = 86, by = 24, bw = 216, bh = 16;
		fill_rrect(bx, by, bw, bh, 8, 255, 42, 54, 78);
		int fw = (bw * pct) / 100;
		if (fw > 0) {
			if (fw < 14) fw = 14;
			if (fw > bw) fw = bw;
			if (is_bri)
				fill_rrect(bx, by, fw, bh, 8, 255, 250, 195, 70);
			else
				fill_rrect(bx, by, fw, bh, 8, 255, 65, 165, 255);
		}

		char pbuf[16];
		snprintf(pbuf, sizeof pbuf, "%3d%%", pct);
		draw_text(312, 40, 21.0f, pbuf, 238, 242, 248);
	} else {
		draw_text(24, 41, 22.0f, g_text, 238, 242, 248);
	}
	(void)premul;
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
		zwlr_layer_surface_v1_set_anchor(g_lsurf, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP);
		zwlr_layer_surface_v1_set_exclusive_zone(g_lsurf, 0);
		zwlr_layer_surface_v1_set_margin(g_lsurf, 22, 0, 0, 0);
		zwlr_layer_surface_v1_set_keyboard_interactivity(g_lsurf, 0);
		zwlr_layer_surface_v1_add_listener(g_lsurf, &g_lsurf_listener, NULL);
		wl_surface_commit(g_surf);
		g_visible = 1;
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

int main(int argc, char **argv)
{
	if (argc >= 3 && !strcmp(argv[1], "--send"))
		return send_msg(argv[2]);

	signal(SIGINT, on_sig);
	signal(SIGTERM, on_sig);
	signal(SIGPIPE, SIG_IGN);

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

	while (!g_stop) {
		while (wl_display_prepare_read(g_dpy) != 0)
			wl_display_dispatch_pending(g_dpy);
		if (wl_display_flush(g_dpy) < 0 && errno != EAGAIN) {
			wl_display_cancel_read(g_dpy);
			break;
		}

		int timeout = -1;
		if (g_visible) {
			uint64_t t = now_ms();
			timeout = (t >= hide_at) ? 0 : (int)(hide_at - t);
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
			char buf[128];
			ssize_t n;
			int updated = 0;
			while ((n = recv(sfd, buf, sizeof buf - 1, MSG_DONTWAIT)) > 0) {
				buf[n] = '\0';
				while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) buf[--n] = '\0';
				if (!strncmp(buf, "vol ", 4)) {
					strcpy(g_kind, "vol");
					g_pct = atoi(buf + 4);
					updated = 1;
				} else if (!strncmp(buf, "bri ", 4)) {
					strcpy(g_kind, "bri");
					g_pct = atoi(buf + 4);
					updated = 1;
				} else if (!strncmp(buf, "msg ", 4)) {
					strcpy(g_kind, "msg");
					g_pct = -1;
					snprintf(g_text, sizeof g_text, "%.63s", buf + 4);
					updated = 1;
				}
			}
			if (updated) {
				hide_at = now_ms() + OSD_HIDE_MS;
				show_osd();
			}
		}

		if (g_visible && now_ms() >= hide_at)
			hide_osd();
	}

	hide_osd();
	if (g_buf) wl_buffer_destroy(g_buf);
	if (g_pixels) munmap(g_pixels, g_buf_size);
	unlink(OSD_SOCK);
	close(sfd);
	wl_display_disconnect(g_dpy);
	free(g_font_data);
	return 0;
}
