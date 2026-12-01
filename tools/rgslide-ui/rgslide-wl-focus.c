/*
 * rgslide-wl-focus.c - Minimal pure-C Wayland toplevel lister/switcher for labwc
 * using zwlr_foreign_toplevel_manager_v1 (no external XML deps, links only
 * libwayland-client).
 *
 * Usage:
 *   rgslide-wl-focus list               List open toplevels (idx\tactive\tapp_id\ttitle)
 *   rgslide-wl-focus focus <needle>     Activate toplevel matching app_id or title
 *   rgslide-wl-focus next               Cycle to next non-ES-DE toplevel (or next overall)
 *   rgslide-wl-focus close <needle>     Close toplevel matching app_id or title
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wayland-client.h>

/* ---- Inline zwlr_foreign_toplevel_management_unstable_v1 (v3) bindings ---- */
struct zwlr_foreign_toplevel_manager_v1;
struct zwlr_foreign_toplevel_handle_v1;

enum {
	TOPLEVEL_STATE_MAXIMIZED  = 0,
	TOPLEVEL_STATE_MINIMIZED  = 1,
	TOPLEVEL_STATE_ACTIVATED  = 2,
	TOPLEVEL_STATE_FULLSCREEN = 3,
};

struct zwlr_foreign_toplevel_manager_v1_listener {
	void (*toplevel)(void *data,
			 struct zwlr_foreign_toplevel_manager_v1 *mgr,
			 struct zwlr_foreign_toplevel_handle_v1 *handle);
	void (*finished)(void *data,
			 struct zwlr_foreign_toplevel_manager_v1 *mgr);
};

struct zwlr_foreign_toplevel_handle_v1_listener {
	void (*title)(void *data, struct zwlr_foreign_toplevel_handle_v1 *h, const char *title);
	void (*app_id)(void *data, struct zwlr_foreign_toplevel_handle_v1 *h, const char *app_id);
	void (*output_enter)(void *data, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_output *output);
	void (*output_leave)(void *data, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_output *output);
	void (*state)(void *data, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_array *state);
	void (*done)(void *data, struct zwlr_foreign_toplevel_handle_v1 *h);
	void (*closed)(void *data, struct zwlr_foreign_toplevel_handle_v1 *h);
	void (*parent)(void *data, struct zwlr_foreign_toplevel_handle_v1 *h,
		       struct zwlr_foreign_toplevel_handle_v1 *parent);
};

static const struct wl_interface zwlr_foreign_toplevel_handle_v1_interface;

static const struct wl_interface *ft_mgr_types[] = {
	&zwlr_foreign_toplevel_handle_v1_interface,
};

static const struct wl_message ft_mgr_requests[] = {
	{ "stop", "", ft_mgr_types },
};

static const struct wl_message ft_mgr_events[] = {
	{ "toplevel", "n", ft_mgr_types },
	{ "finished", "", ft_mgr_types },
};

static const struct wl_interface zwlr_foreign_toplevel_manager_v1_interface = {
	"zwlr_foreign_toplevel_manager_v1", 3,
	1, ft_mgr_requests,
	2, ft_mgr_events,
};

static const struct wl_interface *ft_handle_req_activate[] = { &wl_seat_interface };
static const struct wl_interface *ft_handle_req_rect[] = {
	&wl_surface_interface, NULL, NULL, NULL, NULL,
};
static const struct wl_interface *ft_handle_req_fs[] = { &wl_output_interface };
static const struct wl_interface *ft_handle_null[] = { NULL };
static const struct wl_interface *ft_handle_ev_out[] = { &wl_output_interface };
static const struct wl_interface *ft_handle_ev_parent[] = {
	&zwlr_foreign_toplevel_handle_v1_interface,
};

static const struct wl_message ft_handle_requests[] = {
	{ "set_maximized", "", ft_handle_null },
	{ "unset_maximized", "", ft_handle_null },
	{ "set_minimized", "", ft_handle_null },
	{ "unset_minimized", "", ft_handle_null },
	{ "activate", "o", ft_handle_req_activate },
	{ "close", "", ft_handle_null },
	{ "set_rectangle", "oiiii", ft_handle_req_rect },
	{ "destroy", "", ft_handle_null },
	{ "set_fullscreen", "2?o", ft_handle_req_fs },
	{ "unset_fullscreen", "2", ft_handle_null },
};

static const struct wl_message ft_handle_events[] = {
	{ "title", "s", ft_handle_null },
	{ "app_id", "s", ft_handle_null },
	{ "output_enter", "o", ft_handle_ev_out },
	{ "output_leave", "o", ft_handle_ev_out },
	{ "state", "a", ft_handle_null },
	{ "done", "", ft_handle_null },
	{ "closed", "", ft_handle_null },
	{ "parent", "3?o", ft_handle_ev_parent },
};

static const struct wl_interface zwlr_foreign_toplevel_handle_v1_interface = {
	"zwlr_foreign_toplevel_handle_v1", 3,
	10, ft_handle_requests,
	8, ft_handle_events,
};

static void ft_handle_activate(struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_seat *seat)
{
	wl_proxy_marshal_flags((struct wl_proxy *)h, 4, NULL,
			       wl_proxy_get_version((struct wl_proxy *)h), 0, seat);
}

static void ft_handle_close(struct zwlr_foreign_toplevel_handle_v1 *h)
{
	wl_proxy_marshal_flags((struct wl_proxy *)h, 5, NULL,
			       wl_proxy_get_version((struct wl_proxy *)h), 0);
}

static void ft_handle_unset_minimized(struct zwlr_foreign_toplevel_handle_v1 *h)
{
	wl_proxy_marshal_flags((struct wl_proxy *)h, 3, NULL,
			       wl_proxy_get_version((struct wl_proxy *)h), 0);
}

/* ---- State ---- */
#define MAX_WINS 64

typedef struct {
	struct zwlr_foreign_toplevel_handle_v1 *handle;
	char app_id[256];
	char title[256];
	int activated;
	int minimized;
	int closed;
} Win;

static Win g_wins[MAX_WINS];
static int g_nwins = 0;
static struct wl_seat *g_seat = NULL;
static struct zwlr_foreign_toplevel_manager_v1 *g_mgr = NULL;

static void on_title(void *data, struct zwlr_foreign_toplevel_handle_v1 *h, const char *title)
{
	(void)h;
	Win *w = data;
	snprintf(w->title, sizeof w->title, "%s", title ? title : "");
}

static void on_app_id(void *data, struct zwlr_foreign_toplevel_handle_v1 *h, const char *app_id)
{
	(void)h;
	Win *w = data;
	snprintf(w->app_id, sizeof w->app_id, "%s", app_id ? app_id : "");
}

static void on_output_enter(void *data, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_output *o)
{
	(void)data; (void)h; (void)o;
}

static void on_output_leave(void *data, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_output *o)
{
	(void)data; (void)h; (void)o;
}

static void on_state(void *data, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_array *st)
{
	(void)h;
	Win *w = data;
	w->activated = 0;
	w->minimized = 0;
	uint32_t *v;
	wl_array_for_each(v, st) {
		if (*v == TOPLEVEL_STATE_ACTIVATED) w->activated = 1;
		if (*v == TOPLEVEL_STATE_MINIMIZED) w->minimized = 1;
	}
}

static void on_done(void *data, struct zwlr_foreign_toplevel_handle_v1 *h)
{
	(void)data; (void)h;
}

static void on_closed(void *data, struct zwlr_foreign_toplevel_handle_v1 *h)
{
	(void)h;
	Win *w = data;
	w->closed = 1;
}

static void on_parent(void *data, struct zwlr_foreign_toplevel_handle_v1 *h,
		      struct zwlr_foreign_toplevel_handle_v1 *p)
{
	(void)data; (void)h; (void)p;
}

static const struct zwlr_foreign_toplevel_handle_v1_listener handle_listener = {
	.title = on_title,
	.app_id = on_app_id,
	.output_enter = on_output_enter,
	.output_leave = on_output_leave,
	.state = on_state,
	.done = on_done,
	.closed = on_closed,
	.parent = on_parent,
};

static void on_toplevel(void *data, struct zwlr_foreign_toplevel_manager_v1 *mgr,
			struct zwlr_foreign_toplevel_handle_v1 *handle)
{
	(void)data; (void)mgr;
	if (g_nwins >= MAX_WINS) return;
	Win *w = &g_wins[g_nwins++];
	memset(w, 0, sizeof *w);
	w->handle = handle;
	wl_proxy_add_listener((struct wl_proxy *)handle,
			      (void (**)(void))&handle_listener, w);
}

static void on_finished(void *data, struct zwlr_foreign_toplevel_manager_v1 *mgr)
{
	(void)data; (void)mgr;
}

static const struct zwlr_foreign_toplevel_manager_v1_listener mgr_listener = {
	.toplevel = on_toplevel,
	.finished = on_finished,
};

static void on_global(void *data, struct wl_registry *reg, uint32_t name,
		      const char *iface, uint32_t version)
{
	(void)data;
	if (!strcmp(iface, wl_seat_interface.name) && !g_seat) {
		g_seat = wl_registry_bind(reg, name, &wl_seat_interface,
					  version < 5 ? version : 5);
	} else if (!strcmp(iface, zwlr_foreign_toplevel_manager_v1_interface.name) && !g_mgr) {
		uint32_t v = version < 3 ? version : 3;
		g_mgr = wl_registry_bind(reg, name,
					 &zwlr_foreign_toplevel_manager_v1_interface, v);
		wl_proxy_add_listener((struct wl_proxy *)g_mgr,
				      (void (**)(void))&mgr_listener, NULL);
	}
}

static void on_global_remove(void *data, struct wl_registry *reg, uint32_t name)
{
	(void)data; (void)reg; (void)name;
}

static const struct wl_registry_listener reg_listener = {
	.global = on_global,
	.global_remove = on_global_remove,
};

static int strcasestr_hit(const char *hay, const char *needle)
{
	if (!hay || !needle || !*needle) return 0;
	size_t nlen = strlen(needle);
	for (const char *p = hay; *p; p++) {
		size_t i = 0;
		while (i < nlen && p[i] &&
		       tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i]))
			i++;
		if (i == nlen) return 1;
	}
	return 0;
}

static int is_esde(const Win *w)
{
	return strcasestr_hit(w->app_id, "es-de") ||
	       strcasestr_hit(w->title, "emulationstation") ||
	       !strcasecmp(w->title, "es-de");
}

static int find_match(const char *needle)
{
	/* Pass 1: exact app_id or title */
	for (int i = 0; i < g_nwins; i++) {
		if (g_wins[i].closed) continue;
		if (!strcasecmp(g_wins[i].app_id, needle) ||
		    !strcasecmp(g_wins[i].title, needle))
			return i;
	}
	/* Pass 2: substring in app_id */
	for (int i = 0; i < g_nwins; i++) {
		if (g_wins[i].closed) continue;
		if (strcasestr_hit(g_wins[i].app_id, needle))
			return i;
	}
	/* Pass 3: substring in title */
	for (int i = 0; i < g_nwins; i++) {
		if (g_wins[i].closed) continue;
		if (strcasestr_hit(g_wins[i].title, needle))
			return i;
	}
	return -1;
}

int main(int argc, char **argv)
{
	const char *cmd = argc > 1 ? argv[1] : "list";
	struct wl_display *dpy = wl_display_connect(NULL);
	if (!dpy) {
		fprintf(stderr, "rgslide-wl-focus: cannot connect to Wayland display\n");
		return 2;
	}
	struct wl_registry *reg = wl_display_get_registry(dpy);
	wl_registry_add_listener(reg, &reg_listener, NULL);
	wl_display_roundtrip(dpy);
	wl_display_roundtrip(dpy);

	if (!g_mgr || !g_seat) {
		fprintf(stderr, "rgslide-wl-focus: compositor lacks foreign-toplevel-manager or seat\n");
		wl_display_disconnect(dpy);
		return 2;
	}

	int rc = 0;
	if (!strcmp(cmd, "list")) {
		for (int i = 0; i < g_nwins; i++) {
			if (g_wins[i].closed) continue;
			printf("%d\t%d\t%s\t%s\n", i, g_wins[i].activated,
			       g_wins[i].app_id, g_wins[i].title);
		}
	} else if (!strcmp(cmd, "focus") && argc > 2) {
		int idx = find_match(argv[2]);
		if (idx < 0) {
			rc = 1;
		} else {
			if (g_wins[idx].minimized)
				ft_handle_unset_minimized(g_wins[idx].handle);
			ft_handle_activate(g_wins[idx].handle, g_seat);
			wl_display_roundtrip(dpy);
		}
	} else if (!strcmp(cmd, "close") && argc > 2) {
		int idx = find_match(argv[2]);
		if (idx < 0) {
			rc = 1;
		} else {
			ft_handle_close(g_wins[idx].handle);
			wl_display_roundtrip(dpy);
		}
	} else if (!strcmp(cmd, "next")) {
		int cands[MAX_WINS], nc = 0, cur = -1;
		for (int i = 0; i < g_nwins; i++) {
			if (g_wins[i].closed || is_esde(&g_wins[i])) continue;
			if (g_wins[i].activated) cur = nc;
			cands[nc++] = i;
		}
		if (nc < 2) {
			nc = 0; cur = -1;
			for (int i = 0; i < g_nwins; i++) {
				if (g_wins[i].closed) continue;
				if (g_wins[i].activated) cur = nc;
				cands[nc++] = i;
			}
		}
		if (nc == 0) {
			rc = 1;
		} else {
			int pick = cands[(cur + 1) % nc];
			if (g_wins[pick].minimized)
				ft_handle_unset_minimized(g_wins[pick].handle);
			ft_handle_activate(g_wins[pick].handle, g_seat);
			wl_display_roundtrip(dpy);
			printf("%s\t%s\n", g_wins[pick].app_id, g_wins[pick].title);
		}
	} else {
		fprintf(stderr, "Usage: rgslide-wl-focus list|focus <needle>|next|close <needle>\n");
		rc = 2;
	}

	wl_display_disconnect(dpy);
	return rc;
}
