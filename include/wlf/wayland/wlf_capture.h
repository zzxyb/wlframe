#ifndef WLF_WAYLAND_CAPTURE_H
#define WLF_WAYLAND_CAPTURE_H

#include <stdbool.h>
#include <stdint.h>
#include <pixman.h>

struct wl_display;
struct wlf_capture;
struct wlf_buffer;
struct wlf_scene_buffer;

enum wlf_capture_kind {
	WLF_CAPTURE_OUTPUT,
	WLF_CAPTURE_TOPLEVEL,
};

enum wlf_capture_mode {
	WLF_CAPTURE_CONTENT,
	WLF_CAPTURE_WITH_CURSOR,
	WLF_CAPTURE_CURSOR_ONLY,
};

struct wlf_capture_source {
	enum wlf_capture_kind kind;
	const char *id; /* wl_output.name (registry number on older servers) or stable toplevel identifier */
	const char *title;
	const char *app_id;
};

struct wlf_capture_cursor {
	bool visible;
	int32_t x, y; /* Hotspot position in transformed source pixels */
	int32_t hotspot_x, hotspot_y; /* Offset in cursor buffer coordinates */
};

struct wlf_capture_frame {
	struct wlf_buffer *buffer;
	const pixman_region32_t *damage; /* Borrowed buffer coordinates, NULL for full refresh */
	uint64_t presentation_ns; /* CLOCK_MONOTONIC */
	uint32_t transform; /* wl_output_transform */
	struct wlf_capture_cursor cursor;
};

struct wlf_capture_listener {
	/* Borrowed until return. Snapshot with wlf_capture_frame_present before
	 * returning, since the compositor may overwrite the same buffer next. */
	void (*frame)(void *data, const struct wlf_capture_frame *frame);
	/* Cursor-only sessions also report movement without a new image. */
	void (*cursor)(void *data, const struct wlf_capture_cursor *cursor);
	/* NULL error means the source or session ended normally. */
	void (*stopped)(void *data, const char *error);
};

/* Display the frame with its Wayland transform applied. The scene node
 * owns the snapshot, so no capture buffer is held between callbacks. */
bool wlf_capture_frame_present(const struct wlf_capture_frame *frame,
	struct wlf_scene_buffer *node);

/* One stream per instance. Performs two initial roundtrips on the default
 * queue. Keep dispatching the display and destroy before disconnecting it.
 * Callbacks are synchronous: do not dispatch recursively or destroy the
 * instance inside them. stop() is allowed from frame and cursor callbacks. */
struct wlf_capture *wlf_capture_create(struct wl_display *display);
void wlf_capture_destroy(struct wlf_capture *capture);
/* Source strings are borrowed for the duration of visit(). */
void wlf_capture_for_each_source(struct wlf_capture *capture,
	void (*visit)(void *data, const struct wlf_capture_source *source), void *data);
bool wlf_capture_start(struct wlf_capture *capture, enum wlf_capture_kind kind,
	const char *id, enum wlf_capture_mode mode,
	const struct wlf_capture_listener *listener, void *data);
/* Pause new frame requests without losing accumulated compositor damage.
 * A request already in flight can still complete. Resume after scene frame_done
 * to limit the capture rate to the preview's refresh rate. */
void wlf_capture_set_paused(struct wlf_capture *capture, bool paused);
void wlf_capture_stop(struct wlf_capture *capture);

#endif
