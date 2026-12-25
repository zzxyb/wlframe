#include "wlf/node/wlf_scene_border.h"
#include "wlf/pass/wlf_border_pass.h"
#include "wlf/scene/wlf_scene.h"
#include "wlf_shape_node_common.h"

#include <assert.h>
#include <math.h>
#include <stdlib.h>

static float clamp_length(const struct wlf_scene_border *border, float value) {
	const struct wlf_scene_node_state *state = &border->base.state;
	return isfinite(value) && value > 0 ?
		fminf(value, fminf(state->width, state->height) * 0.5f) : 0;
}

static void border_destroy(struct wlf_scene_node *node) {
	free(wlf_scene_border_from_node(node));
}

static bool border_invisible(struct wlf_scene_node *node) {
	struct wlf_scene_border *border = wlf_scene_border_from_node(node);
	return wlf_shape_node_common_invisible(node) ||
		border->border_width <= 0 || border->color.a <= 0;
}

static struct wlf_scene_node *border_at(struct wlf_scene_node *node,
		double lx, double ly, double *nx, double *ny) {
	if (border_invisible(node)) {
		return NULL;
	}
	return wlf_shape_node_common_at(node, lx, ly, nx, ny);
}

static void border_bounds(struct wlf_scene_node *node,
		int x, int y, pixman_region32_t *visible) {
	if (!border_invisible(node)) {
		wlf_shape_node_common_bounds(node, x, y, visible);
	}
}

static bool border_in_box(struct wlf_scene_node *node, struct wlf_frect *box,
		scene_node_box_iterator_func_t iterator, void *data) {
	return !border_invisible(node) &&
		wlf_shape_node_common_in_box(node, box, iterator, data);
}

static void border_render(struct wlf_render_list_entry *entry,
		const struct wlf_render_data *data) {
	if (border_invisible(entry->node)) {
		return;
	}
	struct wlf_scene_border *border = wlf_scene_border_from_node(entry->node);
	pixman_region32_t clip;
	if (wlf_scene_node_init_render_region(entry, data, &clip)) {
		struct wlf_color color = border->color;
		color.a *= entry->node->state.opacity;
		wlf_render_pass_add_border(data->scene->border_pass, data->target,
			&(struct wlf_render_border_options){
				.box = { .x = entry->x, .y = entry->y,
					.width = entry->node->state.width,
					.height = entry->node->state.height },
				.color = color,
				.clip = &clip,
				.corner_smoothness = 4.0f,
				.radii = { border->top_left_radius, border->top_right_radius,
					border->bottom_left_radius, border->bottom_right_radius },
				.border_width = border->border_width,
			});
	}
	pixman_region32_fini(&clip);
}

static const struct wlf_scene_node_impl border_impl = {
	.destroy = border_destroy,
	.get_size = wlf_shape_node_common_get_size,
	/* Leave the interior visible to nodes below the outline. */
	.opaque_region = NULL,
	.invisible = border_invisible,
	.visibility = wlf_shape_node_common_visibility,
	.at = border_at,
	.bounds = border_bounds,
	.in_box = border_in_box,
	.construct_render_list_iterator = wlf_scene_node_add_render_list_entry,
	.render = border_render,
};

bool wlf_scene_node_is_border(const struct wlf_scene_node *node) {
	return node != NULL && node->impl == &border_impl;
}

struct wlf_scene_border *wlf_scene_border_from_node(struct wlf_scene_node *node) {
	assert(wlf_scene_node_is_border(node));
	struct wlf_scene_border *border = wlf_container_of(node, border, base);
	return border;
}

struct wlf_scene_border *wlf_scene_border_create(struct wlf_scene_node *parent,
		int x, int y, uint32_t width, uint32_t height,
		float top_left_radius, float top_right_radius,
		float bottom_left_radius, float bottom_right_radius,
		float border_width, const struct wlf_color *color) {
	struct wlf_scene_border *border = calloc(1, sizeof(*border));
	if (border == NULL) {
		return NULL;
	}
	wlf_scene_node_init(&border->base, &border_impl, parent);
	border->base.state.x = x;
	border->base.state.y = y;
	border->base.state.width = width;
	border->base.state.height = height;
	border->color = color != NULL ? *color : WLF_COLOR_WHITE;
	border->top_left_radius = clamp_length(border, top_left_radius);
	border->top_right_radius = clamp_length(border, top_right_radius);
	border->bottom_left_radius = clamp_length(border, bottom_left_radius);
	border->bottom_right_radius = clamp_length(border, bottom_right_radius);
	border->border_width = clamp_length(border, border_width);
	wlf_scene_node_update(&border->base, NULL);
	return border;
}

void wlf_scene_border_set_size(struct wlf_scene_border *border,
		uint32_t width, uint32_t height) {
	if (!border || (border->base.state.width == width &&
			border->base.state.height == height)) {
		return;
	}
	border->base.state.width = width;
	border->base.state.height = height;
	border->top_left_radius = clamp_length(border, border->top_left_radius);
	border->top_right_radius = clamp_length(border, border->top_right_radius);
	border->bottom_left_radius = clamp_length(border, border->bottom_left_radius);
	border->bottom_right_radius = clamp_length(border, border->bottom_right_radius);
	border->border_width = clamp_length(border, border->border_width);
	wlf_scene_node_update(&border->base, NULL);
}

void wlf_scene_border_set_color(struct wlf_scene_border *border,
		const struct wlf_color *color) {
	if (!border || !color || wlf_color_equal(&border->color, color)) {
		return;
	}
	border->color = *color;
	wlf_scene_node_update(&border->base, NULL);
}

void wlf_scene_border_set_border_width(struct wlf_scene_border *border,
		float border_width) {
	if (!border) {
		return;
	}
	border_width = clamp_length(border, border_width);
	if (border->border_width != border_width) {
		border->border_width = border_width;
		wlf_scene_node_update(&border->base, NULL);
	}
}

static bool set_radius(struct wlf_scene_border *border, float *current,
		float radius, int corner) {
	radius = clamp_length(border, radius);
	if (*current == radius) {
		return false;
	}
	int extent = (int)ceilf(fmaxf(*current, radius)) + 2;
	*current = radius;

	/* The border never occludes other nodes, so only damage the changed corner. */
	struct wlf_scene_node *node = &border->base;
	int x, y;
	if (node->scene && !border_invisible(node) && wlf_scene_node_coords(node, &x, &y)) {
		int width = fmin(extent, node->state.width);
		int height = fmin(extent, node->state.height);
		if (corner & 1) {
			x += (int)node->state.width - width;
		}
		if (corner & 2) {
			y += (int)node->state.height - height;
		}
		pixman_region32_t damage;
		pixman_region32_init_rect(&damage, x, y, width, height);
		pixman_region32_intersect(&damage, &damage, &node->state.visible);
		wlf_scene_damage(node->scene, &damage);
		pixman_region32_fini(&damage);
	}
	return true;
}

bool wlf_scene_border_set_top_left_radius(struct wlf_scene_border *border,
		float radius) {
	return border && set_radius(border, &border->top_left_radius, radius, 0);
}

bool wlf_scene_border_set_top_right_radius(struct wlf_scene_border *border,
		float radius) {
	return border && set_radius(border, &border->top_right_radius, radius, 1);
}

bool wlf_scene_border_set_bottom_left_radius(struct wlf_scene_border *border,
		float radius) {
	return border && set_radius(border, &border->bottom_left_radius, radius, 2);
}

bool wlf_scene_border_set_bottom_right_radius(struct wlf_scene_border *border,
		float radius) {
	return border && set_radius(border, &border->bottom_right_radius, radius, 3);
}
