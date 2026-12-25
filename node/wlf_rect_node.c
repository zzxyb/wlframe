#include "wlf/node/wlf_rect_node.h"

#include "wlf/scene/wlf_scene.h"
#include "wlf/utils/wlf_log.h"

#include <assert.h>
#include <stdlib.h>
#include <math.h>

static void scene_node_render(struct wlf_render_list_entry *entry,
	const struct wlf_render_data *data);

static void rect_node_destroy(struct wlf_scene_node *node) {
	struct wlf_rect_node *rect = wlf_rect_node_from_node(node);
	free(rect);
}

static void rect_node_get_size(struct wlf_scene_node *node,
		uint32_t *width, uint32_t *height) {
	*width = node->state.width;
	*height = node->state.height;
}

static float clamp_radius(const struct wlf_rect_node *rect, float radius) {
	const struct wlf_scene_node_state *state = &rect->base.state;
	return isfinite(radius) && radius > 0 ?
		fminf(radius, fminf(state->width, state->height) * 0.5f) : 0;
}

static void corner_region(pixman_region32_t *region, struct wlf_scene_node *node,
		int x, int y, int corner, float radius, int padding) {
	int extent = (int)ceilf(radius) + padding;
	int width = fmin(extent, node->state.width);
	int height = fmin(extent, node->state.height);
	if (corner & 1) {
		x += node->state.width - width;
	}
	if (corner & 2) {
		y += node->state.height - height;
	}
	pixman_region32_init_rect(region, x, y, width, height);
}

static void scene_node_opaque_region(struct wlf_scene_node *node,
		int x, int y, pixman_region32_t *opaque) {
	struct wlf_rect_node *rect = wlf_rect_node_from_node(node);
	if (node->state.opacity != 1.0f || rect->color.a != 1.0) {
		return;
	}
	pixman_region32_t solid;
	pixman_region32_init_rect(&solid, x, y, node->state.width, node->state.height);
	const float radii[] = { rect->top_left_radius, rect->top_right_radius,
		rect->bottom_left_radius, rect->bottom_right_radius };
	for (int i = 0; i < 4; i++) {
		if (radii[i] > 0) {
			pixman_region32_t cutout;
			corner_region(&cutout, node, x, y, i, clamp_radius(rect, radii[i]), 1);
			pixman_region32_subtract(&solid, &solid, &cutout);
			pixman_region32_fini(&cutout);
		}
	}
	pixman_region32_union(opaque, opaque, &solid);
	pixman_region32_fini(&solid);
}

static bool rect_node_invisible(struct wlf_scene_node *node) {
	struct wlf_rect_node *rect = wlf_rect_node_from_node(node);

	return !node->state.enabled || node->state.width <= 0 ||
		node->state.height <= 0 || node->state.opacity <= 0 ||
		rect->color.a <= 0;
}

static void rect_node_visibility(struct wlf_scene_node *node,
		pixman_region32_t *visible) {
	if (!node->state.enabled) {
		return;
	}
	pixman_region32_union(visible, visible, &node->state.visible);
}

static struct wlf_scene_node *rect_node_at(struct wlf_scene_node *node,
		double lx, double ly, double *nx, double *ny) {
	if (rect_node_invisible(node) || lx < 0 || ly < 0 ||
			lx >= node->state.width || ly >= node->state.height) {
		return NULL;
	}

	if (nx != NULL) {
		*nx = lx;
	}
	if (ny != NULL) {
		*ny = ly;
	}
	return node;
}

static void rect_node_bounds(struct wlf_scene_node *node,
		int x, int y, pixman_region32_t *visible) {
	if (rect_node_invisible(node)) {
		return;
	}

	pixman_region32_union_rect(visible, visible, x, y,
		node->state.width, node->state.height);
}

static bool rect_node_in_box(struct wlf_scene_node *node, struct wlf_frect *box,
		scene_node_box_iterator_func_t iterator, void *user_data) {
	if (rect_node_invisible(node)) {
		return false;
	}

	int x = 0;
	int y = 0;
	if (!wlf_scene_node_coords(node, &x, &y)) {
		return false;
	}

	bool intersects = x < box->x + box->width &&
		x + node->state.width > box->x &&
		y < box->y + box->height &&
		y + node->state.height > box->y;
	if (!intersects) {
		return false;
	}

	return iterator(node, x, y, user_data);
}

static const struct wlf_scene_node_impl rect_node_impl = {
	.destroy = rect_node_destroy,
	.set_enabled = NULL,
	.set_position = NULL,
	.set_opacity = NULL,
	.get_size = rect_node_get_size,
	.get_children = NULL,
	.opaque_region = scene_node_opaque_region,
	.invisible = rect_node_invisible,
	.visibility = rect_node_visibility,
	.at = rect_node_at,
	.coords = NULL,
	.update = NULL,
	.bounds = rect_node_bounds,
	.in_box = rect_node_in_box,
	.construct_render_list_iterator =
		wlf_scene_node_add_render_list_entry,
	.render = scene_node_render,
};

struct wlf_rect_node *wlf_rect_node_create(struct wlf_scene_node *parent,
		int x, int y, uint32_t width, uint32_t height,
		const struct wlf_color *color) {
	struct wlf_rect_node *rect = calloc(1, sizeof(*rect));
	if (rect == NULL) {
		wlf_log_errno(WLF_ERROR, "failed to allocate wlf_rect_node");
		return NULL;
	}

	wlf_scene_node_init(&rect->base, &rect_node_impl, parent);
	rect->base.state.x = x;
	rect->base.state.y = y;
	rect->base.state.width = width;
	rect->base.state.height = height;
	rect->color = color != NULL ? *color : WLF_COLOR_WHITE;
	rect->blend_mode = WLF_RENDER_BLEND_MODE_PREMULTIPLIED;
	wlf_scene_node_update(&rect->base, NULL);

	return rect;
}

void wlf_rect_node_set_color(struct wlf_rect_node *rect,
		const struct wlf_color *color) {
	if (rect == NULL || color == NULL ||
			wlf_color_equal(&rect->color, color)) {
		return;
	}
	pixman_region32_t damage;
	pixman_region32_init(&damage);
	int x = 0, y = 0;
	if (wlf_scene_node_coords(&rect->base, &x, &y)) {
		pixman_region32_union_rect(&damage, &damage, x, y,
			rect->base.state.width, rect->base.state.height);
	}
	rect->color = *color;
	wlf_scene_node_update(&rect->base, &damage);
	pixman_region32_fini(&damage);
}

static bool set_radius(struct wlf_rect_node *rect, float *current,
		float radius, int corner) {
	radius = clamp_radius(rect, radius);
	if (*current == radius) {
		return false;
	}
	float extent = fmaxf(*current, radius);
	*current = radius;

	struct wlf_scene_node *node = &rect->base;
	int x, y;
	if (node->scene && wlf_scene_node_coords(node, &x, &y)) {
		/* A changed corner can reveal the nodes underneath it. */
		wlf_scene_recalculate_visibility(node->scene);
		pixman_region32_t damage;
		corner_region(&damage, node, x, y, corner, extent, 2);
		pixman_region32_intersect(&damage, &damage, &node->state.visible);
		wlf_scene_damage(node->scene, &damage);
		pixman_region32_fini(&damage);
	}
	return true;
}

bool wlf_rect_node_set_top_left_radius(struct wlf_rect_node *rect, float radius) {
	return rect != NULL && set_radius(rect, &rect->top_left_radius, radius, 0);
}

bool wlf_rect_node_set_top_right_radius(struct wlf_rect_node *rect, float radius) {
	return rect != NULL && set_radius(rect, &rect->top_right_radius, radius, 1);
}

bool wlf_rect_node_set_bottom_left_radius(struct wlf_rect_node *rect, float radius) {
	return rect != NULL && set_radius(rect, &rect->bottom_left_radius, radius, 2);
}

bool wlf_rect_node_set_bottom_right_radius(struct wlf_rect_node *rect, float radius) {
	return rect != NULL && set_radius(rect, &rect->bottom_right_radius, radius, 3);
}

bool wlf_scene_node_is_rect(const struct wlf_scene_node *node) {
	return node != NULL && node->impl == &rect_node_impl;
}

struct wlf_rect_node *wlf_rect_node_from_node(struct wlf_scene_node *node) {
	assert(wlf_scene_node_is_rect(node));

	struct wlf_rect_node *rect = wlf_container_of(node, rect, base);
	return rect;
}

static void rect_node_render_at(struct wlf_rect_node *rect,
		struct wlf_rect_pass *pass,
		struct wlf_render_target_info *render_target_info,
		const pixman_region32_t *clip, double x, double y) {
	if (rect_node_invisible(&rect->base)) {
		return;
	}

	struct wlf_color color = rect->color;
	color.a *= rect->base.state.opacity;
	struct wlf_render_rect_options options = {
		.box = {
			.x = x,
			.y = y,
			.width = rect->base.state.width,
			.height = rect->base.state.height,
		},
		.color = color,
		.clip = clip,
		.blend_mode = rect->blend_mode,
		.radii = {
			clamp_radius(rect, rect->top_left_radius),
			clamp_radius(rect, rect->top_right_radius),
			clamp_radius(rect, rect->bottom_left_radius),
			clamp_radius(rect, rect->bottom_right_radius),
		},
	};
	wlf_render_pass_add_rect(pass, render_target_info, &options);
}

void wlf_rect_node_render(struct wlf_rect_node *rect,
		struct wlf_rect_pass *pass,
		struct wlf_render_target_info *render_target_info,
		const pixman_region32_t *clip) {
	int x = 0;
	int y = 0;
	if (!wlf_scene_node_coords(&rect->base, &x, &y)) {
		return;
	}
	rect_node_render_at(rect, pass, render_target_info, clip, x, y);
}

static void scene_node_render(struct wlf_render_list_entry *entry,
		const struct wlf_render_data *data) {
	pixman_region32_t render_region;
	if (!wlf_scene_node_init_render_region(entry, data, &render_region)) {
		pixman_region32_fini(&render_region);
		return;
	}
	rect_node_render_at(wlf_rect_node_from_node(entry->node),
		data->scene->rect_pass, data->target, &render_region,
		entry->x, entry->y);
	pixman_region32_fini(&render_region);
}
