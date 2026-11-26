#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <libavutil/mem.h>

#include "gbm_image.h"
#include "window.h"

static int show_image(struct wallpaper_window *window, const char *path, const char *device,
	struct wallpaper_gbm_image *image, struct wl_buffer **buffer)
{
	char *node = NULL;
	if (!device) {
		node = wallpaper_dmabuf_render_node(window->display, window->registry,
			window->dmabuf_name, window->dmabuf_version, window->surface);
		if (!node) {
			fprintf(stderr, "No render node from Wayland DMA-BUF feedback. Pass a DRM render node.\n");
			return -ENODEV;
		}
		device = node;
	}

	struct wlf_dmabuf_attributes attributes;
	int ret = wallpaper_gbm_image_load(image, path, device, &attributes);
	av_free(node);
	if (ret < 0) {
		fprintf(stderr, "Failed to load image into a mapped GBM buffer\n");
		return ret;
	}

	ret = wallpaper_buffer_import(window->display, window->dmabuf, &attributes, buffer);
	wlf_dmabuf_attributes_finish(&attributes);
	if (ret < 0) {
		fprintf(stderr, "Wayland DMA-BUF import failed\n");
		return ret;
	}
	if (window->closed || wallpaper_stopped) {
		return 0;
	}
	wallpaper_buffer_attach(window->surface, *buffer, &window->destination,
		attributes.width, attributes.height);
	wl_surface_commit(window->surface);
	window->static_content = true;

	while (!window->closed && !wallpaper_stopped) {
		if (wallpaper_window_wait(window->display, 100) < 0) {
			return -EIO;
		}
	}
	return 0;
}

int main(int argc, char **argv)
{
	const char *program = argv[0];
	if (argc == 2 && !strcmp(argv[1], "--help")) {
		printf("Usage: %s IMAGE [DRM_RENDER_NODE]\n", program);
		return 0;
	}
	if (argc < 2 || argc > 3) {
		fprintf(stderr, "Usage: %s IMAGE [DRM_RENDER_NODE]\n", program);
		return 2;
	}

	wallpaper_handle_signals();
	struct wallpaper_window window = {0};
	struct wallpaper_gbm_image image = {.fd = -1};
	struct wl_buffer *buffer = NULL;
	int ret = wallpaper_window_open(&window);
	if (ret == 0 && !window.closed && !wallpaper_stopped) {
		ret = show_image(&window, argv[1], argv[2], &image, &buffer);
	}
	if (ret < 0) {
		fprintf(stderr, "%s\n", strerror(-ret));
	}
	if (buffer) {
		wl_buffer_destroy(buffer);
	}
	wallpaper_window_finish(&window);
	wallpaper_gbm_image_finish(&image);
	return ret < 0;
}
