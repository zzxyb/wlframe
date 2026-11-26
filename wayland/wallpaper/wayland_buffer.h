#ifndef WLF_WALLPAPER_WAYLAND_BUFFER_H
#define WLF_WALLPAPER_WAYLAND_BUFFER_H

#include <libavutil/frame.h>
#include <wayland-client.h>
#include "wlf/dmabuf/wlf_dmabuf.h"

struct zwp_linux_dmabuf_v1;

struct wallpaper_surface_size {
	int32_t width;
	int32_t height;
};

struct wallpaper_buffers {
	struct wl_list inflight;
	unsigned int count;
	struct wl_callback *frame_callback;
};

// Returns a render node path owned by the caller, who releases it with av_free().
char *wallpaper_dmabuf_render_node(struct wl_display *display, struct wl_registry *registry,
	uint32_t name, uint32_t version, struct wl_surface *surface);

void wallpaper_buffers_init(struct wallpaper_buffers *buffers);
void wallpaper_buffers_finish(struct wallpaper_buffers *buffers);
int wallpaper_buffer_import(struct wl_display *display, struct zwp_linux_dmabuf_v1 *dmabuf,
	const struct wlf_dmabuf_attributes *attributes, struct wl_buffer **proxy);
void wallpaper_buffer_attach(struct wl_surface *surface, struct wl_buffer *proxy,
	const struct wallpaper_surface_size *destination, int32_t buffer_width, int32_t buffer_height);
int wallpaper_buffer_present(struct wallpaper_buffers *buffers,
	struct wl_display *display, struct zwp_linux_dmabuf_v1 *dmabuf,
	struct wl_surface *surface, const struct wallpaper_surface_size *destination,
	const AVFrame *frame);

#endif
