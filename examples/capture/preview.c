#include "wlf/wayland/wlf_capture.h"
#include "wlf/node/wlf_scene_buffer.h"
#include "wlf/node/wlf_scene_tree.h"
#include "wlf/platform/wayland/backend.h"
#include "wlf/renderer/pixman/renderer.h"
#include "wlf/scene/wlf_scene.h"
#include "wlf/utils/wlf_utils.h"
#include "wlf/window/wayland/xdg_toplevel_window.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct preview {
	struct wlf_backend *backend;
	struct wlf_scene_buffer *node;
	struct wlf_capture *capture;
	struct wlf_listener resize, close, frame_done;
	bool failed, pace_frames;
};

static void print_source(void *data, const struct wlf_capture_source *s) {
	printf("%s\t%s\t%s\t%s\n", s->kind == WLF_CAPTURE_OUTPUT ? "output" : "window",
		s->id, s->app_id, s->title);
}

static void fit(struct preview *p) {
	struct wlf_texture_node *node = &p->node->texture_node;
	if (!node->texture) {
		return;
	}
	int w = node->base.window->state.geometry.width;
	int h = node->base.window->state.geometry.height;
	if (w <= 0 || h <= 0) {
		return;
	}
	int64_t sw = node->texture->width, sh = node->texture->height;
	int dw = w, dh = h;
	if (sw * h > sh * w) {
		dh = sh * w / sw;
	} else {
		dw = sw * h / sh;
	}
	dw = dw > 0 ? dw : 1;
	dh = dh > 0 ? dh : 1;
	if (node->base.state.width != (uint32_t)dw || node->base.state.height != (uint32_t)dh) {
		wlf_scene_buffer_set_dest_size(p->node, dw, dh);
	}
	wlf_scene_node_set_position(&node->base, (w - dw) / 2, (h - dh) / 2);
}

static void resize(struct wlf_listener *listener, void *data) {
	struct preview *p = wlf_container_of(listener, p, resize);
	fit(p);
}

static void close_window(struct wlf_listener *listener, void *data) {
	struct preview *p = wlf_container_of(listener, p, close);
	wlf_backend_quit(p->backend);
}

static void stopped(void *data, const char *error) {
	struct preview *p = data;
	if (error) {
		fprintf(stderr, "%s\n", error);
		p->failed = true;
	}
	wlf_backend_quit(p->backend);
}

static void frame_done(struct wlf_listener *listener, void *data) {
	struct preview *p = wlf_container_of(listener, p, frame_done);
	wlf_capture_set_paused(p->capture, false);
}

static void frame_ready(void *data, const struct wlf_capture_frame *frame) {
	struct preview *p = data;
	if (!wlf_capture_frame_present(frame, p->node)) {
		stopped(p, "Cannot display captured frame");
		return;
	}
	fit(p);
	if (p->pace_frames && p->node->texture_node.base.scene->frame_scheduled) {
		wlf_capture_set_paused(p->capture, true);
	}
}

static void cursor_event(void *data, const struct wlf_capture_cursor *cursor) {
	struct preview *p = data;
	wlf_scene_node_set_enabled(&p->node->texture_node.base, cursor->visible);
}

static const struct wlf_capture_listener listener = {
	.frame = frame_ready, .cursor = cursor_event, .stopped = stopped,
};

static bool preview(struct wlf_backend *backend, struct wlf_capture *capture,
		enum wlf_capture_kind kind, const char *id, enum wlf_capture_mode mode) {
	struct wlf_pixman_renderer *renderer = wlf_pixman_renderer_create_from_backend(backend);
	if (!renderer) {
		return false;
	}
	struct wlf_xdg_toplevel_window *top = wlf_xdg_toplevel_window_create_from_backend(
		backend, mode == WLF_CAPTURE_CURSOR_ONLY ? 256 : 960,
		mode == WLF_CAPTURE_CURSOR_ONLY ? 256 : 540);
	if (!top) {
		wlf_renderer_destroy(&renderer->base);
		return false;
	}
	struct wlf_window *window = &top->base;
	wlf_window_init_renderer(window, &renderer->base);
	wlf_window_set_title(window, "wlframe live preview");
	struct wlf_scene *scene = wlf_scene_create(window);
	struct preview p = {
		// Output sessions already run on the source output clock.
		.pace_frames = kind == WLF_CAPTURE_TOPLEVEL,
		.capture = capture, .frame_done.notify = frame_done,
		.backend = backend, .resize.notify = resize, .close.notify = close_window,
		.node = scene ? wlf_scene_buffer_create(&scene->tree->base, NULL) : NULL,
	};
	if (!p.node || !wlf_capture_start(capture, kind, id, mode, &listener, &p)) {
		fprintf(stderr, "Cannot start preview. Check source ID, capture protocols and pointer availability.\n");
		p.failed = true;
	} else {
		wlf_signal_add(&scene->events.frame_done, &p.frame_done);
		wlf_signal_add(&window->events.close, &p.close);
		wlf_signal_add(&window->events.resize, &p.resize);
		wlf_window_show(window);
		wlf_backend_exe(backend);
		if (wl_display_get_error(wlf_wl_backend_from_backend(backend)->display)) {
			p.failed = true;
		}
		wlf_capture_stop(capture);
		wlf_linked_list_remove(&p.frame_done.link);
		wlf_linked_list_remove(&p.close.link);
		wlf_linked_list_remove(&p.resize.link);
	}
	wlf_window_destroy(window);
	wlf_renderer_destroy(&renderer->base);
	return !p.failed;
}

int main(int argc, char **argv) {
	bool list = argc == 2 && !strcmp(argv[1], "list");
	if (!list && ((argc != 3 && argc != 4) ||
			(strcmp(argv[1], "output") && strcmp(argv[1], "window")) ||
			(argc == 4 && strcmp(argv[3], "--with-cursor") && strcmp(argv[3], "--cursor-only")))) {
		fprintf(stderr, "Usage: %s list\n       %s output|window ID "
			"[--with-cursor|--cursor-only]\n", argv[0], argv[0]);
		return 2;
	}
	struct wlf_backend *backend = wlf_backend_autocreate();
	if (!backend || !wlf_backend_is_wayland(backend)) {
		fprintf(stderr, "A Wayland session is required\n");
		if (backend) {
			wlf_backend_destroy(backend);
		}
		return 1;
	}
	struct wlf_capture *capture = wlf_capture_create(wlf_wl_backend_from_backend(backend)->display);
	bool ok = false;
	if (capture && list) {
		wlf_capture_for_each_source(capture, print_source, NULL);
		ok = true;
	} else if (capture) {
		enum wlf_capture_mode mode = WLF_CAPTURE_CONTENT;
		if (argc == 4) {
			mode = !strcmp(argv[3], "--with-cursor") ?
				WLF_CAPTURE_WITH_CURSOR : WLF_CAPTURE_CURSOR_ONLY;
		}
		ok = preview(backend, capture, !strcmp(argv[1], "output") ?
			WLF_CAPTURE_OUTPUT : WLF_CAPTURE_TOPLEVEL, argv[2], mode);
	}
	wlf_capture_destroy(capture);
	wlf_backend_destroy(backend);
	return ok ? 0 : 1;
}
