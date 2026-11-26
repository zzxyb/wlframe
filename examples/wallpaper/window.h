#ifndef WLF_WALLPAPER_EXAMPLE_WINDOW_H
#define WLF_WALLPAPER_EXAMPLE_WINDOW_H

#include <signal.h>
#include <stdbool.h>

#include "wayland_buffer.h"

struct wallpaper_window {
	struct wl_display *display;
	struct wl_registry *registry;
	struct wl_compositor *compositor;
	struct zwp_linux_dmabuf_v1 *dmabuf;
	uint32_t dmabuf_name;
	uint32_t dmabuf_version;
	struct wl_surface *surface;
	struct xdg_wm_base *shell;
	struct wp_viewporter *viewporter;
	struct xdg_surface *xdg_surface;
	struct xdg_toplevel *toplevel;
	struct wp_viewport *viewport;
	bool configured;
	bool static_content;
	struct wallpaper_surface_size destination;
	bool closed;
};

extern volatile sig_atomic_t wallpaper_stopped;
void wallpaper_handle_signals(void);
int wallpaper_window_open(struct wallpaper_window *window);
int wallpaper_window_wait(struct wl_display *display, int timeout);
void wallpaper_window_finish(struct wallpaper_window *window);

#endif
