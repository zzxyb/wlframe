#include "window.h"

#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <libavutil/common.h>

#include "linux-dmabuf-v1-client-protocol.h"
#include "viewporter-client-protocol.h"
#include "xdg-shell-client-protocol.h"

volatile sig_atomic_t wallpaper_stopped;

static void stop(int signal_number)
{
	(void)signal_number;
	wallpaper_stopped = 1;
}

void wallpaper_handle_signals(void)
{
	signal(SIGINT, stop);
	signal(SIGTERM, stop);
}

/* The v3 binding imports buffers asynchronously. The separate v4 binding
 * queries feedback for device selection. Consume the legacy announcements. */
static void dmabuf_format(void *data, struct zwp_linux_dmabuf_v1 *dmabuf, uint32_t format)
{
	(void)data;
	(void)dmabuf;
	(void)format;
}

static void dmabuf_modifier(void *data, struct zwp_linux_dmabuf_v1 *dmabuf,
	uint32_t format, uint32_t modifier_hi, uint32_t modifier_lo)
{
	(void)data;
	(void)dmabuf;
	(void)format;
	(void)modifier_hi;
	(void)modifier_lo;
}

static const struct zwp_linux_dmabuf_v1_listener dmabuf_listener = {
	.format = dmabuf_format,
	.modifier = dmabuf_modifier,
};

static void global_add(void *data, struct wl_registry *registry,
	uint32_t name, const char *interface, uint32_t version)
{
	struct wallpaper_window *window = data;
	if (!strcmp(interface, wl_compositor_interface.name)) {
		window->compositor = wl_registry_bind(registry, name, &wl_compositor_interface,
			FFMIN(version, WL_SURFACE_DAMAGE_BUFFER_SINCE_VERSION));
	} else if (!strcmp(interface, zwp_linux_dmabuf_v1_interface.name)) {
		window->dmabuf_name = name;
		window->dmabuf_version = version;
		// Version 4 adds feedback validation. Use the legacy import contract.
		window->dmabuf = wl_registry_bind(registry, name, &zwp_linux_dmabuf_v1_interface,
			version < 3 ? version : 3);
		if (window->dmabuf) {
			zwp_linux_dmabuf_v1_add_listener(window->dmabuf, &dmabuf_listener, NULL);
		}
	} else if (!strcmp(interface, xdg_wm_base_interface.name)) {
		window->shell = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
	} else if (!strcmp(interface, wp_viewporter_interface.name)) {
		window->viewporter = wl_registry_bind(registry, name, &wp_viewporter_interface, 1);
	}
}

static void global_remove(void *data, struct wl_registry *registry, uint32_t name)
{
	(void)data;
	(void)registry;
	(void)name;
}

static const struct wl_registry_listener registry_listener = {
	.global = global_add,
	.global_remove = global_remove,
};

static void shell_ping(void *data, struct xdg_wm_base *shell, uint32_t serial)
{
	(void)data;
	xdg_wm_base_pong(shell, serial);
}

static const struct xdg_wm_base_listener shell_listener = {
	.ping = shell_ping,
};

static void surface_configure(void *data, struct xdg_surface *surface, uint32_t serial)
{
	struct wallpaper_window *window = data;
	xdg_surface_ack_configure(surface, serial);
	window->configured = true;
	if (window->static_content) {
		wl_surface_commit(window->surface);
	}
}

static const struct xdg_surface_listener surface_listener = {
	.configure = surface_configure,
};

static void toplevel_configure(void *data, struct xdg_toplevel *toplevel,
	int32_t width, int32_t height, struct wl_array *states)
{
	(void)toplevel;
	(void)states;
	struct wallpaper_window *window = data;
	if (width > 0 && height > 0) {
		window->destination = (struct wallpaper_surface_size){width, height};
		wp_viewport_set_destination(window->viewport, width, height);
	}
}

static void toplevel_close(void *data, struct xdg_toplevel *toplevel)
{
	(void)toplevel;
	struct wallpaper_window *window = data;
	window->closed = true;
}

static const struct xdg_toplevel_listener toplevel_listener = {
	.configure = toplevel_configure,
	.close = toplevel_close,
};


int wallpaper_window_wait(struct wl_display *display, int timeout)
{
	int ret = wl_display_dispatch_pending(display);
	if (ret != 0) {
		return ret;
	}

	struct pollfd fd = {
		.fd = wl_display_get_fd(display),
		.events = POLLIN,
	};
	if (wl_display_flush(display) < 0) {
		if (errno != EAGAIN) {
			return -1;
		}
		fd.events |= POLLOUT;
	}
	ret = poll(&fd, 1, timeout);
	if (ret < 0 && errno == EINTR) {
		return 0;
	}
	if (ret <= 0) {
		return ret;
	}
	if (fd.revents & (POLLIN | POLLHUP | POLLERR)) {
		return wl_display_dispatch(display);
	}
	return fd.revents & POLLNVAL ? -1 : 0;
}

int wallpaper_window_open(struct wallpaper_window *window)
{
	window->display = wl_display_connect(NULL);
	if (!window->display) {
		fprintf(stderr, "Cannot connect to the Wayland display\n");
		return AVERROR(EIO);
	}
	window->registry = wl_display_get_registry(window->display);
	if (!window->registry) {
		return AVERROR(EIO);
	}
	wl_registry_add_listener(window->registry, &registry_listener, window);
	if (wl_display_roundtrip(window->display) < 0) {
		return AVERROR(EIO);
	}
	if (!window->compositor) {
		fprintf(stderr, "Missing Wayland global: wl_compositor\n");
	}
	if (!window->dmabuf) {
		fprintf(stderr, "Missing Wayland global: zwp_linux_dmabuf_v1\n");
	}
	if (!window->compositor || !window->dmabuf) {
		return AVERROR(ENOTSUP);
	}
	window->surface = wl_compositor_create_surface(window->compositor);
	if (!window->surface) {
		return AVERROR(ENOMEM);
	}
	if (!window->shell) {
		fprintf(stderr, "Missing Wayland global: xdg_wm_base\n");
	}
	if (!window->viewporter) {
		fprintf(stderr, "Missing Wayland global: wp_viewporter\n");
	}
	if (!window->shell || !window->viewporter) {
		return AVERROR(ENOTSUP);
	}
	xdg_wm_base_add_listener(window->shell, &shell_listener, window);
	window->viewport = wp_viewporter_get_viewport(window->viewporter, window->surface);
	window->xdg_surface = xdg_wm_base_get_xdg_surface(window->shell, window->surface);
	if (!window->viewport || !window->xdg_surface) {
		return AVERROR(ENOMEM);
	}
	xdg_surface_add_listener(window->xdg_surface, &surface_listener, window);
	window->toplevel = xdg_surface_get_toplevel(window->xdg_surface);
	if (!window->toplevel) {
		return AVERROR(ENOMEM);
	}
	xdg_toplevel_add_listener(window->toplevel, &toplevel_listener, window);
	xdg_toplevel_set_title(window->toplevel, "wlframe DMA-BUF wallpaper preview");
	xdg_toplevel_set_app_id(window->toplevel, "wlframe-wallpaper-test");
	wl_surface_commit(window->surface);

	while (!window->configured && !window->closed && !wallpaper_stopped) {
		if (wallpaper_window_wait(window->display, 100) < 0) {
			return AVERROR(EIO);
		}
	}
	return 0;
}

void wallpaper_window_finish(struct wallpaper_window *window)
{
	if (window->viewport) {
		wp_viewport_destroy(window->viewport);
	}
	if (window->toplevel) {
		xdg_toplevel_destroy(window->toplevel);
	}
	if (window->xdg_surface) {
		xdg_surface_destroy(window->xdg_surface);
	}
	if (window->viewporter) {
		wp_viewporter_destroy(window->viewporter);
	}
	if (window->shell) {
		xdg_wm_base_destroy(window->shell);
	}
	if (window->surface) {
		wl_surface_destroy(window->surface);
	}
	if (window->dmabuf) {
		zwp_linux_dmabuf_v1_destroy(window->dmabuf);
	}
	if (window->compositor) {
		wl_compositor_destroy(window->compositor);
	}
	if (window->registry) {
		wl_registry_destroy(window->registry);
	}
	if (window->display) {
		wl_display_flush(window->display);
		wl_display_disconnect(window->display);
	}
}
