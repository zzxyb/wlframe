#include "wlf/wayland/wlf_capture.h"
#include "wlf/node/wlf_scene_buffer.h"
#include "wlf/math/wlf_frect.h"
#include "wlf/allocator/wl-shm/allocator.h"
#include "wlf/buffer/wl-shm/buffer.h"
#include "wlf/types/wlf_pixel_format.h"

#include "ext-foreign-toplevel-list-v1-client-protocol.h"
#include "ext-image-capture-source-v1-client-protocol.h"
#include "ext-image-copy-capture-v1-client-protocol.h"

#include <drm_fourcc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wayland-client.h>

struct source {
	struct wl_list link;
	struct wlf_capture *owner;
	uint32_t global;
	struct wl_output *output;
	struct ext_foreign_toplevel_handle_v1 *handle;
	char *id, *title, *app_id;
	char *next_title, *next_app_id;
	bool ready;
};

struct constraints {
	uint32_t width, height, format;
};

struct wlf_capture {
	struct wl_registry *registry;
	struct wl_list sources;
	struct wl_shm *shm;
	struct wl_seat *seat;
	struct wl_pointer *pointer;
	struct ext_foreign_toplevel_list_v1 *list;
	struct ext_image_copy_capture_manager_v1 *manager;
	struct ext_output_image_capture_source_manager_v1 *outputs;
	struct ext_foreign_toplevel_image_capture_source_manager_v1 *windows;
	uint32_t seat_id, list_id, manager_id, outputs_id, windows_id, shm_id;

	struct source *active;
	struct ext_image_copy_capture_cursor_session_v1 *cursor;
	struct ext_image_copy_capture_session_v1 *session;
	struct ext_image_copy_capture_frame_v1 *frame;
	struct constraints pending, current;
	struct wlf_wl_shm_buffer *buffer;
	struct wlf_capture_frame info;
	pixman_region32_t damage;
	bool full_damage, paused;
	uint32_t last_transform;
	int32_t next_hotspot_x, next_hotspot_y;
	unsigned retries;
	struct wlf_capture_listener listener;
	void *data;
};

void wlf_capture_stop(struct wlf_capture *c) {
	if (!c || !c->active) {
		return;
	}
	if (c->frame) {
		ext_image_copy_capture_frame_v1_destroy(c->frame);
	}
	if (c->session) {
		ext_image_copy_capture_session_v1_destroy(c->session);
	}
	if (c->cursor) {
		ext_image_copy_capture_cursor_session_v1_destroy(c->cursor);
	}
	if (c->buffer) {
		wlf_buffer_drop(&c->buffer->base);
	}
	c->active = NULL;
	c->paused = false;
	c->frame = NULL;
	c->session = NULL;
	c->cursor = NULL;
	c->buffer = NULL;
	c->pending = c->current = (struct constraints){0};
	c->info = (struct wlf_capture_frame){0};
	c->next_hotspot_x = c->next_hotspot_y = 0;
	c->retries = 0;
}

static void finish(struct wlf_capture *c, const char *error) {
	wlf_capture_stop(c);
	if (c->listener.stopped) {
		c->listener.stopped(c->data, error);
	}
}

static void remove_source(struct source *s) {
	wl_list_remove(&s->link);
	if (s->owner->active == s) {
		finish(s->owner, NULL);
	}
	if (s->handle) {
		ext_foreign_toplevel_handle_v1_destroy(s->handle);
	}
	if (s->output) {
		if (wl_output_get_version(s->output) >= WL_OUTPUT_RELEASE_SINCE_VERSION) {
			wl_output_release(s->output);
		} else {
			wl_output_destroy(s->output);
		}
	}
	free(s->id);
	free(s->title);
	free(s->app_id);
	free(s->next_title);
	free(s->next_app_id);
	free(s);
}

static struct source *add_source(struct wlf_capture *c) {
	struct source *s = calloc(1, sizeof(*s));
	if (s) {
		s->owner = c;
		wl_list_insert(c->sources.prev, &s->link);
	}
	return s;
}

static void replace(char **dst, const char *value) {
	char *copy = strdup(value);
	if (copy) {
		free(*dst);
		*dst = copy;
	}
}

typedef struct ext_foreign_toplevel_handle_v1 Handle;

static void closed(void *data, Handle *handle) {
	remove_source(data);
}

static void title(void *data, Handle *handle, const char *value) {
	struct source *s = data;
	replace(&s->next_title, value);
}

static void app_id(void *data, Handle *handle, const char *value) {
	struct source *s = data;
	replace(&s->next_app_id, value);
}

static void identifier(void *data, Handle *handle, const char *value) {
	struct source *s = data;
	replace(&s->id, value);
}

static void handle_done(void *data, Handle *handle) {
	struct source *s = data;
	if (s->next_title) {
		free(s->title);
		s->title = s->next_title;
		s->next_title = NULL;
	}
	if (s->next_app_id) {
		free(s->app_id);
		s->app_id = s->next_app_id;
		s->next_app_id = NULL;
	}
	s->ready = s->id != NULL;
}

static const struct ext_foreign_toplevel_handle_v1_listener handle_listener = {
	.closed = closed, .done = handle_done, .title = title,
	.app_id = app_id, .identifier = identifier,
};

static void toplevel(void *data, struct ext_foreign_toplevel_list_v1 *list,
		Handle *handle) {
	struct source *s = add_source(data);
	if (!s) {
		ext_foreign_toplevel_handle_v1_destroy(handle);
		return;
	}
	s->handle = handle;
	ext_foreign_toplevel_handle_v1_add_listener(handle, &handle_listener, s);
}

static void finished(void *data, struct ext_foreign_toplevel_list_v1 *list) {
	struct wlf_capture *c = data;
	ext_foreign_toplevel_list_v1_destroy(list);
	c->list = NULL;
}

static const struct ext_foreign_toplevel_list_v1_listener list_listener = {
	.toplevel = toplevel, .finished = finished,
};

static void output_name(void *data, struct wl_output *output, const char *name) {
	struct source *s = data;
	replace(&s->id, name);
}

static void output_description(void *data, struct wl_output *output, const char *desc) {
	struct source *s = data;
	replace(&s->title, desc);
}

static void output_done(void *data, struct wl_output *output) {
	struct source *s = data;
	s->ready = s->id != NULL;
}

static void geometry(void *data, struct wl_output *output, int32_t x, int32_t y,
		int32_t w, int32_t h, int32_t subpixel, const char *make,
		const char *model, int32_t transform) {}
static void mode(void *data, struct wl_output *output, uint32_t flags,
		int32_t w, int32_t h, int32_t refresh) {}
static void scale(void *data, struct wl_output *output, int32_t factor) {}

static const struct wl_output_listener output_listener = {
	.geometry = geometry, .mode = mode, .scale = scale, .done = output_done,
	.name = output_name, .description = output_description,
};

static void capabilities(void *data, struct wl_seat *seat, uint32_t caps) {
	struct wlf_capture *c = data;
	if (caps & WL_SEAT_CAPABILITY_POINTER) {
		if (!c->pointer) {
			c->pointer = wl_seat_get_pointer(seat);
		}
	} else if (c->pointer) {
		if (c->cursor) {
			finish(c, NULL);
		}
		wl_pointer_release(c->pointer);
		c->pointer = NULL;
	}
}

static void seat_name(void *data, struct wl_seat *seat, const char *name) {}

static const struct wl_seat_listener seat_listener = {
	.capabilities = capabilities, .name = seat_name,
};

static void global(void *data, struct wl_registry *r, uint32_t id,
		const char *name, uint32_t version) {
	struct wlf_capture *c = data;
	if (strcmp(name, "wl_output") == 0) {
		struct source *s = add_source(c);
		if (!s) {
			return;
		}
		s->global = id;
		char number[16];
		snprintf(number, sizeof(number), "%u", id);
		s->id = strdup(number);
		s->output = wl_registry_bind(r, id, &wl_output_interface, version < 4 ? version : 4);
		if (!s->output) {
			remove_source(s);
			return;
		}
		s->ready = version == 1 && s->id;
		wl_output_add_listener(s->output, &output_listener, s);
	} else if (!c->seat && version >= 5 && strcmp(name, "wl_seat") == 0) {
		c->seat_id = id;
		c->seat = wl_registry_bind(r, id, &wl_seat_interface, 5);
		if (c->seat) {
			wl_seat_add_listener(c->seat, &seat_listener, c);
		}
	} else if (!c->list && strcmp(name, "ext_foreign_toplevel_list_v1") == 0) {
		c->list_id = id;
		c->list = wl_registry_bind(r, id, &ext_foreign_toplevel_list_v1_interface, 1);
		if (c->list) {
			ext_foreign_toplevel_list_v1_add_listener(c->list, &list_listener, c);
		}
	} else if (!c->shm && strcmp(name, "wl_shm") == 0) {
		c->shm_id = id;
		c->shm = wl_registry_bind(r, id, &wl_shm_interface, 1);
	} else if (!c->manager && strcmp(name, "ext_image_copy_capture_manager_v1") == 0) {
		c->manager_id = id;
		c->manager = wl_registry_bind(r, id, &ext_image_copy_capture_manager_v1_interface, 1);
	} else if (!c->outputs && strcmp(name, "ext_output_image_capture_source_manager_v1") == 0) {
		c->outputs_id = id;
		c->outputs = wl_registry_bind(r, id, &ext_output_image_capture_source_manager_v1_interface, 1);
	} else if (!c->windows && strcmp(name, "ext_foreign_toplevel_image_capture_source_manager_v1") == 0) {
		c->windows_id = id;
		c->windows = wl_registry_bind(r, id,
			&ext_foreign_toplevel_image_capture_source_manager_v1_interface, 1);
	}
}

static void global_remove(void *data, struct wl_registry *r, uint32_t id) {
	struct wlf_capture *c = data;
	struct source *s, *tmp;
	wl_list_for_each_safe(s, tmp, &c->sources, link) {
		if (s->output && s->global == id) {
			remove_source(s);
		}
	}
	if (id == c->seat_id && c->seat) {
		capabilities(c, c->seat, 0);
		wl_seat_release(c->seat);
		c->seat = NULL;
	} else if (id == c->shm_id && c->shm) {
		if (c->active) {
			finish(c, "wl_shm removed");
		}
		wl_shm_destroy(c->shm);
		c->shm = NULL;
	} else if (id == c->manager_id && c->manager) {
		ext_image_copy_capture_manager_v1_destroy(c->manager);
		c->manager = NULL;
	} else if (id == c->outputs_id && c->outputs) {
		ext_output_image_capture_source_manager_v1_destroy(c->outputs);
		c->outputs = NULL;
	} else if (id == c->windows_id && c->windows) {
		ext_foreign_toplevel_image_capture_source_manager_v1_destroy(c->windows);
		c->windows = NULL;
	} else if (id == c->list_id && c->list) {
		ext_foreign_toplevel_list_v1_stop(c->list);
	}
}

static const struct wl_registry_listener registry_listener = {
	.global = global, .global_remove = global_remove,
};

struct wlf_capture *wlf_capture_create(struct wl_display *display) {
	struct wlf_capture *c = display ? calloc(1, sizeof(*c)) : NULL;
	if (!c) {
		return NULL;
	}
	pixman_region32_init(&c->damage);
	wl_list_init(&c->sources);
	c->registry = wl_display_get_registry(display);
	if (!c->registry || wl_registry_add_listener(c->registry, &registry_listener, c) < 0 ||
			wl_display_roundtrip(display) < 0 || wl_display_roundtrip(display) < 0) {
		wlf_capture_destroy(c);
		return NULL;
	}
	return c;
}

void wlf_capture_destroy(struct wlf_capture *c) {
	if (!c) {
		return;
	}
	wlf_capture_stop(c);
	if (c->list) {
		ext_foreign_toplevel_list_v1_stop(c->list);
	}
	struct source *s, *tmp;
	wl_list_for_each_safe(s, tmp, &c->sources, link) {
		remove_source(s);
	}
	if (c->list) {
		ext_foreign_toplevel_list_v1_destroy(c->list);
	}
	if (c->pointer) {
		wl_pointer_release(c->pointer);
	}
	if (c->seat) {
		wl_seat_release(c->seat);
	}
	if (c->shm) {
		wl_shm_destroy(c->shm);
	}
	if (c->manager) {
		ext_image_copy_capture_manager_v1_destroy(c->manager);
	}
	if (c->outputs) {
		ext_output_image_capture_source_manager_v1_destroy(c->outputs);
	}
	if (c->windows) {
		ext_foreign_toplevel_image_capture_source_manager_v1_destroy(c->windows);
	}
	if (c->registry) {
		wl_registry_destroy(c->registry);
	}
	pixman_region32_fini(&c->damage);
	free(c);
}

void wlf_capture_for_each_source(struct wlf_capture *c,
		void (*visit)(void *, const struct wlf_capture_source *), void *data) {
	struct source *s;
	wl_list_for_each(s, &c->sources, link) {
		if (!s->ready) {
			continue;
		}
		struct wlf_capture_source info = {
			.kind = s->output ? WLF_CAPTURE_OUTPUT : WLF_CAPTURE_TOPLEVEL,
			.id = s->id, .title = s->title ? s->title : "",
			.app_id = s->app_id ? s->app_id : "",
		};
		visit(data, &info);
	}
}

typedef struct ext_image_copy_capture_session_v1 Session;
typedef struct ext_image_copy_capture_frame_v1 Frame;
typedef struct ext_image_copy_capture_cursor_session_v1 Cursor;

static void request_frame(struct wlf_capture *c);

static void transform(void *data, Frame *frame, uint32_t value) {
	struct wlf_capture *c = data;
	c->info.transform = value;
}

static void damage(void *data, Frame *frame, int32_t x, int32_t y,
		int32_t width, int32_t height) {
	struct wlf_capture *c = data;
	if (width > 0 && height > 0 && !c->full_damage) {
		int64_t x2 = (int64_t)x + width, y2 = (int64_t)y + height;
		if (x < 0) x = 0;
		if (y < 0) y = 0;
		if (x2 > c->buffer->base.width) x2 = c->buffer->base.width;
		if (y2 > c->buffer->base.height) y2 = c->buffer->base.height;
		if (x2 > x && y2 > y && !pixman_region32_union_rect(&c->damage,
				&c->damage, x, y, x2 - x, y2 - y)) {
			c->full_damage = true;
		}
	}
}

static void presentation(void *data, Frame *frame, uint32_t hi, uint32_t lo,
		uint32_t nsec) {
	struct wlf_capture *c = data;
	c->info.presentation_ns = (((uint64_t)hi << 32) | lo) * 1000000000 + nsec;
}

static void ready(void *data, Frame *frame) {
	struct wlf_capture *c = data;
	ext_image_copy_capture_frame_v1_destroy(frame);
	c->frame = NULL;
	c->retries = 0;
	c->info.buffer = &c->buffer->base;
	c->info.damage = c->full_damage || c->last_transform != c->info.transform ?
		NULL : &c->damage;
	c->last_transform = c->info.transform;
	c->info.cursor.hotspot_x = c->next_hotspot_x;
	c->info.cursor.hotspot_y = c->next_hotspot_y;
	c->listener.frame(c->data, &c->info);
	request_frame(c);
}

static void failed(void *data, Frame *frame, uint32_t reason) {
	struct wlf_capture *c = data;
	ext_image_copy_capture_frame_v1_destroy(frame);
	c->frame = NULL;
	if (reason == EXT_IMAGE_COPY_CAPTURE_FRAME_V1_FAILURE_REASON_STOPPED) {
		finish(c, NULL);
	} else if (++c->retries > 3) {
		finish(c, "capture failed repeatedly");
	} else {
		wlf_buffer_drop(&c->buffer->base);
		c->buffer = NULL;
		request_frame(c);
	}
}

static const struct ext_image_copy_capture_frame_v1_listener frame_listener = {
	.transform = transform, .damage = damage, .presentation_time = presentation,
	.ready = ready, .failed = failed,
};

static void request_frame(struct wlf_capture *c) {
	if (c->paused || !c->session || c->frame || !c->current.width || !c->current.height) {
		return;
	}
	struct constraints *v = &c->current;
	if (c->buffer && (c->buffer->base.width != v->width ||
			c->buffer->base.height != v->height || c->buffer->shm.format != v->format)) {
		wlf_buffer_drop(&c->buffer->base);
		c->buffer = NULL;
	}
	pixman_region32_clear(&c->damage);
	c->full_damage = !c->buffer;
	if (!c->buffer) {
		struct wlf_wl_shm_allocator alloc = { .wl_shm = c->shm };
		c->buffer = wlf_wl_shm_buffer_create(&alloc, v->width, v->height, v->format);
		if (!c->buffer) {
			finish(c, "cannot allocate capture buffer");
			return;
		}
	}
	c->frame = ext_image_copy_capture_session_v1_create_frame(c->session);
	if (!c->frame) {
		finish(c, "cannot create capture frame");
		return;
	}
	ext_image_copy_capture_frame_v1_add_listener(c->frame, &frame_listener, c);
	ext_image_copy_capture_frame_v1_attach_buffer(c->frame, c->buffer->wl_buffer);
	// This buffer is never written by the client. Once initialized, only
	// the compositor's own damage needs to be copied on subsequent frames.
	if (c->full_damage) {
		ext_image_copy_capture_frame_v1_damage_buffer(c->frame, 0, 0, v->width, v->height);
	}
	ext_image_copy_capture_frame_v1_capture(c->frame);
}

void wlf_capture_set_paused(struct wlf_capture *c, bool paused) {
	if (c && c->active && c->paused != paused) {
		c->paused = paused;
		if (!paused) {
			request_frame(c);
		}
	}
}

static void buffer_size(void *data, Session *session, uint32_t w, uint32_t h) {
	struct wlf_capture *c = data;
	c->pending.width = w;
	c->pending.height = h;
}

static void shm_format(void *data, Session *session, uint32_t format) {
	struct wlf_capture *c = data;
	uint32_t fmt = convert_wl_shm_format_to_wlf(format);
	if (fmt == DRM_FORMAT_ARGB8888 || fmt == DRM_FORMAT_ABGR8888 ||
			(!c->pending.format && (fmt == DRM_FORMAT_XRGB8888 || fmt == DRM_FORMAT_XBGR8888))) {
		c->pending.format = fmt;
	}
}

static void dmabuf_device(void *data, Session *session, struct wl_array *device) {}
static void dmabuf_format(void *data, Session *session, uint32_t format,
		struct wl_array *modifiers) {}

static void done(void *data, Session *session) {
	struct wlf_capture *c = data;
	c->current = c->pending;
	c->pending = (struct constraints){0};
	if (c->cursor && (!c->current.width || !c->current.height)) {
		// The compositor may not have a cursor image until the pointer enters.
		return;
	}
	if (!c->current.format) {
		finish(c, "no supported 32-bit SHM capture format");
	} else if (!c->current.width || !c->current.height ||
			c->current.width > INT32_MAX / 4 ||
			c->current.height > INT32_MAX / (4 * c->current.width)) {
		finish(c, "invalid capture dimensions");
	} else if (!c->frame) {
		request_frame(c);
	}
}

static void stopped(void *data, Session *session) {
	finish(data, NULL);
}

static const struct ext_image_copy_capture_session_v1_listener session_listener = {
	.buffer_size = buffer_size, .shm_format = shm_format,
	.dmabuf_device = dmabuf_device, .dmabuf_format = dmabuf_format,
	.done = done, .stopped = stopped,
};

static void notify_cursor(struct wlf_capture *c) {
	if (c->listener.cursor) {
		c->listener.cursor(c->data, &c->info.cursor);
	}
}

static void enter(void *data, Cursor *cursor) {
	struct wlf_capture *c = data;
	c->info.cursor.visible = true;
	notify_cursor(c);
}

static void leave(void *data, Cursor *cursor) {
	struct wlf_capture *c = data;
	c->info.cursor.visible = false;
	notify_cursor(c);
}

static void position(void *data, Cursor *cursor, int32_t x, int32_t y) {
	struct wlf_capture *c = data;
	c->info.cursor.x = x;
	c->info.cursor.y = y;
	notify_cursor(c);
}

static void hotspot(void *data, Cursor *cursor, int32_t x, int32_t y) {
	struct wlf_capture *c = data;
	c->next_hotspot_x = x;
	c->next_hotspot_y = y;
}

static const struct ext_image_copy_capture_cursor_session_v1_listener cursor_listener = {
	.enter = enter, .leave = leave, .position = position, .hotspot = hotspot,
};

bool wlf_capture_start(struct wlf_capture *c, enum wlf_capture_kind kind,
		const char *id, enum wlf_capture_mode mode,
		const struct wlf_capture_listener *listener, void *data) {
	if (!c || c->active || !id || !listener || !listener->frame ||
			!c->shm || !c->manager || (unsigned)mode > WLF_CAPTURE_CURSOR_ONLY ||
			(mode == WLF_CAPTURE_CURSOR_ONLY && !c->pointer)) {
		return false;
	}
	struct ext_image_capture_source_v1 *src = NULL;
	struct source *s;
	wl_list_for_each(s, &c->sources, link) {
		if (!s->ready || strcmp(id, s->id) != 0) {
			continue;
		}
		if (kind == WLF_CAPTURE_OUTPUT && s->output && c->outputs) {
			src = ext_output_image_capture_source_manager_v1_create_source(c->outputs, s->output);
			break;
		}
		if (kind == WLF_CAPTURE_TOPLEVEL && s->handle && c->windows) {
			src = ext_foreign_toplevel_image_capture_source_manager_v1_create_source(
				c->windows, s->handle);
			break;
		}
	}
	if (!src) {
		return false;
	}
	c->active = s;
	c->listener = *listener;
	c->data = data;
	if (mode == WLF_CAPTURE_CURSOR_ONLY) {
		c->cursor = ext_image_copy_capture_manager_v1_create_pointer_cursor_session(
			c->manager, src, c->pointer);
		if (c->cursor) {
			ext_image_copy_capture_cursor_session_v1_add_listener(c->cursor, &cursor_listener, c);
			c->session = ext_image_copy_capture_cursor_session_v1_get_capture_session(c->cursor);
		}
	} else {
		uint32_t options = mode == WLF_CAPTURE_WITH_CURSOR ?
			EXT_IMAGE_COPY_CAPTURE_MANAGER_V1_OPTIONS_PAINT_CURSORS : 0;
		c->session = ext_image_copy_capture_manager_v1_create_session(c->manager, src, options);
	}
	ext_image_capture_source_v1_destroy(src);
	if (!c->session) {
		wlf_capture_stop(c);
		return false;
	}
	ext_image_copy_capture_session_v1_add_listener(c->session, &session_listener, c);
	return true;
}

bool wlf_capture_frame_present(const struct wlf_capture_frame *f,
		struct wlf_scene_buffer *node) {
	if (!f || !f->buffer || !node || f->transform > WL_OUTPUT_TRANSFORM_FLIPPED_270) {
		return false;
	}
	if (f->transform == WL_OUTPUT_TRANSFORM_NORMAL) {
		return wlf_scene_buffer_set_buffer_with_damage(node, f->buffer, f->damage);
	}

	// All negotiated SHM formats are packed 32-bit pixels. Walk the input
	// with signed steps so the inner loop also works for reflected outputs.
	if (!wlf_buffer_is_wl_shm(f->buffer) || f->buffer->accessing_data_ptr) {
		return false;
	}
	struct wlf_wl_shm_buffer *src = wlf_wl_shm_buffer_from_buffer(f->buffer);
	ptrdiff_t w = f->buffer->width, h = f->buffer->height;
	if (src->shm.stride != w * 4 || src->size != (size_t)w * h * 4) {
		return false;
	}
	struct walk {
		ptrdiff_t origin, dx, dy;
	} walks[] = {
		[WL_OUTPUT_TRANSFORM_90] = { (h - 1) * w, -w, 1 },
		[WL_OUTPUT_TRANSFORM_180] = { h * w - 1, -1, -w },
		[WL_OUTPUT_TRANSFORM_270] = { w - 1, w, -1 },
		[WL_OUTPUT_TRANSFORM_FLIPPED] = { w - 1, -1, w },
		[WL_OUTPUT_TRANSFORM_FLIPPED_90] = { 0, w, 1 },
		[WL_OUTPUT_TRANSFORM_FLIPPED_180] = { (h - 1) * w, 1, -w },
		[WL_OUTPUT_TRANSFORM_FLIPPED_270] = { h * w - 1, -w, -1 },
	};
	struct walk step = walks[f->transform];
	ptrdiff_t width = f->transform & 1 ? h : w;
	ptrdiff_t height = f->transform & 1 ? w : h;
	uint32_t *pixels = malloc(src->size);
	if (!pixels) {
		return false;
	}
	const uint32_t *input = src->data;
	for (ptrdiff_t y = 0; y < height; y++) {
		ptrdiff_t i = step.origin + y * step.dy;
		for (ptrdiff_t x = 0; x < width; x++, i += step.dx) {
			pixels[y * width + x] = input[i];
		}
	}
	struct wlf_readonly_data_buffer *tmp = wlf_readonly_data_buffer_create(
		src->shm.format, width * 4, width, height, pixels);
	pixman_region32_t transformed;
	pixman_region32_init(&transformed);
	if (f->damage) {
		int count;
		const pixman_box32_t *boxes = pixman_region32_rectangles(f->damage, &count);
		for (int i = 0; i < count; i++) {
			const pixman_box32_t *r = &boxes[i];
			struct wlf_frect box = {
				.x = r->x1, .y = r->y1, .width = r->x2 - r->x1, .height = r->y2 - r->y1,
			};
			wlf_frect_transform(&box, &box, f->transform, w, h);
			pixman_region32_union_rect(&transformed, &transformed,
				box.x, box.y, box.width, box.height);
		}
	}
	bool ok = tmp && wlf_scene_buffer_set_buffer_with_damage(node, &tmp->base,
		f->damage ? &transformed : NULL);
	pixman_region32_fini(&transformed);
	if (tmp) {
		wlf_readonly_data_buffer_drop(tmp);
	}
	free(pixels);
	return ok;
}
