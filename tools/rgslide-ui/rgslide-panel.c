/* rgslide-panel: SteamOS-style translucent Quick Access Panel for RG Slide.
 *
 * Pure C + libwayland-client (zwlr_layer_shell_v1) + wl_shm + stb_truetype.
 * Zero SDL/GTK/EGL overhead: renders a right-side frosted dark-glass drawer
 * over a subtle translucent scrim so the paused game or ES-DE stays visible
 * on the left. Destroys its layer surface cleanly on exit so wlroots
 * immediately resumes zero-copy hardware Direct Scanout.
 *
 * Input:
 *   - Gamepads via Linux evdev with exclusive EVIOCGRAB (blocks input from
 *     reaching the background game/ES-DE while leaving gpio-keys ungrabbed).
 *   - Touchscreen via Wayland wl_touch (tap scrim to close, tap/drag items &
 *     sliders, tap modal buttons & on-screen keyboard).
 *   - Keyboard via Wayland wl_keyboard (arrows, Enter, Esc, Backspace).
 *
 * Usage:
 *   rgslide-panel <file.menu>
 *   rgslide-panel --view <title> <cmd> [refresh_sec]
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#include "lang.h"
#include "theme.h"

#define PANEL_OPEN_MARKER "/run/rgslide/panel.open"
#define PANEL_LOCK_PATH   "/run/rgslide/panel.lock"

/* Screen & layout geometry (RG Slide native 1280x960 @ 4.7" ~340 PPI) */
#define SCR_W 1280
#define SCR_H 960
#define DRAWER_W 680
#define DRAWER_X (SCR_W - DRAWER_W)
#define MODAL_W 1040
#define MODAL_H 820
#define MODAL_X ((SCR_W - MODAL_W) / 2)
#define MODAL_Y ((SCR_H - MODAL_H) / 2)

#define MAX_ITEMS 48
#define MAX_OPTS 24
#define MAX_CATS 8
#define MAX_PADS 8
#define MAX_JOBS 24
#define GLYPH_CACHE_SZ 512

/* ---- Minimal inline zwlr_layer_shell_v1 / zwlr_layer_surface_v1 bindings ---- */
struct zwlr_layer_shell_v1;
struct zwlr_layer_surface_v1;

enum {
	ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY = 3,
	ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP = 1,
	ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM = 2,
	ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT = 4,
	ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT = 8,
	ZWLR_LAYER_SURFACE_V1_KB_EXCLUSIVE = 1,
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

/* ---- Helpers ---- */
static volatile sig_atomic_t g_quit = 0;
static void on_sig(int sig) { (void)sig; g_quit = 1; }

static uint64_t now_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL;
}

static char *xstrdup(const char *s)
{
	char *p = strdup(s ? s : "");
	if (!p) exit(2);
	return p;
}

static void shell_quote(const char *s, char *out, size_t cap)
{
	size_t n = 0;
	if (n + 1 < cap) out[n++] = '\'';
	for (; *s && n + 5 < cap; s++) {
		if (*s == '\'') {
			memcpy(out + n, "'\\''", 4);
			n += 4;
		} else {
			out[n++] = *s;
		}
	}
	if (n + 1 < cap) out[n++] = '\'';
	out[n] = '\0';
}

static char *subst(const char *tpl, const char *s1, const char *s2, int d)
{
	char q1[512], q2[512], nb[32], *out = malloc(2048);
	if (!out) exit(2);
	shell_quote(s1 ? s1 : "", q1, sizeof q1);
	shell_quote(s2 ? s2 : "", q2, sizeof q2);
	snprintf(nb, sizeof nb, "%d", d);
	size_t n = 0;
	for (const char *p = tpl; *p && n < 1900; p++) {
		if (*p == '%' && p[1]) {
			const char *r = NULL;
			if (p[1] == 's') r = q1;
			else if (p[1] == 'p') r = q2;
			else if (p[1] == 'd') r = nb;
			if (r) {
				size_t l = strlen(r);
				if (n + l < 1900) { memcpy(out + n, r, l); n += l; }
				p++;
				continue;
			}
		}
		out[n++] = *p;
	}
	out[n] = '\0';
	return out;
}

/* ---- Non-blocking background jobs ---- */
typedef struct {
	pid_t pid;
	int fd;
	char *buf;
	size_t len, cap;
	int active, status;
	int tag; /* -1 = general, >=0 = item index for async refresh */
} Job;

static void job_kill(Job *j)
{
	if (!j->active) return;
	kill(-j->pid, SIGTERM);
	close(j->fd);
	waitpid(j->pid, NULL, WNOHANG);
	j->active = 0;
	j->fd = -1;
	j->pid = 0;
}

static void job_start(Job *j, const char *cmd, int tag)
{
	job_kill(j);
	int p[2];
	if (pipe(p) < 0) return;
	pid_t pid = fork();
	if (pid == 0) {
		setpgid(0, 0);
		close(p[0]);
		dup2(p[1], 1);
		dup2(p[1], 2);
		close(p[1]);
		int devnull = open("/dev/null", O_RDONLY);
		if (devnull >= 0) { dup2(devnull, 0); close(devnull); }
		execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
		_exit(127);
	}
	close(p[1]);
	if (pid < 0) { close(p[0]); return; }
	fcntl(p[0], F_SETFL, O_NONBLOCK | O_CLOEXEC);
	j->pid = pid;
	j->fd = p[0];
	j->len = 0;
	j->tag = tag;
	if (!j->buf) { j->cap = 4096; j->buf = malloc(j->cap); if (!j->buf) exit(2); }
	j->buf[0] = '\0';
	j->active = 1;
	j->status = 0;
}

static int job_poll(Job *j, int *got_data)
{
	if (got_data) *got_data = 0;
	if (!j->active) return 0;
	char tmp[2048];
	ssize_t r;
	while ((r = read(j->fd, tmp, sizeof tmp)) > 0) {
		if (got_data) *got_data = 1;
		if (j->len + (size_t)r + 1 > j->cap) {
			j->cap = (j->len + (size_t)r + 1) * 2;
			if (j->cap > (1 << 20)) j->cap = 1 << 20;
			j->buf = realloc(j->buf, j->cap);
			if (!j->buf) exit(2);
		}
		if (j->len + (size_t)r < j->cap) {
			memcpy(j->buf + j->len, tmp, (size_t)r);
			j->len += (size_t)r;
			j->buf[j->len] = '\0';
		}
	}
	if (r == 0 || (r < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
		close(j->fd);
		j->fd = -1;
		waitpid(j->pid, &j->status, 0);
		j->active = 0;
		j->pid = 0;
		return 1;
	}
	return 0;
}

/* ---- Menu model ---- */
enum { T_SLIDER, T_CHOICE, T_LIST, T_RUN, T_CONFIRM };
enum { M_MENU, M_VIEW, M_PICK, M_OSK, M_CONFIRM };
enum { A_UP = 1, A_DOWN = 2, A_LEFT = 4, A_RIGHT = 8, A_A = 16, A_B = 32, A_X = 64, A_Y = 128, A_L = 256, A_R = 512 };

typedef struct {
	int type;
	int cat; /* -1 = pinned top quick control, 0..ncats-1 = category tab */
	char *label, *get, *set, *act;
	int minv, maxv, step, val, cur, nopt, dirty, loaded;
	char *opt[MAX_OPTS];
} Item;

typedef struct { char *val, *label, *prompt; } Pick;

static char *mtitle, *statcmd, *stat_text;
static char *cats[MAX_CATS];
static int ncats, cur_cat;
static Item items[MAX_ITEMS];
static int nitems, sel, mscroll;
static int mode = M_MENU, viewonly = 0;
static Job jmain, jstat, jset;
static Job jinit[MAX_JOBS];
static int n_jinit = 0;
static uint64_t stat_next = 0;
static char msg_bar[160];
static uint64_t msg_until = 0;

/* View state */
static char *vtitle, *vcmd, *vtext;
static int vscroll, vrefresh, vwas_running;
static uint64_t vnext;

/* Picker state */
static Pick *picks;
static int npicks, psel, pscroll, pl_loading;
static char *pick_title, *pick_listcmd, *pick_actcmd, *pick_val;

/* OSK state */
static char *osk_prompt, osk_buf[128];
static int osk_r, osk_c, osk_layer;
static const char *LAYER[3][4] = {
	{ "1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm._@" },
	{ "1234567890", "QWERTYUIOP", "ASDFGHJKL_", "ZXCVBNM,/:" },
	{ "!@#$%^&*()", "~`-+=[]{}|", ";:'\"<>?\\/#", ".,_-+*=!@$" }
};
static const char *OSKACT[4] = { "ESPACIO", "BORRAR", "CAPA", "ACEPTAR" };

static int g_dirty = 1;
static int g_pending_screenshot = 0;
static const RgTheme *g_th = &RG_THEMES[0];

static void setmsg(const char *s)
{
	snprintf(msg_bar, sizeof msg_bar, "%s", s ? s : "");
	msg_until = now_ms() + 3500;
	g_dirty = 1;
}

static void load_menu(const char *path)
{
	FILE *fp = fopen(path, "r");
	if (!fp) { fprintf(stderr, "rgslide-panel: cannot open %s\n", path); exit(1); }
	char line[1024];
	int active_cat = -1;
	while (fgets(line, sizeof line, fp)) {
		line[strcspn(line, "\r\n")] = '\0';
		char *p = line;
		while (*p == ' ' || *p == '\t') p++;
		if (!*p || *p == '#') continue;
		if (!strncmp(p, "title ", 6)) { mtitle = xstrdup(tr(p + 6)); continue; }
		if (!strncmp(p, "status ", 7)) { statcmd = xstrdup(p + 7); continue; }
		if (!strncmp(p, "section|", 8)) {
			if (ncats < MAX_CATS) {
				cats[ncats] = xstrdup(tr(p + 8));
				active_cat = ncats++;
			}
			continue;
		}
		char *f[8] = {0};
		int nf = 0;
		for (char *q = p; nf < 8; ) {
			f[nf++] = q;
			char *bar = strchr(q, '|');
			if (!bar) break;
			*bar = '\0';
			q = bar + 1;
		}
		if (nf < 3 || nitems >= MAX_ITEMS) continue;
		Item *it = &items[nitems++];
		memset(it, 0, sizeof *it);
		it->cat = active_cat;
		it->label = xstrdup(tr(f[1]));
		if (!strcmp(f[0], "slider") && nf >= 7) {
			it->type = T_SLIDER;
			it->minv = atoi(f[2]);
			it->maxv = atoi(f[3]);
			it->step = atoi(f[4]);
			if (it->step <= 0) it->step = 5;
			it->get = xstrdup(f[5]);
			it->set = xstrdup(f[6]);
			it->val = it->minv;
		} else if (!strcmp(f[0], "choice") && nf >= 5) {
			it->type = T_CHOICE;
			it->get = xstrdup(f[2]);
			it->set = xstrdup(f[3]);
			char *s = xstrdup(f[4]);
			for (char *q = s; it->nopt < MAX_OPTS; ) {
				char *c = strchr(q, ',');
				if (c) *c = '\0';
				it->opt[it->nopt++] = xstrdup(q);
				if (!c) break;
				q = c + 1;
			}
			free(s);
		} else if (!strcmp(f[0], "list") && nf >= 4) {
			it->type = T_LIST;
			it->get = xstrdup(f[2]);
			it->act = xstrdup(f[3]);
		} else if (!strcmp(f[0], "run")) {
			it->type = T_RUN;
			it->act = xstrdup(f[2]);
		} else if (!strcmp(f[0], "confirm")) {
			it->type = T_CONFIRM;
			it->act = xstrdup(f[2]);
		} else {
			nitems--;
		}
	}
	fclose(fp);
	if (!mtitle) mtitle = xstrdup(tr("Ajustes de la Slide"));
}

static void apply_item_get_output(Item *it, const char *out)
{
	char buf[256];
	snprintf(buf, sizeof buf, "%s", out ? out : "");
	buf[strcspn(buf, "\r\n")] = '\0';
	it->loaded = 1;
	if (it->type == T_SLIDER) {
		int v = atoi(buf);
		if (v < it->minv) v = it->minv;
		if (v > it->maxv) v = it->maxv;
		it->val = v;
	} else if (it->type == T_CHOICE) {
		for (int i = 0; i < it->nopt; i++) {
			if (!strcmp(it->opt[i], buf)) { it->cur = i; break; }
		}
	}
	g_dirty = 1;
}

static void start_async_item_loads(void)
{
	n_jinit = 0;
	for (int i = 0; i < nitems && n_jinit < MAX_JOBS; i++) {
		if ((items[i].type == T_SLIDER || items[i].type == T_CHOICE) && items[i].get) {
			job_start(&jinit[n_jinit++], items[i].get, i);
		}
	}
}

static void view_open(const char *t, const char *cmd, int ref, int next_mode)
{
	free(vtitle); free(vcmd); free(vtext);
	vtitle = xstrdup(t);
	vcmd = xstrdup(cmd);
	vtext = xstrdup("");
	vscroll = 0;
	vrefresh = ref;
	vwas_running = 1;
	mode = next_mode;
	job_start(&jmain, cmd, -1);
	g_dirty = 1;
}

static void pick_clear(void)
{
	for (int i = 0; i < npicks; i++) {
		free(picks[i].val); free(picks[i].label); free(picks[i].prompt);
	}
	free(picks);
	picks = NULL;
	npicks = psel = pscroll = 0;
}

static void pick_open(const char *t, const char *lcmd, const char *acmd)
{
	pick_clear();
	free(pick_title); free(pick_listcmd); free(pick_actcmd);
	pick_title = xstrdup(t);
	pick_listcmd = xstrdup(lcmd);
	pick_actcmd = xstrdup(acmd);
	pl_loading = 1;
	mode = M_PICK;
	job_start(&jmain, lcmd, -1);
	g_dirty = 1;
}

static void pick_parse(const char *s)
{
	pick_clear();
	const char *p = s;
	while (*p) {
		const char *e = strchr(p, '\n');
		size_t l = e ? (size_t)(e - p) : strlen(p);
		if (l > 0) {
			char *ln = strndup(p, l);
			char *t1 = strchr(ln, '\t');
			char *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
			if (t1) {
				*t1 = '\0';
				if (t2) *t2 = '\0';
				picks = realloc(picks, (size_t)(npicks + 1) * sizeof *picks);
				if (!picks) exit(2);
				picks[npicks].val = xstrdup(ln);
				picks[npicks].label = xstrdup(t1 + 1);
				picks[npicks].prompt = xstrdup(t2 ? t2 + 1 : "");
				npicks++;
			}
			free(ln);
		}
		if (!e) break;
		p = e + 1;
	}
	g_dirty = 1;
}

/* ---- Wayland + Double-Buffered SHM + Glyph Cache ---- */
static struct wl_display *g_dpy;
static struct wl_compositor *g_comp;
static struct wl_shm *g_shm;
static struct wl_seat *g_seat;
static struct wl_touch *g_touch;
static struct wl_keyboard *g_kbd;
static struct zwlr_layer_shell_v1 *g_layer_shell;

static struct wl_surface *g_surf;
static struct zwlr_layer_surface_v1 *g_lsurf;
static int g_configured = 0;
static int g_sw = SCR_W, g_sh = SCR_H;

typedef struct {
	struct wl_buffer *buf;
	uint32_t *px;
	size_t size;
	int busy;
} ShmBuf;

static ShmBuf g_bufs[2];
static uint32_t *g_fb = NULL; /* active draw target */

static unsigned char *g_font_reg_data, *g_font_bold_data;
static stbtt_fontinfo g_font_reg, g_font_bold;
static int g_has_reg, g_has_bold;

typedef struct {
	int used;
	int cp;
	int sz_key; /* px * 2 + bold */
	int w, h, x0, y0;
	float adv;
	unsigned char *bmp;
} GlyphEnt;

static GlyphEnt g_gcache[GLYPH_CACHE_SZ];

static void load_one_font(const char **cands, unsigned char **data_out, stbtt_fontinfo *fi, int *ok)
{
	for (int i = 0; cands[i]; i++) {
		FILE *f = fopen(cands[i], "rb");
		if (!f) continue;
		fseek(f, 0, SEEK_END);
		long sz = ftell(f);
		fseek(f, 0, SEEK_SET);
		if (sz <= 0 || sz > (16 << 20)) { fclose(f); continue; }
		unsigned char *buf = malloc((size_t)sz);
		if (!buf) { fclose(f); return; }
		if (fread(buf, 1, (size_t)sz, f) == (size_t)sz && stbtt_InitFont(fi, buf, 0)) {
			*data_out = buf;
			*ok = 1;
			fclose(f);
			return;
		}
		free(buf);
		fclose(f);
	}
}

static void load_fonts(void)
{
	static const char *bold_cands[] = {
		"/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
		"/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
		"/usr/share/fonts/noto/NotoSans-Bold.ttf",
		"/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf",
		"/usr/share/fonts/TTF/DejaVuSansMono-Bold.ttf",
		"/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf",
		NULL
	};
	static const char *reg_cands[] = {
		"/usr/share/fonts/TTF/DejaVuSans.ttf",
		"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
		"/usr/share/fonts/noto/NotoSans-Regular.ttf",
		"/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
		"/usr/share/fonts/TTF/DejaVuSansMono.ttf",
		"/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
		NULL
	};
	load_one_font(bold_cands, &g_font_bold_data, &g_font_bold, &g_has_bold);
	load_one_font(reg_cands, &g_font_reg_data, &g_font_reg, &g_has_reg);
	if (!g_has_reg && g_has_bold) { g_font_reg = g_font_bold; g_has_reg = 1; }
	if (!g_has_bold && g_has_reg) { g_font_bold = g_font_reg; g_has_bold = 1; }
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

static GlyphEnt *get_glyph(int cp, int px, int bold)
{
	stbtt_fontinfo *fi = bold ? &g_font_bold : &g_font_reg;
	if (!(bold ? g_has_bold : g_has_reg)) return NULL;
	int key = (px << 1) | (bold ? 1 : 0);
	unsigned h = ((unsigned)cp * 2654435761u ^ (unsigned)key * 40503u) & (GLYPH_CACHE_SZ - 1);
	for (int probe = 0; probe < 8; probe++) {
		GlyphEnt *e = &g_gcache[(h + probe) & (GLYPH_CACHE_SZ - 1)];
		if (e->used && e->cp == cp && e->sz_key == key) return e;
		if (!e->used) {
			float scale = stbtt_ScaleForPixelHeight(fi, (float)px);
			int adv, lsb, x0, y0, x1, y1;
			stbtt_GetCodepointHMetrics(fi, cp, &adv, &lsb);
			stbtt_GetCodepointBitmapBox(fi, cp, scale, scale, &x0, &y0, &x1, &y1);
			e->used = 1;
			e->cp = cp;
			e->sz_key = key;
			e->adv = adv * scale;
			e->x0 = x0;
			e->y0 = y0;
			e->w = x1 - x0;
			e->h = y1 - y0;
			if (e->w > 0 && e->h > 0) {
				e->bmp = malloc((size_t)(e->w * e->h));
				if (e->bmp)
					stbtt_MakeCodepointBitmap(fi, e->bmp, e->w, e->h, e->w, scale, scale, cp);
			} else {
				e->bmp = NULL;
			}
			return e;
		}
	}
	/* Evict primary slot */
	GlyphEnt *e = &g_gcache[h];
	free(e->bmp);
	float scale = stbtt_ScaleForPixelHeight(fi, (float)px);
	int adv, lsb, x0, y0, x1, y1;
	stbtt_GetCodepointHMetrics(fi, cp, &adv, &lsb);
	stbtt_GetCodepointBitmapBox(fi, cp, scale, scale, &x0, &y0, &x1, &y1);
	e->used = 1; e->cp = cp; e->sz_key = key;
	e->adv = adv * scale; e->x0 = x0; e->y0 = y0; e->w = x1 - x0; e->h = y1 - y0;
	e->bmp = (e->w > 0 && e->h > 0) ? malloc((size_t)(e->w * e->h)) : NULL;
	if (e->bmp) stbtt_MakeCodepointBitmap(fi, e->bmp, e->w, e->h, e->w, scale, scale, cp);
	return e;
}

/* ---- Software ARGB8888 Premultiplied Primitives ---- */
static inline uint32_t premul_px(uint8_t a, uint8_t r, uint8_t g, uint8_t b)
{
	r = (uint8_t)((r * a + 127) / 255);
	g = (uint8_t)((g * a + 127) / 255);
	b = (uint8_t)((b * a + 127) / 255);
	return ((uint32_t)a << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
}

static inline void blend_px(int x, int y, uint8_t a, uint8_t r, uint8_t g, uint8_t b)
{
	if (x < 0 || y < 0 || x >= g_sw || y >= g_sh || !a) return;
	uint32_t *dstp = &g_fb[y * g_sw + x];
	if (a == 255) {
		*dstp = (0xffu << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
		return;
	}
	uint32_t dst = *dstp;
	uint8_t da = (dst >> 24) & 0xff, dr = (dst >> 16) & 0xff, dg = (dst >> 8) & 0xff, db = dst & 0xff;
	uint8_t inv = 255 - a;
	uint8_t oa = (uint8_t)(a + (da * inv + 127) / 255);
	uint8_t or_ = (uint8_t)((r * a + dr * inv + 127) / 255);
	uint8_t og = (uint8_t)((g * a + dg * inv + 127) / 255);
	uint8_t ob = (uint8_t)((b * a + db * inv + 127) / 255);
	*dstp = ((uint32_t)oa << 24) | ((uint32_t)or_ << 16) | ((uint32_t)og << 8) | ob;
}

static void set_rect_flat(int rx, int ry, int rw, int rh, uint8_t a, uint8_t r, uint8_t g, uint8_t b)
{
	if (rx < 0) { rw += rx; rx = 0; }
	if (ry < 0) { rh += ry; ry = 0; }
	if (rx + rw > g_sw) rw = g_sw - rx;
	if (ry + rh > g_sh) rh = g_sh - ry;
	if (rw <= 0 || rh <= 0) return;
	uint32_t px = premul_px(a, r, g, b);
	for (int y = ry; y < ry + rh; y++) {
		uint32_t *row = g_fb + y * g_sw + rx;
		for (int x = 0; x < rw; x++) row[x] = px;
	}
}

static void fill_rect(int rx, int ry, int rw, int rh, uint8_t a, uint8_t r, uint8_t g, uint8_t b)
{
	if (rx < 0) { rw += rx; rx = 0; }
	if (ry < 0) { rh += ry; ry = 0; }
	if (rx + rw > g_sw) rw = g_sw - rx;
	if (ry + rh > g_sh) rh = g_sh - ry;
	if (rw <= 0 || rh <= 0) return;
	for (int y = ry; y < ry + rh; y++)
		for (int x = rx; x < rx + rw; x++)
			blend_px(x, y, a, r, g, b);
}

static void fill_rrect(int rx, int ry, int rw, int rh, int rad, uint8_t a, uint8_t r, uint8_t g, uint8_t b)
{
	if (rw <= 0 || rh <= 0) return;
	if (rad * 2 > rw) rad = rw / 2;
	if (rad * 2 > rh) rad = rh / 2;
	int y0 = ry < 0 ? 0 : ry, y1 = (ry + rh > g_sh) ? g_sh : (ry + rh);
	int x0 = rx < 0 ? 0 : rx, x1 = (rx + rw > g_sw) ? g_sw : (rx + rw);
	int r2 = rad * rad;
	for (int y = y0; y < y1; y++) {
		int dy = 0;
		if (y < ry + rad) dy = (ry + rad) - y;
		else if (y >= ry + rh - rad) dy = y - (ry + rh - rad - 1);
		if (dy == 0) {
			for (int x = x0; x < x1; x++) blend_px(x, y, a, r, g, b);
		} else {
			int dy2 = dy * dy;
			for (int x = x0; x < x1; x++) {
				int dx = 0;
				if (x < rx + rad) dx = (rx + rad) - x;
				else if (x >= rx + rw - rad) dx = x - (rx + rw - rad - 1);
				if (dx * dx + dy2 <= r2) blend_px(x, y, a, r, g, b);
			}
		}
	}
}

static float measure_text(int px, int bold, const char *s)
{
	if (!s) return 0.0f;
	float w = 0.0f;
	while (*s) {
		int cp = utf8_next(&s);
		GlyphEnt *e = get_glyph(cp, px, bold);
		if (e) w += e->adv;
	}
	return w;
}

static void draw_text_clip(int x, int baseline_y, int px, int bold, int max_x, const char *s,
			   uint8_t r, uint8_t g, uint8_t b)
{
	if (!s) return;
	float cx = (float)x;
	while (*s) {
		int cp = utf8_next(&s);
		GlyphEnt *e = get_glyph(cp, px, bold);
		if (!e) continue;
		if (max_x > 0 && cx + e->adv > (float)max_x) break;
		if (e->bmp) {
			int gx = (int)cx + e->x0;
			int gy = baseline_y + e->y0;
			for (int py = 0; py < e->h; py++) {
				int yy = gy + py;
				if (yy < 0 || yy >= g_sh) continue;
				const unsigned char *row = e->bmp + py * e->w;
				for (int px_i = 0; px_i < e->w; px_i++) {
					uint8_t al = row[px_i];
					if (al) blend_px(gx + px_i, yy, al, r, g, b);
				}
			}
		}
		cx += e->adv;
	}
}

/* ---- Layout constants & helpers (sized for 4.7" 1280x960 readability) ---- */
#define HEADER_H 78
#define STATUS_H 132
#define FOOTER_H 54
#define PIN_ROW_H 72
#define TAB_BAR_H 56
#define CAT_ROW_H 78
#define FLAT_ROW_H 82

typedef struct {
	int pin_y, pin_rh, npin;
	int tab_y, tab_h;
	int list_y, list_h, row_h, vis_rows;
	int pin_idx[MAX_ITEMS];
	int cat_idx[MAX_ITEMS];
	int ncat_items;
} MenuLayout;

static void compute_menu_layout(MenuLayout *ml)
{
	memset(ml, 0, sizeof *ml);
	if (ncats > 0) {
		for (int i = 0; i < nitems; i++) {
			if (items[i].cat < 0) ml->pin_idx[ml->npin++] = i;
			else if (items[i].cat == cur_cat) ml->cat_idx[ml->ncat_items++] = i;
		}
		ml->pin_y = HEADER_H + STATUS_H + 2;
		ml->pin_rh = PIN_ROW_H;
		ml->tab_y = ml->pin_y + ml->npin * ml->pin_rh + (ml->npin ? 8 : 4);
		ml->tab_h = TAB_BAR_H;
		ml->list_y = ml->tab_y + ml->tab_h + 10;
		ml->list_h = g_sh - ml->list_y - FOOTER_H;
		ml->row_h = CAT_ROW_H;
		ml->vis_rows = ml->list_h / ml->row_h;
		if (ml->vis_rows < 1) ml->vis_rows = 1;
	} else {
		for (int i = 0; i < nitems; i++) ml->cat_idx[ml->ncat_items++] = i;
		ml->list_y = HEADER_H + STATUS_H + 4;
		ml->list_h = g_sh - ml->list_y - FOOTER_H;
		ml->row_h = FLAT_ROW_H;
		ml->vis_rows = ml->list_h / ml->row_h;
		if (ml->vis_rows < 1) ml->vis_rows = 1;
	}
}

static int build_nav_list(int *out)
{
	int n = 0;
	if (ncats > 0) {
		for (int i = 0; i < nitems; i++) if (items[i].cat < 0) out[n++] = i;
		for (int i = 0; i < nitems; i++) if (items[i].cat == cur_cat) out[n++] = i;
	} else {
		for (int i = 0; i < nitems; i++) out[n++] = i;
	}
	return n;
}

static void draw_item_row(int idx, int rx, int ry, int rw, int rh, int is_sel)
{
	Item *it = &items[idx];
	if (is_sel) {
		fill_rrect(rx, ry, rw, rh, 14, 245,
			   g_th->sel_bg.r, g_th->sel_bg.g, g_th->sel_bg.b);
		fill_rrect(rx, ry + 9, 6, rh - 18, 3, 255,
			   g_th->accent.r, g_th->accent.g, g_th->accent.b);
	} else {
		fill_rrect(rx, ry, rw, rh, 14, 175,
			   g_th->card_bg.r, g_th->card_bg.g, g_th->card_bg.b);
	}

	uint8_t tr_c = is_sel ? 255 : g_th->text_hi.r;
	uint8_t tg_c = is_sel ? 255 : g_th->text_hi.g;
	uint8_t tb_c = is_sel ? 255 : g_th->text_hi.b;
	int text_y = ry + rh / 2 + 8;

	if (it->type == T_SLIDER) {
		draw_text_clip(rx + 22, text_y, 24, is_sel ? 1 : 0, rx + 216, it->label, tr_c, tg_c, tb_c);
		int bx = rx + 226, bh = 20, by = ry + (rh - bh) / 2, bw = 294;
		fill_rrect(bx, by, bw, bh, 10, 245,
			   g_th->track_bg.r, g_th->track_bg.g, g_th->track_bg.b);
		if (it->loaded) {
			int span = it->maxv - it->minv;
			int fw = span > 0 ? (bw * (it->val - it->minv)) / span : 0;
			if (fw > 0 && fw < 18) fw = 18;
			if (fw > bw) fw = bw;
			if (fw > 0) {
				RgColor fc = is_sel ? g_th->accent : g_th->accent_soft;
				fill_rrect(bx, by, fw, bh, 10, 255, fc.r, fc.g, fc.b);
			}
			char pb[16];
			snprintf(pb, sizeof pb, "%3d%%", it->val);
			draw_text_clip(bx + bw + 18, text_y, 23, 1, rx + rw - 10, pb, tr_c, tg_c, tb_c);
		} else {
			draw_text_clip(bx + bw + 20, text_y, 23, 0, rx + rw - 10, "...",
				       g_th->text_dim.r, g_th->text_dim.g, g_th->text_dim.b);
		}
	} else if (it->type == T_CHOICE) {
		draw_text_clip(rx + 22, text_y, 24, is_sel ? 1 : 0, rx + 368, it->label, tr_c, tg_c, tb_c);
		char vb[96];
		if (it->loaded && it->nopt > 0)
			snprintf(vb, sizeof vb, "< %s >", tr(it->opt[it->cur]));
		else
			snprintf(vb, sizeof vb, "...");
		float vw = measure_text(23, 1, vb);
		int vx = rx + rw - 20 - (int)vw;
		if (vx < rx + 372) vx = rx + 372;
		RgColor vc = is_sel ? g_th->text_hi : g_th->accent;
		draw_text_clip(vx, text_y, 23, 1, rx + rw - 14, vb, vc.r, vc.g, vc.b);
	} else {
		int is_danger = (it->type == T_CONFIRM);
		uint8_t dr = is_danger && !is_sel ? g_th->danger.r : tr_c;
		uint8_t dg = is_danger && !is_sel ? g_th->danger.g : tg_c;
		uint8_t db = is_danger && !is_sel ? g_th->danger.b : tb_c;
		draw_text_clip(rx + 22, text_y, 24, is_sel ? 1 : 0, rx + rw - 44, it->label, dr, dg, db);
		draw_text_clip(rx + rw - 34, text_y + 1, 25, 1, rx + rw - 12, ">",
			       is_sel ? 255 : g_th->text_dim.r,
			       is_sel ? 255 : g_th->text_dim.g,
			       is_sel ? 255 : g_th->text_dim.b);
	}
}

/* ---- Drawing Views ---- */
static void draw_status_card(void)
{
	int cx = DRAWER_X + 20, cy = HEADER_H + 8, cw = DRAWER_W - 40, ch = STATUS_H - 16;
	fill_rrect(cx, cy, cw, ch, 14, 215, g_th->card_bg.r, g_th->card_bg.g, g_th->card_bg.b);
	fill_rect(cx + 14, cy, cw - 28, 2, 110, g_th->border.r, g_th->border.g, g_th->border.b);
	const char *s = (stat_text && *stat_text)
		? stat_text
		: ((jstat.active && jstat.len > 0) ? jstat.buf : tr("Leyendo estado..."));
	int y = cy + 26;
	int line_no = 0;
	for (const char *p = s; *p && line_no < 4; ) {
		const char *e = strchr(p, '\n');
		size_t l = e ? (size_t)(e - p) : strlen(p);
		if (l > 0) {
			char ln[128];
			if (l >= sizeof ln) l = sizeof ln - 1;
			memcpy(ln, p, l);
			ln[l] = '\0';
			draw_text_clip(cx + 16, y, 19, 0, cx + cw - 14, ln,
				       g_th->text_dim.r, g_th->text_dim.g, g_th->text_dim.b);
			y += 26;
			line_no++;
		}
		if (!e) break;
		p = e + 1;
	}
}

static void draw_tabs(const MenuLayout *ml)
{
	if (ncats <= 0) return;
	int rx = DRAWER_X + 18, ry = ml->tab_y, rw = DRAWER_W - 38, rh = ml->tab_h;
	fill_rrect(rx, ry, rw, rh, 14, 225, g_th->track_bg.r, g_th->track_bg.g, g_th->track_bg.b);
	fill_rect(rx + 14, ry + rh - 1, rw - 28, 1, 75, g_th->border.r, g_th->border.g, g_th->border.b);

	/* L / R bumper hint badges */
	int badge_w = 36;
	fill_rrect(rx + 6, ry + 12, badge_w - 6, rh - 24, 8, 190,
		   g_th->pill_bg.r, g_th->pill_bg.g, g_th->pill_bg.b);
	fill_rrect(rx + rw - badge_w, ry + 12, badge_w - 6, rh - 24, 8, 190,
		   g_th->pill_bg.r, g_th->pill_bg.g, g_th->pill_bg.b);
	draw_text_clip(rx + 14, ry + 35, 17, 1, rx + badge_w, "L",
		       g_th->text_dim.r, g_th->text_dim.g, g_th->text_dim.b);
	draw_text_clip(rx + rw - badge_w + 8, ry + 35, 17, 1, rx + rw - 4, "R",
		       g_th->text_dim.r, g_th->text_dim.g, g_th->text_dim.b);

	int tx0 = rx + badge_w + 4;
	int tw_total = rw - (badge_w + 4) * 2;
	int tw = tw_total / ncats;
	for (int c = 0; c < ncats; c++) {
		int cx = tx0 + c * tw;
		int cw = (c == ncats - 1) ? (tx0 + tw_total - cx) : tw;
		int active = (c == cur_cat);
		if (active) {
			fill_rrect(cx + 3, ry + 5, cw - 6, rh - 10, 11, 245,
				   g_th->sel_bg.r, g_th->sel_bg.g, g_th->sel_bg.b);
			fill_rrect(cx + 16, ry + rh - 9, cw - 32, 4, 2, 255,
				   g_th->accent.r, g_th->accent.g, g_th->accent.b);
		}
		float lw = measure_text(21, active ? 1 : 0, cats[c]);
		int lx = cx + (cw - (int)lw) / 2;
		if (lx < cx + 6) lx = cx + 6;
		draw_text_clip(lx, ry + 35, 21, active ? 1 : 0, cx + cw - 6, cats[c],
			       active ? 255 : g_th->text_dim.r,
			       active ? 255 : g_th->text_dim.g,
			       active ? 255 : g_th->text_dim.b);
	}
}

static void draw_menu(void)
{
	MenuLayout ml;
	compute_menu_layout(&ml);

	/* Subtle scrim over the left side so the game stays clearly visible */
	set_rect_flat(0, 0, DRAWER_X, g_sh, 84, 5, 8, 14);
	/* Frosted dark-glass SteamOS-style right drawer */
	set_rect_flat(DRAWER_X, 0, DRAWER_W, g_sh, 238,
		      g_th->drawer_bg.r, g_th->drawer_bg.g, g_th->drawer_bg.b);
	/* Crisp left glowing border */
	set_rect_flat(DRAWER_X, 0, 3, g_sh, 230,
		      g_th->border.r, g_th->border.g, g_th->border.b);

	/* Header bar */
	fill_rect(DRAWER_X + 3, 0, DRAWER_W - 3, HEADER_H, 175,
		  g_th->header_bg.r, g_th->header_bg.g, g_th->header_bg.b);
	fill_rect(DRAWER_X + 20, HEADER_H - 1, DRAWER_W - 40, 1, 95,
		  g_th->border.r, g_th->border.g, g_th->border.b);
	draw_text_clip(DRAWER_X + 26, 51, 31, 1, DRAWER_X + DRAWER_W - 122, mtitle,
		       g_th->text_hi.r, g_th->text_hi.g, g_th->text_hi.b);

	/* Close pill (top-right, touch-friendly) */
	fill_rrect(DRAWER_X + DRAWER_W - 104, 18, 82, 42, 12, 205,
		   g_th->pill_bg.r, g_th->pill_bg.g, g_th->pill_bg.b);
	const char *cl = "B";
	float clw = measure_text(22, 1, cl);
	draw_text_clip(DRAWER_X + DRAWER_W - 104 + (82 - (int)clw) / 2, 47, 22, 1,
		       DRAWER_X + DRAWER_W - 22, cl, g_th->text_hi.r, g_th->text_hi.g, g_th->text_hi.b);

	draw_status_card();

	int rx = DRAWER_X + 18, rw = DRAWER_W - 38;

	/* Pinned top quick sliders (Brightness, Volume) */
	for (int i = 0; i < ml.npin; i++) {
		int idx = ml.pin_idx[i];
		int ry = ml.pin_y + i * ml.pin_rh + 4;
		draw_item_row(idx, rx, ry, rw, ml.pin_rh - 8, idx == sel);
	}

	/* Category tabs (when menu has sections) */
	draw_tabs(&ml);

	/* Keep active category item scrolled into view */
	int sel_pos = -1;
	for (int i = 0; i < ml.ncat_items; i++)
		if (ml.cat_idx[i] == sel) { sel_pos = i; break; }
	if (sel_pos >= 0) {
		if (sel_pos < mscroll) mscroll = sel_pos;
		if (sel_pos >= mscroll + ml.vis_rows) mscroll = sel_pos - ml.vis_rows + 1;
	}
	if (mscroll > ml.ncat_items - ml.vis_rows) mscroll = ml.ncat_items - ml.vis_rows;
	if (mscroll < 0) mscroll = 0;

	/* Active category (or flat menu) scrollable rows */
	for (int i = 0; i < ml.vis_rows && mscroll + i < ml.ncat_items; i++) {
		int idx = ml.cat_idx[mscroll + i];
		int ry = ml.list_y + i * ml.row_h + 4;
		draw_item_row(idx, rx, ry, rw, ml.row_h - 10, idx == sel);
	}

	/* Scrollbar indicator */
	if (ml.ncat_items > ml.vis_rows) {
		int sx = DRAWER_X + DRAWER_W - 11;
		int sh = (ml.list_h * ml.vis_rows) / ml.ncat_items;
		if (sh < 36) sh = 36;
		int sy = ml.list_y + (ml.list_h - sh) * mscroll / (ml.ncat_items - ml.vis_rows);
		fill_rrect(sx, sy, 6, sh, 3, 190, g_th->accent.r, g_th->accent.g, g_th->accent.b);
	}

	/* Footer / hint or transient error message */
	fill_rect(DRAWER_X + 3, g_sh - FOOTER_H, DRAWER_W - 3, FOOTER_H, 220,
		  g_th->footer_bg.r, g_th->footer_bg.g, g_th->footer_bg.b);
	fill_rect(DRAWER_X + 20, g_sh - FOOTER_H, DRAWER_W - 40, 1, 80,
		  g_th->border.r, g_th->border.g, g_th->border.b);
	if (now_ms() < msg_until && msg_bar[0]) {
		draw_text_clip(DRAWER_X + 24, g_sh - 19, 20, 1, DRAWER_X + DRAWER_W - 22, msg_bar, 255, 196, 102);
	} else {
		int is_adj = (nitems > 0 && (items[sel].type == T_SLIDER || items[sel].type == T_CHOICE));
		const char *hint;
		if (ncats > 0) {
			hint = is_adj
				? tr("L/R: categoria   Izq/Der: cambiar   B: salir")
				: tr("L/R: categoria   A: aceptar   B: salir");
		} else {
			hint = is_adj
				? tr("Izq/Der: cambiar    B: salir")
				: tr("A: aceptar    B: salir");
		}
		draw_text_clip(DRAWER_X + 24, g_sh - 19, 20, 0, DRAWER_X + DRAWER_W - 22, hint,
			       g_th->text_dim.r, g_th->text_dim.g, g_th->text_dim.b);
	}
}

static void draw_modal_frame(const char *title, const char *foot)
{
	set_rect_flat(0, 0, g_sw, g_sh, 148, 5, 8, 15);
	fill_rrect(MODAL_X - 3, MODAL_Y - 3, MODAL_W + 6, MODAL_H + 6, 20, 225,
		   g_th->border.r, g_th->border.g, g_th->border.b);
	fill_rrect(MODAL_X, MODAL_Y, MODAL_W, MODAL_H, 18, 246,
		   g_th->modal_bg.r, g_th->modal_bg.g, g_th->modal_bg.b);
	fill_rrect(MODAL_X, MODAL_Y, MODAL_W, 80, 18, 235,
		   g_th->header_bg.r, g_th->header_bg.g, g_th->header_bg.b);
	draw_text_clip(MODAL_X + 28, MODAL_Y + 52, 30, 1, MODAL_X + MODAL_W - 144, title,
		       g_th->text_hi.r, g_th->text_hi.g, g_th->text_hi.b);
	/* Back button */
	fill_rrect(MODAL_X + MODAL_W - 126, MODAL_Y + 18, 104, 44, 12, 205,
		   g_th->pill_bg.r, g_th->pill_bg.g, g_th->pill_bg.b);
	const char *bk = tr("Volver");
	float bkw = measure_text(21, 1, bk);
	draw_text_clip(MODAL_X + MODAL_W - 126 + (104 - (int)bkw) / 2, MODAL_Y + 48, 21, 1,
		       MODAL_X + MODAL_W - 24, bk, g_th->text_hi.r, g_th->text_hi.g, g_th->text_hi.b);
	/* Footer */
	fill_rect(MODAL_X + 20, MODAL_Y + MODAL_H - 58, MODAL_W - 40, 1, 85,
		  g_th->border.r, g_th->border.g, g_th->border.b);
	draw_text_clip(MODAL_X + 26, MODAL_Y + MODAL_H - 21, 20, 0, MODAL_X + MODAL_W - 26, foot,
		       g_th->text_dim.r, g_th->text_dim.g, g_th->text_dim.b);
}

static void draw_view(void)
{
	draw_modal_frame(vtitle, tr("Arriba/Abajo: desplazar   L/R: pagina   Y: repetir   A/B: volver"));
	const char *s = (jmain.active && !jmain.len) ? tr("Ejecutando...") : (jmain.active ? jmain.buf : vtext);
	int x = MODAL_X + 28, y = MODAL_Y + 114, max_y = MODAL_Y + MODAL_H - 70;
	int line = 0;
	for (const char *p = s; *p && y < max_y; ) {
		const char *e = strchr(p, '\n');
		size_t l = e ? (size_t)(e - p) : strlen(p);
		if (line >= vscroll) {
			char ln[256];
			if (l >= sizeof ln) l = sizeof ln - 1;
			memcpy(ln, p, l);
			ln[l] = '\0';
			draw_text_clip(x, y, 23, 0, MODAL_X + MODAL_W - 28, ln,
				       g_th->text_hi.r, g_th->text_hi.g, g_th->text_hi.b);
			y += 32;
		}
		line++;
		if (!e) break;
		p = e + 1;
	}
	if (jmain.active) {
		static const char *sp[4] = { "|", "/", "-", "\\" };
		draw_text_clip(MODAL_X + MODAL_W - 166, MODAL_Y + 52, 26, 1, MODAL_X + MODAL_W - 134,
			       sp[(now_ms() / 160) & 3], g_th->accent.r, g_th->accent.g, g_th->accent.b);
	}
}

static void draw_pick(void)
{
	draw_modal_frame(pick_title, tr("Arriba/Abajo: elegir   A: aceptar   X: buscar de nuevo   B: volver"));
	if (pl_loading) {
		draw_text_clip(MODAL_X + 38, MODAL_Y + 148, 28, 1, MODAL_X + MODAL_W - 38,
			       tr("Buscando..."), g_th->accent.r, g_th->accent.g, g_th->accent.b);
		return;
	}
	if (!npicks) {
		draw_text_clip(MODAL_X + 38, MODAL_Y + 148, 26, 0, MODAL_X + MODAL_W - 38,
			       tr("(sin resultados)"), g_th->text_dim.r, g_th->text_dim.g, g_th->text_dim.b);
		return;
	}
	int vis = 9, rh = 70, y0 = MODAL_Y + 96;
	if (psel < pscroll) pscroll = psel;
	if (psel >= pscroll + vis) pscroll = psel - vis + 1;
	for (int i = 0; i < vis && pscroll + i < npicks; i++) {
		int idx = pscroll + i;
		int ry = y0 + i * rh;
		int is_sel = (idx == psel);
		RgColor bg = is_sel ? g_th->sel_bg : g_th->card_bg;
		fill_rrect(MODAL_X + 26, ry, MODAL_W - 52, rh - 10, 12, is_sel ? 245 : 185, bg.r, bg.g, bg.b);
		draw_text_clip(MODAL_X + 46, ry + 39, 24, is_sel ? 1 : 0, MODAL_X + MODAL_W - 44,
			       picks[idx].label, g_th->text_hi.r, g_th->text_hi.g, g_th->text_hi.b);
	}
}

static void draw_osk(void)
{
	draw_modal_frame(osk_prompt, tr("A: escribir   B: borrar   X: espacio   Y: mayus/simbolos"));
	fill_rrect(MODAL_X + 28, MODAL_Y + 96, MODAL_W - 56, 66, 12, 240,
		   g_th->track_bg.r, g_th->track_bg.g, g_th->track_bg.b);
	char b[160];
	snprintf(b, sizeof b, "%s%s", osk_buf, ((now_ms() / 500) & 1) ? "_" : " ");
	draw_text_clip(MODAL_X + 46, MODAL_Y + 139, 30, 1, MODAL_X + MODAL_W - 46, b,
		       g_th->accent.r, g_th->accent.g, g_th->accent.b);

	int cw = 96, ch = 92;
	int x0 = MODAL_X + (MODAL_W - 10 * cw) / 2;
	int y0 = MODAL_Y + 184;
	for (int r = 0; r < 4; r++) {
		for (int c = 0; c < 10; c++) {
			int x = x0 + c * cw, y = y0 + r * ch;
			int is_sel = (r == osk_r && c == osk_c);
			RgColor bg = is_sel ? g_th->sel_bg : g_th->card_bg;
			fill_rrect(x + 4, y + 4, cw - 8, ch - 8, 12, is_sel ? 250 : 215, bg.r, bg.g, bg.b);
			char k[2] = { LAYER[osk_layer][r][c], '\0' };
			float kw = measure_text(32, 1, k);
			draw_text_clip(x + (cw - (int)kw) / 2, y + 57, 32, 1, x + cw - 4, k,
				       g_th->text_hi.r, g_th->text_hi.g, g_th->text_hi.b);
		}
	}
	int aw = (10 * cw) / 4;
	for (int c = 0; c < 4; c++) {
		int x = x0 + c * aw, y = y0 + 4 * ch + 14;
		int is_sel = (osk_r == 4 && osk_c == c);
		RgColor bg = is_sel ? g_th->sel_bg : g_th->pill_bg;
		fill_rrect(x + 4, y + 4, aw - 8, 82, 12, is_sel ? 250 : 220, bg.r, bg.g, bg.b);
		const char *oa = tr(OSKACT[c]);
		float ow = measure_text(24, 1, oa);
		draw_text_clip(x + (aw - (int)ow) / 2, y + 54, 24, 1, x + aw - 8, oa,
			       g_th->text_hi.r, g_th->text_hi.g, g_th->text_hi.b);
	}
}

static void draw_confirm(void)
{
	draw_menu();
	fill_rect(0, 0, g_sw, g_sh, 150, 4, 7, 14);
	int cx = (g_sw - 760) / 2, cy = (g_sh - 300) / 2;
	fill_rrect(cx - 3, cy - 3, 766, 306, 20, 230, g_th->danger.r, g_th->danger.g, g_th->danger.b);
	fill_rrect(cx, cy, 760, 300, 18, 248, g_th->modal_bg.r, g_th->modal_bg.g, g_th->modal_bg.b);
	draw_text_clip(cx + 36, cy + 68, 29, 1, cx + 724, items[sel].label,
		       g_th->text_hi.r, g_th->text_hi.g, g_th->text_hi.b);
	draw_text_clip(cx + 36, cy + 136, 26, 1, cx + 724, tr("Seguro?"), 255, 204, 102);
	/* Touch/gamepad buttons */
	fill_rrect(cx + 36, cy + 190, 332, 74, 14, 245, g_th->sel_bg.r, g_th->sel_bg.g, g_th->sel_bg.b);
	fill_rrect(cx + 392, cy + 190, 332, 74, 14, 225, g_th->pill_bg.r, g_th->pill_bg.g, g_th->pill_bg.b);
	draw_text_clip(cx + 62, cy + 236, 24, 1, cx + 356, "A: OK", 255, 255, 255);
	draw_text_clip(cx + 418, cy + 236, 24, 1, cx + 712, "B: Cancel",
		       g_th->text_hi.r, g_th->text_hi.g, g_th->text_hi.b);
}

/* ---- Actions ---- */
static void run_screenshot_clean(void)
{
	g_pending_screenshot = 1;
	g_quit = 1;
}

static void activate_menu_item(int idx)
{
	if (idx < 0 || idx >= nitems) return;
	Item *it = &items[idx];
	if (it->type == T_RUN) {
		if (!strncmp(it->act, "rgslide-ctl screenshot", 22)) {
			run_screenshot_clean();
			return;
		}
		view_open(it->label, it->act, 0, M_VIEW);
	} else if (it->type == T_LIST) {
		pick_open(it->label, it->get, it->act);
	} else if (it->type == T_CONFIRM) {
		mode = M_CONFIRM;
		g_dirty = 1;
	}
}

static void switch_cat(int new_cat)
{
	if (ncats <= 0) return;
	cur_cat = (new_cat % ncats + ncats) % ncats;
	mscroll = 0;
	for (int i = 0; i < nitems; i++) {
		if (items[i].cat == cur_cat) { sel = i; return; }
	}
}

static void handle(int act)
{
	g_dirty = 1;
	if (mode == M_MENU) {
		if (!nitems) { if (act == A_B) g_quit = 1; return; }
		int nav[MAX_ITEMS];
		int nnav = build_nav_list(nav);
		int pos = 0;
		for (int i = 0; i < nnav; i++) if (nav[i] == sel) { pos = i; break; }
		if (nnav > 0) sel = nav[pos];
		Item *it = &items[sel];
		if (act == A_UP && nnav > 0) sel = nav[(pos + nnav - 1) % nnav];
		else if (act == A_DOWN && nnav > 0) sel = nav[(pos + 1) % nnav];
		else if (act == A_L) {
			if (ncats > 0) switch_cat(cur_cat - 1);
			else if (nnav > 0) sel = nav[pos > 5 ? pos - 5 : 0];
		} else if (act == A_R) {
			if (ncats > 0) switch_cat(cur_cat + 1);
			else if (nnav > 0) sel = nav[pos + 5 < nnav ? pos + 5 : nnav - 1];
		} else if (act == A_B) g_quit = 1;
		else if ((act == A_LEFT || act == A_RIGHT) && it->type == T_SLIDER) {
			int d = (act == A_RIGHT ? it->step : -it->step);
			int nv = it->val + d;
			if (nv < it->minv) nv = it->minv;
			if (nv > it->maxv) nv = it->maxv;
			if (nv != it->val) { it->val = nv; it->loaded = 1; it->dirty = 1; }
		} else if ((act == A_LEFT || act == A_RIGHT) && it->type == T_CHOICE && it->nopt > 0) {
			it->cur = (it->cur + (act == A_RIGHT ? 1 : it->nopt - 1)) % it->nopt;
			it->loaded = 1;
			it->dirty = 1;
			if (it->set && !strncmp(it->set, "rgslide-ctl theme set", 21))
				g_th = rg_theme_find(it->opt[it->cur]);
		} else if (act == A_A) {
			activate_menu_item(sel);
		}
	} else if (mode == M_VIEW) {
		if (act == A_UP && vscroll > 0) vscroll--;
		else if (act == A_DOWN) vscroll++;
		else if (act == A_L) vscroll = vscroll > 10 ? vscroll - 10 : 0;
		else if (act == A_R) vscroll += 10;
		else if (act == A_Y && !jmain.active) { vwas_running = 1; job_start(&jmain, vcmd, -1); }
		else if (act == A_A || act == A_B) {
			job_kill(&jmain);
			if (viewonly) g_quit = 1;
			else mode = M_MENU;
		}
	} else if (mode == M_PICK) {
		if (act == A_B) { job_kill(&jmain); mode = M_MENU; }
		else if (act == A_X && !pl_loading) { pl_loading = 1; job_start(&jmain, pick_listcmd, -1); }
		else if (!pl_loading && npicks) {
			if (act == A_UP) psel = (psel + npicks - 1) % npicks;
			else if (act == A_DOWN) psel = (psel + 1) % npicks;
			else if (act == A_A) {
				Pick *p = &picks[psel];
				if (*p->prompt) {
					free(pick_val); pick_val = xstrdup(p->val);
					free(osk_prompt); osk_prompt = xstrdup(p->prompt);
					osk_buf[0] = '\0'; osk_r = osk_c = osk_layer = 0;
					mode = M_OSK;
				} else {
					char *c = subst(pick_actcmd, p->val, "", 0);
					view_open(pick_title, c, 0, M_VIEW);
					free(c);
				}
			}
		}
	} else if (mode == M_OSK) {
		size_t l = strlen(osk_buf);
		if (act == A_UP) { osk_r = (osk_r + 4) % 5; if (osk_r == 4 && osk_c > 3) osk_c = 3; }
		else if (act == A_DOWN) { osk_r = (osk_r + 1) % 5; if (osk_r == 4 && osk_c > 3) osk_c = 3; }
		else if (act == A_LEFT) osk_c = (osk_c + (osk_r == 4 ? 3 : 9)) % (osk_r == 4 ? 4 : 10);
		else if (act == A_RIGHT) osk_c = (osk_c + 1) % (osk_r == 4 ? 4 : 10);
		else if (act == A_B) { if (l) osk_buf[l - 1] = '\0'; else mode = M_PICK; }
		else if (act == A_X && l + 1 < sizeof osk_buf) { osk_buf[l] = ' '; osk_buf[l + 1] = '\0'; }
		else if (act == A_Y) osk_layer = (osk_layer + 1) % 3;
		else if (act == A_A) {
			if (osk_r < 4) {
				if (l + 1 < sizeof osk_buf) { osk_buf[l] = LAYER[osk_layer][osk_r][osk_c]; osk_buf[l + 1] = '\0'; }
			} else if (osk_c == 0 && l + 1 < sizeof osk_buf) {
				osk_buf[l] = ' '; osk_buf[l + 1] = '\0';
			} else if (osk_c == 1 && l) {
				osk_buf[l - 1] = '\0';
			} else if (osk_c == 2) {
				osk_layer = (osk_layer + 1) % 3;
			} else if (osk_c == 3) {
				char *c = subst(pick_actcmd, pick_val, osk_buf, 0);
				view_open(pick_title, c, 0, M_VIEW);
				free(c);
			}
		}
	} else if (mode == M_CONFIRM) {
		if (act == A_B) mode = M_MENU;
		else if (act == A_A) {
			if (!strcmp(items[sel].act, "rgslide-ctl kill-game")) {
				view_open(items[sel].label, items[sel].act, 0, M_VIEW);
			} else {
				view_open(items[sel].label, items[sel].act, 0, M_VIEW);
			}
		}
	}
}

/* ---- Wayland Buffer Management ---- */
static void on_buf_release(void *data, struct wl_buffer *buf)
{
	(void)buf;
	ShmBuf *b = data;
	b->busy = 0;
}

static const struct wl_buffer_listener g_buf_listener = {
	.release = on_buf_release,
};

static int init_shm_buf(ShmBuf *b, int w, int h)
{
	int stride = w * 4;
	b->size = (size_t)stride * (size_t)h;
	int fd = memfd_create("rgslide-panel", MFD_CLOEXEC);
	if (fd < 0) return -1;
	if (ftruncate(fd, (off_t)b->size) < 0) { close(fd); return -1; }
	b->px = mmap(NULL, b->size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (b->px == MAP_FAILED) { b->px = NULL; close(fd); return -1; }
	struct wl_shm_pool *pool = wl_shm_create_pool(g_shm, fd, (int32_t)b->size);
	b->buf = wl_shm_pool_create_buffer(pool, 0, w, h, stride, WL_SHM_FORMAT_ARGB8888);
	wl_shm_pool_destroy(pool);
	close(fd);
	if (!b->buf) return -1;
	wl_buffer_add_listener(b->buf, &g_buf_listener, b);
	b->busy = 0;
	return 0;
}

static void render_frame(void)
{
	if (!g_configured || !g_surf) return;
	ShmBuf *b = !g_bufs[0].busy ? &g_bufs[0] : (!g_bufs[1].busy ? &g_bufs[1] : &g_bufs[0]);
	if (!b->buf) return;
	g_fb = b->px;
	switch (mode) {
	case M_MENU: draw_menu(); break;
	case M_VIEW: draw_view(); break;
	case M_PICK: draw_pick(); break;
	case M_OSK: draw_osk(); break;
	case M_CONFIRM: draw_confirm(); break;
	}
	b->busy = 1;
	wl_surface_attach(g_surf, b->buf, 0, 0);
	wl_surface_damage_buffer(g_surf, 0, 0, g_sw, g_sh);
	wl_surface_commit(g_surf);
	wl_display_flush(g_dpy);
	g_dirty = 0;
}

/* ---- Wayland Touch & Keyboard ---- */
static int g_tid = -1;
static int g_tx0, g_ty0, g_tx, g_ty;
static int g_drag_slider = -1;
static int g_dragged = 0;

static void touch_set_slider(int idx, int tx)
{
	if (idx < 0 || idx >= nitems || items[idx].type != T_SLIDER) return;
	Item *it = &items[idx];
	int bx = DRAWER_X + 18 + 226, bw = 294;
	int rel = tx - bx;
	if (rel < 0) rel = 0;
	if (rel > bw) rel = bw;
	int span = it->maxv - it->minv;
	int raw = it->minv + (span * rel + bw / 2) / bw;
	int stepped = it->minv + ((raw - it->minv + it->step / 2) / it->step) * it->step;
	if (stepped < it->minv) stepped = it->minv;
	if (stepped > it->maxv) stepped = it->maxv;
	if (stepped != it->val) {
		it->val = stepped;
		it->loaded = 1;
		it->dirty = 1;
		g_dirty = 1;
	}
}

static int hit_menu_item(const MenuLayout *ml, int x, int y)
{
	if (x < DRAWER_X + 18 || x > DRAWER_X + DRAWER_W - 20) return -1;
	if (ml->npin > 0 && y >= ml->pin_y && y < ml->pin_y + ml->npin * ml->pin_rh) {
		int row = (y - ml->pin_y) / ml->pin_rh;
		if (row >= 0 && row < ml->npin) return ml->pin_idx[row];
	}
	if (y >= ml->list_y && y < ml->list_y + ml->list_h) {
		int row = (y - ml->list_y) / ml->row_h;
		int pos = mscroll + row;
		if (pos >= 0 && pos < ml->ncat_items) return ml->cat_idx[pos];
	}
	return -1;
}

static void on_touch_down(void *data, struct wl_touch *t, uint32_t ser, uint32_t time,
			  struct wl_surface *s, int32_t id, wl_fixed_t x, wl_fixed_t y)
{
	(void)data; (void)t; (void)ser; (void)time; (void)s;
	if (g_tid >= 0) return;
	g_tid = id;
	g_tx0 = g_tx = wl_fixed_to_int(x);
	g_ty0 = g_ty = wl_fixed_to_int(y);
	g_dragged = 0;
	g_drag_slider = -1;

	if (mode == M_MENU) {
		MenuLayout ml;
		compute_menu_layout(&ml);
		int idx = hit_menu_item(&ml, g_tx, g_ty);
		if (idx >= 0) {
			sel = idx;
			if (items[idx].type == T_SLIDER && g_tx >= DRAWER_X + 230) {
				g_drag_slider = idx;
				touch_set_slider(idx, g_tx);
			}
			g_dirty = 1;
		}
	}
}

static void on_touch_motion(void *data, struct wl_touch *t, uint32_t time, int32_t id,
			    wl_fixed_t x, wl_fixed_t y)
{
	(void)data; (void)t; (void)time;
	if (id != g_tid) return;
	int nx = wl_fixed_to_int(x), ny = wl_fixed_to_int(y);
	if (g_drag_slider >= 0) {
		touch_set_slider(g_drag_slider, nx);
		g_dragged = 1;
	} else if (abs(ny - g_ty) >= 40) {
		int dir = (ny < g_ty) ? 1 : -1;
		if (mode == M_MENU) {
			MenuLayout ml;
			compute_menu_layout(&ml);
			if (ml.ncat_items > ml.vis_rows) {
				mscroll += dir;
				if (mscroll < 0) mscroll = 0;
				if (mscroll > ml.ncat_items - ml.vis_rows) mscroll = ml.ncat_items - ml.vis_rows;
				g_dirty = 1;
			}
		} else if (mode == M_VIEW) {
			vscroll += dir * 2;
			if (vscroll < 0) vscroll = 0;
			g_dirty = 1;
		} else if (mode == M_PICK && npicks > 9) {
			pscroll += dir;
			if (pscroll < 0) pscroll = 0;
			if (pscroll > npicks - 9) pscroll = npicks - 9;
			g_dirty = 1;
		}
		g_ty = ny;
		g_dragged = 1;
	}
	g_tx = nx;
}

static void on_touch_up(void *data, struct wl_touch *t, uint32_t ser, uint32_t time, int32_t id)
{
	(void)data; (void)t; (void)ser; (void)time;
	if (id != g_tid) return;
	g_tid = -1;
	if (g_drag_slider >= 0 || g_dragged) {
		g_drag_slider = -1;
		return;
	}
	int x = g_tx0, y = g_ty0;
	if (mode == M_MENU) {
		if (x < DRAWER_X) { g_quit = 1; return; }
		if (y < HEADER_H && x >= DRAWER_X + DRAWER_W - 115) { g_quit = 1; return; }
		MenuLayout ml;
		compute_menu_layout(&ml);
		if (ncats > 0 && y >= ml.tab_y && y < ml.tab_y + ml.tab_h &&
		    x >= DRAWER_X + 18 && x <= DRAWER_X + DRAWER_W - 20) {
			int rx = DRAWER_X + 18, rw = DRAWER_W - 38, badge_w = 36;
			if (x < rx + badge_w + 4) { switch_cat(cur_cat - 1); g_dirty = 1; return; }
			if (x > rx + rw - badge_w - 4) { switch_cat(cur_cat + 1); g_dirty = 1; return; }
			int tx0 = rx + badge_w + 4, tw_total = rw - (badge_w + 4) * 2;
			int c = ((x - tx0) * ncats) / tw_total;
			if (c >= 0 && c < ncats) { switch_cat(c); g_dirty = 1; return; }
		}
		int idx = hit_menu_item(&ml, x, y);
		if (idx >= 0) {
			sel = idx;
			if (items[idx].type == T_CHOICE) {
				handle(x < DRAWER_X + DRAWER_W - 170 ? A_LEFT : A_RIGHT);
			} else if (items[idx].type != T_SLIDER) {
				activate_menu_item(idx);
			}
		}
	} else if (mode == M_CONFIRM) {
		int cx = (g_sw - 760) / 2, cy = (g_sh - 300) / 2;
		if (y >= cy + 185 && y <= cy + 270 && x >= cx + 30 && x <= cx + 375) handle(A_A);
		else handle(A_B);
	} else if (mode == M_VIEW) {
		if (y < MODAL_Y + 84 && x >= MODAL_X + MODAL_W - 135) handle(A_B);
		else if (x < MODAL_X || x > MODAL_X + MODAL_W || y < MODAL_Y || y > MODAL_Y + MODAL_H) handle(A_B);
	} else if (mode == M_PICK) {
		if (y < MODAL_Y + 84 && x >= MODAL_X + MODAL_W - 135) { handle(A_B); return; }
		int y0 = MODAL_Y + 96, rh = 70;
		if (!pl_loading && x >= MODAL_X + 26 && x <= MODAL_X + MODAL_W - 26 && y >= y0 && y < y0 + 9 * rh) {
			int idx = pscroll + (y - y0) / rh;
			if (idx >= 0 && idx < npicks) { psel = idx; handle(A_A); }
		}
	} else if (mode == M_OSK) {
		if (y < MODAL_Y + 84 && x >= MODAL_X + MODAL_W - 135) { handle(A_B); return; }
		int cw = 96, ch = 92;
		int x0 = MODAL_X + (MODAL_W - 10 * cw) / 2;
		int y0 = MODAL_Y + 184;
		if (x >= x0 && x < x0 + 10 * cw && y >= y0 && y < y0 + 4 * ch) {
			osk_r = (y - y0) / ch;
			osk_c = (x - x0) / cw;
			handle(A_A);
		} else if (x >= x0 && x < x0 + 10 * cw && y >= y0 + 4 * ch + 10 && y < y0 + 4 * ch + 100) {
			osk_r = 4;
			osk_c = (x - x0) / ((10 * cw) / 4);
			if (osk_c > 3) osk_c = 3;
			handle(A_A);
		}
	}
}

static void on_touch_frame(void *d, struct wl_touch *t) { (void)d; (void)t; }
static void on_touch_cancel(void *d, struct wl_touch *t) { (void)d; (void)t; g_tid = -1; g_drag_slider = -1; }

static const struct wl_touch_listener g_touch_listener = {
	.down = on_touch_down,
	.up = on_touch_up,
	.motion = on_touch_motion,
	.frame = on_touch_frame,
	.cancel = on_touch_cancel,
};

static void on_kbd_keymap(void *d, struct wl_keyboard *k, uint32_t f, int32_t fd, uint32_t sz)
{ (void)d; (void)k; (void)f; (void)sz; close(fd); }
static void on_kbd_enter(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *sf, struct wl_array *ks)
{ (void)d; (void)k; (void)s; (void)sf; (void)ks; }
static void on_kbd_leave(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *sf)
{ (void)d; (void)k; (void)s; (void)sf; }
static void on_kbd_mods(void *d, struct wl_keyboard *k, uint32_t s, uint32_t md, uint32_t ml, uint32_t mlo, uint32_t g)
{ (void)d; (void)k; (void)s; (void)md; (void)ml; (void)mlo; (void)g; }
static void on_kbd_repeat(void *d, struct wl_keyboard *k, int32_t r, int32_t dl)
{ (void)d; (void)k; (void)r; (void)dl; }

static void on_kbd_key(void *d, struct wl_keyboard *k, uint32_t s, uint32_t t, uint32_t key, uint32_t state)
{
	(void)d; (void)k; (void)s; (void)t;
	if (!state) return;
	switch (key) {
	case KEY_UP: handle(A_UP); break;
	case KEY_DOWN: handle(A_DOWN); break;
	case KEY_LEFT: handle(A_LEFT); break;
	case KEY_RIGHT: handle(A_RIGHT); break;
	case KEY_ENTER: case KEY_KPENTER: handle(A_A); break;
	case KEY_ESC: case KEY_BACKSPACE: handle(A_B); break;
	case KEY_PAGEUP: handle(A_L); break;
	case KEY_PAGEDOWN: handle(A_R); break;
	}
}

static const struct wl_keyboard_listener g_kbd_listener = {
	.keymap = on_kbd_keymap,
	.enter = on_kbd_enter,
	.leave = on_kbd_leave,
	.key = on_kbd_key,
	.modifiers = on_kbd_mods,
	.repeat_info = on_kbd_repeat,
};

static void on_seat_caps(void *data, struct wl_seat *seat, uint32_t caps)
{
	(void)data;
	if ((caps & WL_SEAT_CAPABILITY_TOUCH) && !g_touch) {
		g_touch = wl_seat_get_touch(seat);
		wl_touch_add_listener(g_touch, &g_touch_listener, NULL);
	}
	if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !g_kbd) {
		g_kbd = wl_seat_get_keyboard(seat);
		wl_keyboard_add_listener(g_kbd, &g_kbd_listener, NULL);
	}
}
static void on_seat_name(void *d, struct wl_seat *s, const char *n) { (void)d; (void)s; (void)n; }

static const struct wl_seat_listener g_seat_listener = {
	.capabilities = on_seat_caps,
	.name = on_seat_name,
};

static void on_configure(void *data, struct zwlr_layer_surface_v1 *s,
			 uint32_t serial, uint32_t w, uint32_t h)
{
	(void)data;
	zwlr_layer_surface_v1_ack_configure(s, serial);
	if (w > 0 && h > 0) { g_sw = (int)w; g_sh = (int)h; }
	if (!g_bufs[0].buf) {
		init_shm_buf(&g_bufs[0], g_sw, g_sh);
		init_shm_buf(&g_bufs[1], g_sw, g_sh);
	}
	g_configured = 1;
	g_dirty = 1;
	render_frame();
}

static void on_closed(void *data, struct zwlr_layer_surface_v1 *s)
{
	(void)data; (void)s;
	g_quit = 1;
}

static const struct zwlr_layer_surface_v1_listener g_lsurf_listener = {
	.configure = on_configure,
	.closed = on_closed,
};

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
	else if (!strcmp(iface, wl_seat_interface.name)) {
		g_seat = wl_registry_bind(reg, name, &wl_seat_interface, ver < 5 ? ver : 5);
		wl_seat_add_listener(g_seat, &g_seat_listener, NULL);
	}
}
static void on_global_remove(void *d, struct wl_registry *r, uint32_t n) { (void)d; (void)r; (void)n; }

static const struct wl_registry_listener g_reg_listener = {
	.global = on_global,
	.global_remove = on_global_remove,
};

/* ---- Evdev Gamepad Input with EVIOCGRAB ---- */
typedef struct {
	int fd;
	int ax_min[2], ax_max[2];
	int dpad_mask, stick_mask;
	int sel_down, start_down, home_down;
} Pad;

static Pad g_pads[MAX_PADS];
static int g_npads = 0;

static int test_bit(const unsigned long *bits, int bit)
{
	return (bits[bit / (sizeof(unsigned long) * 8)] >> (bit % (sizeof(unsigned long) * 8))) & 1;
}

static void open_gamepads(void)
{
	DIR *d = opendir("/dev/input");
	if (!d) return;
	struct dirent *de;
	while ((de = readdir(d)) != NULL && g_npads < MAX_PADS) {
		if (strncmp(de->d_name, "event", 5) != 0) continue;
		char path[300];
		snprintf(path, sizeof path, "/dev/input/%s", de->d_name);
		int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
		if (fd < 0) continue;

		char name[128] = "";
		ioctl(fd, EVIOCGNAME(sizeof name), name);
		/* Never grab hardware volume/power buttons or touchscreen */
		if (strstr(name, "gpio-keys") || strstr(name, "pmic") ||
		    strstr(name, "touch") || strstr(name, "ft5x06")) {
			close(fd);
			continue;
		}
		unsigned long keybits[(KEY_MAX / (sizeof(unsigned long) * 8)) + 1] = {0};
		if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keybits), keybits) < 0) {
			close(fd);
			continue;
		}
		if (!test_bit(keybits, BTN_SOUTH) && !test_bit(keybits, BTN_GAMEPAD) &&
		    !test_bit(keybits, BTN_START)) {
			close(fd);
			continue;
		}
		/* Grab exclusively so the background game/ES-DE never receives panel nav */
		(void)ioctl(fd, EVIOCGRAB, 1);

		Pad *p = &g_pads[g_npads++];
		memset(p, 0, sizeof *p);
		p->fd = fd;
		for (int ax = 0; ax < 2; ax++) {
			struct input_absinfo ai;
			if (ioctl(fd, EVIOCGABS(ax == 0 ? ABS_X : ABS_Y), &ai) == 0 && ai.maximum > ai.minimum) {
				p->ax_min[ax] = ai.minimum;
				p->ax_max[ax] = ai.maximum;
			} else {
				p->ax_min[ax] = -32768;
				p->ax_max[ax] = 32767;
			}
		}
	}
	closedir(d);
}

static void close_gamepads(void)
{
	for (int i = 0; i < g_npads; i++) {
		if (g_pads[i].fd >= 0) {
			(void)ioctl(g_pads[i].fd, EVIOCGRAB, 0);
			close(g_pads[i].fd);
			g_pads[i].fd = -1;
		}
	}
	g_npads = 0;
}

static void process_pad(Pad *p, uint64_t started_ms)
{
	struct input_event ev[32];
	ssize_t n;
	int allow_toggle = (now_ms() - started_ms) >= 350;
	while ((n = read(p->fd, ev, sizeof ev)) > 0) {
		int cnt = (int)(n / (ssize_t)sizeof(struct input_event));
		for (int i = 0; i < cnt; i++) {
			if (ev[i].type == EV_KEY) {
				int code = ev[i].code, v = ev[i].value;
				if (code == BTN_DPAD_UP)    { if (v) p->dpad_mask |= A_UP;    else p->dpad_mask &= ~A_UP;    continue; }
				if (code == BTN_DPAD_DOWN)  { if (v) p->dpad_mask |= A_DOWN;  else p->dpad_mask &= ~A_DOWN;  continue; }
				if (code == BTN_DPAD_LEFT)  { if (v) p->dpad_mask |= A_LEFT;  else p->dpad_mask &= ~A_LEFT;  continue; }
				if (code == BTN_DPAD_RIGHT) { if (v) p->dpad_mask |= A_RIGHT; else p->dpad_mask &= ~A_RIGHT; continue; }
				if (code == BTN_SELECT) { p->sel_down = (v != 0); }
				if (code == BTN_START)  { p->start_down = (v != 0); }
				if (code == KEY_F10 || code == BTN_MODE) { p->home_down = (v != 0); }
				if (v == 1) {
					if (p->sel_down && p->start_down) { g_quit = 1; return; }
					if (allow_toggle && p->sel_down && p->home_down) { g_quit = 1; return; }
					switch (code) {
					case BTN_SOUTH: handle(A_A); break;
					case BTN_EAST: case KEY_BACK: handle(A_B); break;
					case BTN_NORTH: handle(A_X); break;
					case BTN_WEST: handle(A_Y); break;
					case BTN_TL: handle(A_L); break;
					case BTN_TR: handle(A_R); break;
					}
				}
			} else if (ev[i].type == EV_ABS) {
				int code = ev[i].code, v = ev[i].value;
				if (code == ABS_HAT0X) {
					p->dpad_mask &= ~(A_LEFT | A_RIGHT);
					if (v < 0) p->dpad_mask |= A_LEFT;
					else if (v > 0) p->dpad_mask |= A_RIGHT;
				} else if (code == ABS_HAT0Y) {
					p->dpad_mask &= ~(A_UP | A_DOWN);
					if (v < 0) p->dpad_mask |= A_UP;
					else if (v > 0) p->dpad_mask |= A_DOWN;
				} else if (code == ABS_X || code == ABS_Y) {
					int ax = (code == ABS_X) ? 0 : 1;
					int mid = (p->ax_min[ax] + p->ax_max[ax]) / 2;
					int half = (p->ax_max[ax] - p->ax_min[ax]) / 2;
					int dz = half > 0 ? half / 2 : 16000;
					int rel = v - mid;
					if (ax == 0) {
						p->stick_mask &= ~(A_LEFT | A_RIGHT);
						if (rel < -dz) p->stick_mask |= A_LEFT;
						else if (rel > dz) p->stick_mask |= A_RIGHT;
					} else {
						p->stick_mask &= ~(A_UP | A_DOWN);
						if (rel < -dz) p->stick_mask |= A_UP;
						else if (rel > dz) p->stick_mask |= A_DOWN;
					}
				}
			}
		}
	}
}

static uint64_t g_last_sync_ms = 0;
static struct timespec g_vol_mtime, g_bri_mtime;

static void sync_external_sliders(uint64_t now)
{
	if (now - g_last_sync_ms < 150 || jset.active || g_drag_slider >= 0) return;
	g_last_sync_ms = now;

	struct { const char *path; const char *needle; struct timespec *mt; } watches[2] = {
		{ "/var/lib/rgslide/volume", "volume", &g_vol_mtime },
		{ "/var/lib/rgslide/brightness", "brightness", &g_bri_mtime },
	};
	for (int w = 0; w < 2; w++) {
		struct stat st;
		if (stat(watches[w].path, &st) != 0) continue;
		if (st.st_mtim.tv_sec == watches[w].mt->tv_sec &&
		    st.st_mtim.tv_nsec == watches[w].mt->tv_nsec)
			continue;
		*watches[w].mt = st.st_mtim;
		FILE *f = fopen(watches[w].path, "r");
		if (!f) continue;
		char buf[32];
		int ok = (fgets(buf, sizeof buf, f) != NULL);
		fclose(f);
		if (!ok) continue;
		int v = atoi(buf);
		for (int i = 0; i < nitems; i++) {
			if (items[i].type == T_SLIDER && !items[i].dirty && items[i].get &&
			    strstr(items[i].get, watches[w].needle)) {
				if (v < items[i].minv) v = items[i].minv;
				if (v > items[i].maxv) v = items[i].maxv;
				if (items[i].val != v) {
					items[i].val = v;
					items[i].loaded = 1;
					g_dirty = 1;
				}
			}
		}
	}
}

static void tick_jobs(void)
{
	uint64_t now = now_ms();
	sync_external_sliders(now);
	int got = 0;
	for (int i = 0; i < n_jinit; i++) {
		if (job_poll(&jinit[i], NULL)) {
			int idx = jinit[i].tag;
			if (idx >= 0 && idx < nitems) apply_item_get_output(&items[idx], jinit[i].buf);
		}
	}
	if (job_poll(&jmain, &got)) {
		if (mode == M_VIEW) {
			free(vtext);
			vtext = xstrdup(jmain.buf);
			if (WIFEXITED(jmain.status) && WEXITSTATUS(jmain.status)) {
				char b[96], c[64];
				snprintf(c, sizeof c, tr("[codigo de salida %d]"), WEXITSTATUS(jmain.status));
				snprintf(b, sizeof b, "\n%s\n", c);
				vtext = realloc(vtext, strlen(vtext) + strlen(b) + 1);
				strcat(vtext, b);
			}
			vwas_running = 0;
			vnext = now + (uint64_t)vrefresh * 1000ULL;
			g_dirty = 1;
		} else if (mode == M_PICK) {
			pl_loading = 0;
			pick_parse(jmain.buf);
			g_dirty = 1;
		}
	} else if (got && mode == M_VIEW) {
		g_dirty = 1;
	}
	if (mode == M_VIEW && vrefresh && !jmain.active && now >= vnext)
		job_start(&jmain, vcmd, -1);
	if (statcmd) {
		int sgot = 0;
		if (job_poll(&jstat, &sgot)) {
			free(stat_text);
			stat_text = xstrdup(jstat.buf);
			stat_next = now + 4000;
			g_dirty = 1;
		} else if (sgot && (!stat_text || !*stat_text)) {
			g_dirty = 1;
		}
		if (!jstat.active && now >= stat_next && mode == M_MENU)
			job_start(&jstat, statcmd, -1);
	}
	if (job_poll(&jset, NULL)) {
		if (WIFEXITED(jset.status) && WEXITSTATUS(jset.status)) {
			char *e = jset.buf;
			size_t n = strlen(e);
			while (n && (e[n - 1] == '\n' || e[n - 1] == '\r')) e[--n] = '\0';
			char *l = strrchr(e, '\n');
			setmsg(l ? l + 1 : e);
		} else {
			/* Trigger a quick status card refresh after changing a setting */
			stat_next = now + 150;
		}
	}
	if (!jset.active) {
		for (int i = 0; i < nitems; i++) {
			if (items[i].dirty) {
				Item *it = &items[i];
				it->dirty = 0;
				char *c = (it->type == T_SLIDER)
					? subst(it->set, "", "", it->val)
					: subst(it->set, it->opt[it->cur], "", 0);
				job_start(&jset, c, -1);
				free(c);
				break;
			}
		}
	}
}

static void destroy_surface(void)
{
	unlink(PANEL_OPEN_MARKER);
	if (g_lsurf) { zwlr_layer_surface_v1_destroy(g_lsurf); g_lsurf = NULL; }
	if (g_surf) { wl_surface_destroy(g_surf); g_surf = NULL; }
	g_configured = 0;
	if (g_dpy) wl_display_flush(g_dpy);
}

int main(int argc, char **argv)
{
	(void)lang_cols;
	signal(SIGINT, on_sig);
	signal(SIGTERM, on_sig);
	signal(SIGPIPE, SIG_IGN);

	lang_init();
	g_th = rg_theme_load();
	if (argc < 2) {
		fprintf(stderr, "usage: rgslide-panel <file.menu> | --view <title> <cmd> [sec]\n");
		return 1;
	}
	int lock_fd = open(PANEL_LOCK_PATH, O_RDWR | O_CREAT | O_CLOEXEC, 0666);
	if (lock_fd >= 0 && flock(lock_fd, LOCK_EX | LOCK_NB) < 0) {
		/* Another rgslide-panel instance is already open; avoid stacking */
		close(lock_fd);
		return 0;
	}
	if (!strcmp(argv[1], "--view") && argc >= 4) {
		viewonly = 1;
	} else {
		load_menu(argv[1]);
	}

	load_fonts();

	g_dpy = wl_display_connect(NULL);
	if (!g_dpy) {
		fprintf(stderr, "rgslide-panel: cannot connect to Wayland display\n");
		return 1;
	}
	struct wl_registry *reg = wl_display_get_registry(g_dpy);
	wl_registry_add_listener(reg, &g_reg_listener, NULL);
	wl_display_roundtrip(g_dpy);
	wl_display_roundtrip(g_dpy);
	if (!g_comp || !g_shm || !g_layer_shell) {
		fprintf(stderr, "rgslide-panel: compositor lacks wlr-layer-shell or wl_shm\n");
		wl_display_disconnect(g_dpy);
		return 1;
	}

	open_gamepads();

	{
		int mfd = open(PANEL_OPEN_MARKER, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
		if (mfd >= 0) close(mfd);
	}

	g_surf = wl_compositor_create_surface(g_comp);
	g_lsurf = zwlr_layer_shell_v1_get_layer_surface(
		g_layer_shell, g_surf, NULL, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "rgslide-panel");
	zwlr_layer_surface_v1_set_size(g_lsurf, SCR_W, SCR_H);
	zwlr_layer_surface_v1_set_anchor(
		g_lsurf,
		ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
		ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
	zwlr_layer_surface_v1_set_exclusive_zone(g_lsurf, -1);
	zwlr_layer_surface_v1_set_margin(g_lsurf, 0, 0, 0, 0);
	zwlr_layer_surface_v1_set_keyboard_interactivity(g_lsurf, ZWLR_LAYER_SURFACE_V1_KB_EXCLUSIVE);
	zwlr_layer_surface_v1_add_listener(g_lsurf, &g_lsurf_listener, NULL);
	wl_surface_commit(g_surf);
	wl_display_flush(g_dpy);

	if (viewonly) {
		view_open(tr(argv[2]), argv[3], argc > 4 ? atoi(argv[4]) : 0, M_VIEW);
	} else {
		start_async_item_loads();
		if (statcmd) job_start(&jstat, statcmd, -1);
	}

	uint64_t started_ms = now_ms();
	uint64_t next_rep = 0;
	int prev_dir = 0;
	int wlfd = wl_display_get_fd(g_dpy);

	while (!g_quit) {
		while (wl_display_prepare_read(g_dpy) != 0)
			wl_display_dispatch_pending(g_dpy);
		if (wl_display_flush(g_dpy) < 0 && errno != EAGAIN) {
			wl_display_cancel_read(g_dpy);
			break;
		}

		struct pollfd pfds[1 + MAX_PADS + 3 + MAX_JOBS];
		int nfds = 0;
		pfds[nfds++] = (struct pollfd){ .fd = wlfd, .events = POLLIN };
		int pad_base = nfds;
		for (int i = 0; i < g_npads; i++)
			pfds[nfds++] = (struct pollfd){ .fd = g_pads[i].fd, .events = POLLIN };
		if (jmain.active && jmain.fd >= 0) pfds[nfds++] = (struct pollfd){ .fd = jmain.fd, .events = POLLIN };
		if (jstat.active && jstat.fd >= 0) pfds[nfds++] = (struct pollfd){ .fd = jstat.fd, .events = POLLIN };
		if (jset.active && jset.fd >= 0)   pfds[nfds++] = (struct pollfd){ .fd = jset.fd, .events = POLLIN };
		for (int i = 0; i < n_jinit; i++)
			if (jinit[i].active && jinit[i].fd >= 0)
				pfds[nfds++] = (struct pollfd){ .fd = jinit[i].fd, .events = POLLIN };

		int timeout = 120;
		if (prev_dir != 0) timeout = 30;
		else if (mode == M_OSK || jmain.active || jset.active) timeout = 100;
		else if (now_ms() < msg_until) timeout = 200;

		int pr = poll(pfds, (nfds_t)nfds, timeout);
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

		int cur_dir = 0;
		for (int i = 0; i < g_npads; i++) {
			if (pfds[pad_base + i].revents & POLLIN)
				process_pad(&g_pads[i], started_ms);
			cur_dir |= g_pads[i].dpad_mask | g_pads[i].stick_mask;
		}

		uint64_t now = now_ms();
		for (int b = 1; b <= 8; b <<= 1) {
			if ((cur_dir & b) && !(prev_dir & b)) {
				handle(b);
				next_rep = now + 330;
			}
		}
		if (cur_dir && cur_dir == prev_dir && now >= next_rep) {
			for (int b = 1; b <= 8; b <<= 1)
				if (cur_dir & b) handle(b);
			next_rep = now + 75;
		}
		prev_dir = cur_dir;

		tick_jobs();

		if ((mode == M_VIEW && jmain.active) || mode == M_OSK ||
		    (msg_bar[0] && now >= msg_until)) {
			if (msg_bar[0] && now >= msg_until) msg_bar[0] = '\0';
			g_dirty = 1;
		}
		if (g_dirty && g_configured && !g_quit)
			render_frame();
	}

	/* Wait briefly for an in-flight setting command (e.g., slider/choice change) */
	if (jset.active) {
		uint64_t dl = now_ms() + 1200;
		while (jset.active && now_ms() < dl) {
			if (job_poll(&jset, NULL)) break;
			usleep(10000);
		}
	}

	job_kill(&jmain);
	job_kill(&jstat);
	job_kill(&jset);
	for (int i = 0; i < n_jinit; i++) job_kill(&jinit[i]);

	/* Destroy layer surface FIRST so wlroots snaps back to Direct Scanout */
	destroy_surface();
	close_gamepads();

	for (int i = 0; i < 2; i++) {
		if (g_bufs[i].buf) wl_buffer_destroy(g_bufs[i].buf);
		if (g_bufs[i].px) munmap(g_bufs[i].px, g_bufs[i].size);
	}
	wl_display_disconnect(g_dpy);

	if (g_pending_screenshot) {
		/* Let compositor present one clean frame without the panel, then capture */
		usleep(200000);
		int rc = system("/usr/local/bin/rgslide-ctl screenshot >/dev/null 2>&1");
		(void)rc;
	}

	for (int i = 0; i < GLYPH_CACHE_SZ; i++) free(g_gcache[i].bmp);
	free(g_font_reg_data);
	free(g_font_bold_data);
	return 0;
}
