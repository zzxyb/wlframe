#include "wlf/platform/wlf_backend.h"
#include "wlf/renderer/wlf_renderer.h"
#include "wlf/node/wlf_rect_node.h"
#include "wlf/node/wlf_scene_border.h"
#include "wlf/node/wlf_scene_blur.h"
#include "wlf/node/wlf_scene_shadow.h"
#include "wlf/scene/wlf_scene.h"
#include "wlf/node/wlf_scene_tree.h"
#include "wlf/node/wlf_text_node.h"
#include "wlf/node/wlf_texture_node.h"
#include "wlf/node/wlf_rect_shape_node.h"
#include "wlf/node/wlf_circle_node.h"
#include "wlf/node/wlf_ellipse_node.h"
#include "wlf/node/wlf_event_node.h"
#include "wlf/node/wlf_line_node.h"
#include "wlf/node/wlf_poly_node.h"
#include "wlf/node/wlf_path_node.h"
#include "wlf/image/wlf_image.h"
#include "wlf/utils/wlf_log.h"
#include "wlf/window/wayland/xdg_toplevel_window.h"
#include "wlf/platform/xcb/backend.h"
#include "wlf/window/xcb/window.h"
#include "wlf/window/wlf_window.h"
#include "wlf/utils/wlf_utils.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

enum {
	MAX_RADIUS = 72,
	SHADOW_MARGIN = 24,
	SHADOW_INSET = 2,
};

struct render_state {
	struct wlf_rect_node *rect;
	struct wlf_scene_border *border;
	struct wlf_scene_shadow *shadow;
	struct wlf_scene_shadow_cache *shadow_cache[MAX_RADIUS + 1];
	struct wlf_listener frame_done;
	int radius_frame;
	struct wlf_text_node *text;
	struct wlf_texture_node *image;
	struct wlf_rect_shape_node *rounded_rect;
	struct wlf_circle_node *circle;
	struct wlf_ellipse_node *ellipse;
	struct wlf_line_node *line;
	struct wlf_poly_node *poly;
	struct wlf_path_node *path;
	struct {
		struct wlf_scene_tree *tree;
		struct wlf_rect_node *background;
		struct wlf_event_node *event_node;
		struct wlf_listener pointer_enter;
		struct wlf_listener pointer_leave;
		struct wlf_listener touch_down;
		struct wlf_listener touch_up;
		struct wlf_listener touch_cancel;
		uint32_t active_touches;
	} event_test;
};

static bool update_rect_radii(struct render_state *render) {
	/* The fill, inward border and shadow share the same outer contour. */
	int radius = abs(render->radius_frame - MAX_RADIUS);
	float scale = (float)radius / MAX_RADIUS;
	const float radii[] = {12.0f * scale, 32.0f * scale, 48.0f * scale, radius};

	/* Reuse each texture when the animation reverses direction. */
	if (!render->shadow_cache[radius]) {
		const struct wlf_scene_shadow_margins *m = &render->shadow->margins;
		const struct wlf_scene_shadow_slices slices = {
			.left = m->left, .right = m->right, .top = m->top, .bottom = m->bottom,
		};
		struct wlf_color color = wlf_color_from_rgba8(0, 0, 0, 192);
		render->shadow_cache[radius] = wlf_scene_shadow_cache_create_rounded_corners(
			render->rect->base.scene->window->state.renderer, &slices,
			MAX_RADIUS, radii, SHADOW_INSET, &color);
		if (!render->shadow_cache[radius]) {
			wlf_log(WLF_ERROR, "Failed to create rounded shadow texture");
			return false;
		}
	}

	wlf_rect_node_set_top_left_radius(render->rect, radii[0]);
	wlf_rect_node_set_top_right_radius(render->rect, radii[1]);
	wlf_rect_node_set_bottom_left_radius(render->rect, radii[2]);
	wlf_rect_node_set_bottom_right_radius(render->rect, radii[3]);
	wlf_scene_border_set_top_left_radius(render->border, radii[0]);
	wlf_scene_border_set_top_right_radius(render->border, radii[1]);
	wlf_scene_border_set_bottom_left_radius(render->border, radii[2]);
	wlf_scene_border_set_bottom_right_radius(render->border, radii[3]);
	wlf_scene_shadow_set_corner_radius(render->shadow,
		radii[0], radii[1], radii[2], radii[3]);
	wlf_scene_shadow_set_cache(render->shadow, render->shadow_cache[radius]);
	return true;
}

static void handle_frame_done(struct wlf_listener *listener, void *data) {
	WLF_UNUSED(data);
	struct render_state *render = wlf_container_of(listener, render, frame_done);
	render->radius_frame = (render->radius_frame + 1) % (2 * MAX_RADIUS);
	if (!update_rect_radii(render)) {
		return;
	}
	wlf_window_schedule_frame(render->rect->base.scene->window);
}

static void set_event_test_color(struct render_state *render,
		struct wlf_color color) {
	wlf_rect_node_set_color(render->event_test.background, &color);
}

static void update_event_test_color(struct render_state *render) {
	bool active = render->event_test.event_node->pointer_inside ||
		render->event_test.active_touches > 0;
	/* Exercise transitions between square and rounded opaque corners. */
	struct wlf_rect_node *background = render->event_test.background;
	float radius = active ? 29.0f : 0.0f;
	wlf_rect_node_set_top_left_radius(background, radius);
	wlf_rect_node_set_top_right_radius(background, radius);
	wlf_rect_node_set_bottom_left_radius(background, radius);
	wlf_rect_node_set_bottom_right_radius(background, radius);
	set_event_test_color(render, active ?
		wlf_color_from_rgb8(55, 145, 245) :
		wlf_color_from_rgb8(70, 75, 88));
}

static void handle_event_test_enter(struct wlf_listener *listener, void *data) {
	WLF_UNUSED(data);
	struct render_state *render = wlf_container_of(listener, render,
		event_test.pointer_enter);
	update_event_test_color(render);
}

static void handle_event_test_leave(struct wlf_listener *listener, void *data) {
	WLF_UNUSED(data);
	struct render_state *render = wlf_container_of(listener, render,
		event_test.pointer_leave);
	update_event_test_color(render);
}

static void handle_event_test_touch_down(struct wlf_listener *listener,
		void *data) {
	WLF_UNUSED(data);
	struct render_state *render = wlf_container_of(listener, render,
		event_test.touch_down);
	render->event_test.active_touches++;
	update_event_test_color(render);
}

static void handle_event_test_touch_up(struct wlf_listener *listener,
		void *data) {
	WLF_UNUSED(data);
	struct render_state *render = wlf_container_of(listener, render,
		event_test.touch_up);
	if (render->event_test.active_touches > 0) {
		render->event_test.active_touches--;
	}
	update_event_test_color(render);
}

static void handle_event_test_touch_cancel(struct wlf_listener *listener,
		void *data) {
	WLF_UNUSED(data);
	struct render_state *render = wlf_container_of(listener, render,
		event_test.touch_cancel);
	render->event_test.active_touches = 0;
	update_event_test_color(render);
}

static bool create_event_node_test(struct render_state *render,
		struct wlf_scene_tree *parent) {
	render->event_test.tree = wlf_scene_tree_create(&parent->base);
	if (render->event_test.tree == NULL) {
		return false;
	}
	wlf_scene_node_set_position(&render->event_test.tree->base, 365, 405);
	struct wlf_color color = wlf_color_from_rgb8(70, 75, 88);
	render->event_test.background = wlf_rect_node_create(
		&render->event_test.tree->base, 0, 0, 330, 58, &color);
	render->event_test.event_node = wlf_event_node_create(
		&render->event_test.tree->base, 0, 0, 330, 58);
	if (render->event_test.background == NULL ||
			render->event_test.event_node == NULL) {
		return false;
	}
	render->event_test.pointer_enter.notify = handle_event_test_enter;
	render->event_test.pointer_leave.notify = handle_event_test_leave;
	render->event_test.touch_down.notify = handle_event_test_touch_down;
	render->event_test.touch_up.notify = handle_event_test_touch_up;
	render->event_test.touch_cancel.notify = handle_event_test_touch_cancel;
	wlf_signal_add(&render->event_test.event_node->events.pointer_enter,
		&render->event_test.pointer_enter);
	wlf_signal_add(&render->event_test.event_node->events.pointer_leave,
		&render->event_test.pointer_leave);
	wlf_signal_add(&render->event_test.event_node->events.touch_down,
		&render->event_test.touch_down);
	wlf_signal_add(&render->event_test.event_node->events.touch_up,
		&render->event_test.touch_up);
	wlf_signal_add(&render->event_test.event_node->events.touch_cancel,
		&render->event_test.touch_cancel);
	return true;
}

static void finish_event_node_test(struct render_state *render) {
	if (render->event_test.event_node == NULL) {
		return;
	}
	wlf_linked_list_remove(&render->event_test.touch_cancel.link);
	wlf_linked_list_remove(&render->event_test.touch_up.link);
	wlf_linked_list_remove(&render->event_test.touch_down.link);
	wlf_linked_list_remove(&render->event_test.pointer_leave.link);
	wlf_linked_list_remove(&render->event_test.pointer_enter.link);
}

static void set_shape_style(struct wlf_shape_state *state,
		struct wlf_color fill, struct wlf_color stroke, float stroke_width) {
	state->fill_color = fill;
	state->stroke_color = stroke;
	state->stroke_width = stroke_width;
	state->has_fill = true;
	state->has_stroke = stroke_width > 0;
}

int main(int argc, char *argv[]) {
	const char *image_path = argc > 1 ? argv[1] : WLF_WINDOW_TEST_IMAGE;

	wlf_log_init(WLF_DEBUG, NULL);
	struct wlf_backend *backend = wlf_backend_autocreate();
	if (backend == NULL) {
		wlf_log(WLF_ERROR, "Failed to auto-create backend");
		return EXIT_FAILURE;
	}

	struct wlf_renderer *renderer = wlf_renderer_autocreate(backend);
	if (renderer == NULL) {
		wlf_log(WLF_ERROR, "Failed to create render");
		wlf_backend_destroy(backend);
		return EXIT_FAILURE;
	}

	struct wlf_window *window;
	if (wlf_backend_is_xcb(backend)) {
		struct wlf_xcb_window *xcb =
			wlf_xcb_window_create_from_backend(backend, 760, 500);
		window = xcb != NULL ? &xcb->base : NULL;
	} else {
		struct wlf_xdg_toplevel_window *toplevel =
			wlf_xdg_toplevel_window_create_from_backend(backend, 760, 500);
		window = toplevel != NULL ? &toplevel->base : NULL;
	}
	if (window == NULL) {
		wlf_renderer_destroy(renderer);
		wlf_backend_destroy(backend);
		return EXIT_FAILURE;
	}
	wlf_window_init_renderer(window, renderer);
	wlf_window_set_title(window, "wlframe scene text, shapes and image test");
	wlf_window_set_background_color(window, &WLF_COLOR_DARK_GRAY);

	struct wlf_scene *scene = wlf_scene_create(window);
	if (scene == NULL) {
		wlf_log(WLF_ERROR, "Failed to create window scene");
		wlf_window_destroy(window);
		wlf_renderer_destroy(renderer);
		wlf_backend_destroy(backend);
		return EXIT_FAILURE;
	}
	struct wlf_scene_tree *tree = scene->tree;

	struct render_state render = {0};

	const int x = 25, y = 25, width = 300, height = 220;
	const struct wlf_scene_shadow_margins margins = {
		.left = SHADOW_MARGIN, .right = SHADOW_MARGIN,
		.top = SHADOW_MARGIN, .bottom = SHADOW_MARGIN,
	};
	render.shadow = wlf_scene_shadow_create(&tree->base,
		x - margins.left, y - margins.top, NULL, width, height, &margins, 1.0f);
	struct wlf_color rect_color = wlf_color_from_rgba8(64, 148, 255, 230);
	render.rect = wlf_rect_node_create(&tree->base, x, y, width, height, &rect_color);
	struct wlf_color border_color = wlf_color_from_rgb8(155, 215, 255);
	render.border = wlf_scene_border_create(&tree->base, x, y, width, height,
		0, 0, 0, 0, 3.0f, &border_color);
	if (!render.shadow || !render.rect || !render.border) {
		wlf_window_destroy(window);
		wlf_renderer_destroy(renderer);
		wlf_backend_destroy(backend);
		return EXIT_FAILURE;
	}
	wlf_scene_shadow_set_inner_offset(render.shadow, SHADOW_INSET);

	struct wlf_color text_color = wlf_color_from_rgb8(245, 248, 255);
	render.text = wlf_text_node_create(&tree->base, 45, 55,
		"wlframe text node\n中文 fallback · ffi\nمرحبا بالعالم",
		"sans-serif", 28,
		&text_color);
	if (render.text == NULL) {
		wlf_log(WLF_ERROR, "Failed to create text scene node");
		wlf_window_destroy(window);
		wlf_renderer_destroy(renderer);
		wlf_backend_destroy(backend);
		return EXIT_FAILURE;
	}
	wlf_text_node_set_font_style(render.text, WLF_TEXT_FONT_SLANT_NORMAL,
		WLF_TEXT_FONT_WEIGHT_BOLD);
	wlf_text_node_set_max_width(render.text, 260);

	struct wlf_image *image = wlf_image_load(image_path);
	if (image == NULL) {
		wlf_log(WLF_ERROR, "Failed to load image: %s", image_path);
		wlf_window_destroy(window);
		wlf_renderer_destroy(renderer);
		wlf_backend_destroy(backend);
		return EXIT_FAILURE;
	}
	struct wlf_texture *texture = wlf_texture_from_image(renderer, image);
	double scale = fmin(270.0 / image->width, 190.0 / image->height);
	double image_width = image->width * scale;
	double image_height = image->height * scale;
	wlf_image_destroy(image);
	free(image);
	if (texture == NULL) {
		wlf_log(WLF_ERROR, "Failed to create texture for: %s", image_path);
		wlf_window_destroy(window);
		wlf_renderer_destroy(renderer);
		wlf_backend_destroy(backend);
		return EXIT_FAILURE;
	}
	render.image = wlf_texture_node_create(&tree->base, texture,
		40.0 + (270.0 - image_width) / 2.0,
		270.0 + (190.0 - image_height) / 2.0,
		image_width, image_height);
	if (render.image == NULL) {
		wlf_texture_destroy(texture);
		wlf_window_destroy(window);
		wlf_renderer_destroy(renderer);
		wlf_backend_destroy(backend);
		return EXIT_FAILURE;
	}

	/* Keep the upper part of the image sharp for comparison. */
	struct wlf_scene_blur *blur = wlf_scene_blur_create(&tree->base, 65, 368, 220, 68);
	if (!blur) {
		wlf_window_destroy(window);
		wlf_renderer_destroy(renderer);
		wlf_backend_destroy(backend);
		return EXIT_FAILURE;
	}
	wlf_scene_blur_set_corner_radius(blur, 18, 18, 18, 18);
	wlf_scene_blur_set_blur(blur, 2, 1.8f);
	wlf_scene_blur_set_appearance(blur, 1.0f, 1.0f,
		&(struct wlf_color){.r = 1, .g = 1, .b = 1, .a = 0.12});

	struct wlf_rect_shape *rounded =
		wlf_rect_shape_create(0, 0, 115, 65, 18, 18);
	set_shape_style(&rounded->state,
		wlf_color_from_rgb8(55, 130, 245), WLF_COLOR_CYAN, 3);
	render.rounded_rect =
		wlf_rect_shape_node_create(&tree->base, 370, 35, rounded);

	struct wlf_circle_shape *circle =
		wlf_circle_shape_create(45, 45, 42);
	set_shape_style(&circle->state,
		wlf_color_from_rgb8(245, 92, 105), WLF_COLOR_WHITE, 3);
	render.circle = wlf_circle_node_create(&tree->base, 555, 25, circle);

	struct wlf_ellipse_shape *ellipse =
		wlf_ellipse_shape_create(64, 35, 62, 32);
	set_shape_style(&ellipse->state,
		wlf_color_from_rgb8(65, 190, 125), WLF_COLOR_YELLOW, 3);
	render.ellipse = wlf_ellipse_node_create(&tree->base, 365, 140, ellipse);

	struct wlf_line_shape *line =
		wlf_line_shape_create(0, 5, 125, 70);
	line->state.has_fill = false;
	line->state.has_stroke = true;
	line->state.stroke_color = WLF_COLOR_ORANGE;
	line->state.stroke_width = 9;
	render.line = wlf_line_node_create(&tree->base, 545, 135, line);

	const float star_points[] = {
		60, 0, 74, 40, 118, 40, 82, 65, 96, 108,
		60, 82, 24, 108, 38, 65, 2, 40, 46, 40,
	};
	struct wlf_poly_shape *poly =
		wlf_poly_shape_create(star_points, 10, true);
	set_shape_style(&poly->state,
		wlf_color_from_rgb8(150, 85, 220), WLF_COLOR_MAGENTA, 3);
	render.poly = wlf_poly_node_create(&tree->base, 370, 275, poly);

	struct wlf_path *path = calloc(1, sizeof(*path));
	path->npts = 7;
	path->closed = true;
	path->pts = malloc((size_t)path->npts * 2 * sizeof(*path->pts));
	const float path_points[] = {
		0, 35, 28, 0, 62, 22, 95, 0, 125, 38, 95, 78, 25, 78,
	};
	memcpy(path->pts, path_points, sizeof(path_points));
	struct wlf_path_shape *path_shape =
		wlf_path_shape_create(path, true);
	set_shape_style(&path_shape->state,
		wlf_color_from_rgb8(30, 175, 190), WLF_COLOR_WHITE, 4);
	render.path = wlf_path_node_create(&tree->base, 550, 285, path_shape);

	if (render.rounded_rect == NULL || render.circle == NULL ||
			render.ellipse == NULL || render.line == NULL ||
			render.poly == NULL || render.path == NULL ||
			!create_event_node_test(&render, tree)) {
		wlf_log(WLF_ERROR, "Failed to create shape scene node");
		wlf_window_destroy(window);
		wlf_renderer_destroy(renderer);
		wlf_backend_destroy(backend);
		return EXIT_FAILURE;
	}
	wlf_log(WLF_INFO, "Displaying image: %s", image_path);

	if (!update_rect_radii(&render)) {
		wlf_window_destroy(window);
		wlf_renderer_destroy(renderer);
		wlf_backend_destroy(backend);
		return EXIT_FAILURE;
	}
	render.frame_done.notify = handle_frame_done;
	wlf_signal_add(&scene->events.frame_done, &render.frame_done);
	wlf_window_show(window);
	wlf_log(WLF_INFO, "Backend started successfully");

	wlf_backend_exe(backend);
	wlf_linked_list_remove(&render.frame_done.link);
	finish_event_node_test(&render);
	for (int i = 0; i <= MAX_RADIUS; i++) {
		wlf_scene_shadow_cache_unref(render.shadow_cache[i]);
	}
	wlf_window_destroy(window);
	wlf_renderer_destroy(renderer);
	wlf_backend_destroy(backend);

	return EXIT_SUCCESS;
}
