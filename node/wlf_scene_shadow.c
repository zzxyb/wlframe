#include "pass/shadow.h"
#include "wlf/node/wlf_scene_shadow.h"
#include "wlf/pass/wlf_texture_pass.h"
#include "wlf/renderer/wlf_renderer.h"
#include "wlf/scene/wlf_scene.h"
#include "wlf/types/wlf_pixel_format.h"
#include "wlf_shape_node_common.h"

#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static void shadow_cache_damage_nodes(struct wlf_scene_shadow_cache *cache) {
	struct wlf_scene_shadow *shadow;
	wlf_linked_list_for_each(shadow, &cache->nodes, cache_link) {
		wlf_scene_node_update(&shadow->base, NULL);
	}
}

static void shadow_cache_handle_renderer_destroy(struct wlf_listener *listener,
		void *data) {
	struct wlf_scene_shadow_cache *cache =
		wlf_container_of(listener, cache, renderer_destroy);

	wlf_linked_list_remove(&cache->renderer_destroy.link);
	wlf_linked_list_init(&cache->renderer_destroy.link);
	wlf_texture_destroy(cache->texture);
	cache->texture = NULL;
	cache->width = cache->height = 0;
	shadow_cache_damage_nodes(cache);
}

static bool slices_valid(const struct wlf_scene_shadow_slices *slices,
		int width, int height) {
	return slices->left >= 0 && slices->right >= 0 &&
		slices->top >= 0 && slices->bottom >= 0 &&
		(int64_t)slices->left + slices->right <= width &&
		(int64_t)slices->top + slices->bottom <= height;
}

struct wlf_scene_shadow_cache *wlf_scene_shadow_cache_create_from_texture(
		struct wlf_texture *texture,
		const struct wlf_scene_shadow_slices *slices) {
	if (texture == NULL || slices == NULL || texture->width > INT_MAX ||
			texture->height > INT_MAX ||
			!slices_valid(slices, texture->width, texture->height)) {
		return NULL;
	}

	struct wlf_scene_shadow_cache *cache = calloc(1, sizeof(*cache));
	if (cache == NULL) {
		return NULL;
	}

	cache->texture = texture;
	cache->width = texture->width;
	cache->height = texture->height;
	cache->slices = *slices;
	cache->ref_count = 1;
	wlf_linked_list_init(&cache->nodes);
	wlf_linked_list_init(&cache->renderer_destroy.link);

	cache->renderer_destroy.notify = shadow_cache_handle_renderer_destroy;
	wlf_signal_add(&texture->renderer->events.destroy, &cache->renderer_destroy);

	return cache;
}

struct wlf_scene_shadow_cache *wlf_scene_shadow_cache_create(
		struct wlf_renderer *renderer, uint32_t format, uint32_t stride,
		uint32_t width, uint32_t height, const void *data,
		const struct wlf_scene_shadow_slices *slices) {
	const struct wlf_pixel_format_info *info = wlf_get_pixel_format_info(format);
	if (!renderer || !data || !slices || !info || !width || !height ||
			width > INT_MAX || height > INT_MAX || stride > INT_MAX ||
			!slices_valid(slices, width, height) ||
			!pixel_format_info_check_stride(info, stride, width) ||
			stride > SIZE_MAX / height) {
		return NULL;
	}
	struct wlf_texture *texture = wlf_texture_from_pixels(renderer, format,
		stride, width, height, data);
	struct wlf_scene_shadow_cache *cache =
		wlf_scene_shadow_cache_create_from_texture(texture, slices);
	if (!cache) {
		wlf_texture_destroy(texture);
	}
	return cache;
}

struct wlf_scene_shadow_cache *wlf_scene_shadow_cache_ref(
		struct wlf_scene_shadow_cache *cache) {
	assert(cache != NULL);
	cache->ref_count++;
	return cache;
}

void wlf_scene_shadow_cache_unref(struct wlf_scene_shadow_cache *cache) {
	if (cache == NULL) {
		return;
	}

	assert(cache->ref_count > 0);
	cache->ref_count--;
	if (cache->ref_count > 0) {
		return;
	}

	assert(wlf_linked_list_empty(&cache->nodes));
	wlf_linked_list_remove(&cache->renderer_destroy.link);
	wlf_texture_destroy(cache->texture);
	free(cache);
}

static void shadow_set_cache(struct wlf_scene_shadow *shadow,
		struct wlf_scene_shadow_cache *cache) {
	if (shadow->cache == cache) {
		return;
	}

	wlf_linked_list_remove(&shadow->cache_link);
	wlf_linked_list_init(&shadow->cache_link);
	wlf_scene_shadow_cache_unref(shadow->cache);

	shadow->cache = cache != NULL ? wlf_scene_shadow_cache_ref(cache) : NULL;
	if (shadow->cache != NULL) {
		wlf_linked_list_insert(&shadow->cache->nodes, &shadow->cache_link);
	}
}

static void scene_node_destroy(struct wlf_scene_node *node) {
	struct wlf_scene_shadow *shadow = wlf_scene_shadow_from_node(node);
	shadow_set_cache(shadow, NULL);
	pixman_region32_fini(&shadow->painted_region);
	free(shadow);
}

struct wlf_scene_shadow_cache *wlf_scene_shadow_cache_create_rounded_corners(
		struct wlf_renderer *renderer, const struct wlf_scene_shadow_slices *margins,
		float corner_extent, const float radii[static 4], float inner_offset,
		const struct wlf_color *color) {
	if (!renderer || !margins || !color ||
			!isfinite(color->r) || !isfinite(color->g) ||
			!isfinite(color->b) || !isfinite(color->a) || !isfinite(corner_extent) ||
			corner_extent < 0 || corner_extent > INT_MAX / 2 ||
			!isfinite(inner_offset) || inner_offset < 0 ||
			!slices_valid(margins, INT_MAX, INT_MAX)) {
		return NULL;
	}
	for (int i = 0; i < 4; i++) {
		if (!isfinite(radii[i]) || radii[i] < 0 || radii[i] > corner_extent) {
			return NULL;
		}
	}

	/* One texel between the corner slices stretches along each edge. */
	int extent = (int)ceilf(corner_extent);
	int64_t side = 2LL * extent + 1;
	int64_t w = side + margins->left + margins->right;
	int64_t h = side + margins->top + margins->bottom;
	if (w > INT_MAX / 4 || h > INT_MAX || (uint64_t)w * h > SIZE_MAX / 4) {
		return NULL;
	}
	if (!renderer->impl->shadow_texture_create) {
		return NULL;
	}
	const struct wlf_shadow_options options = {
		.width = w, .height = h,
		.center_x = margins->left + extent, .center_y = margins->top + extent,
		.half_size = extent + 0.5f,
		.radii = { radii[0], radii[1], radii[2], radii[3] },
		.inner_offset = inner_offset,
		.fade_end = fmax(1, fmin(fmin(margins->left, margins->right),
			fmin(margins->top, margins->bottom)) - 2),
		.color = wlf_color_clamp(color),
	};
	struct wlf_texture *texture = renderer->impl->shadow_texture_create(renderer, &options);
	if (!texture) {
		return NULL;
	}
	struct wlf_scene_shadow_slices slices = {
		.left = margins->left + extent, .right = margins->right + extent,
		.top = margins->top + extent, .bottom = margins->bottom + extent,
	};
	struct wlf_scene_shadow_cache *cache =
		wlf_scene_shadow_cache_create_from_texture(texture, &slices);
	if (!cache) {
		wlf_texture_destroy(texture);
	}
	return cache;
}

struct wlf_scene_shadow_cache *wlf_scene_shadow_cache_create_rounded(
		struct wlf_renderer *renderer, const struct wlf_scene_shadow_slices *margins,
		float radius, float inner_offset, const struct wlf_color *color) {
	const float radii[] = { radius, radius, radius, radius };
	return wlf_scene_shadow_cache_create_rounded_corners(renderer, margins,
		radius, radii, inner_offset, color);
}

static bool scene_node_invisible(struct wlf_scene_node *node) {
	struct wlf_scene_shadow *shadow = wlf_scene_shadow_from_node(node);
	return wlf_shape_node_common_invisible(node) || !shadow->cache ||
		!shadow->cache->texture || !shadow->width || !shadow->height;
}

static bool geometry_valid(int width, int height,
		const struct wlf_scene_shadow_margins *m) {
	return m && width >= 0 && height >= 0 && m->left >= 0 && m->right >= 0 &&
		m->top >= 0 && m->bottom >= 0 &&
		(int64_t)m->left + width + m->right <= INT_MAX &&
		(int64_t)m->top + height + m->bottom <= INT_MAX;
}

static float clamp_radius(float radius, int width, int height) {
	return isfinite(radius) ? fmaxf(0, fminf(radius, fminf(width, height) / 2)) : 0;
}

static int corner_cut(double radius, int row) {
	if (row + 0.5 >= radius) {
		return 0;
	}
	double t = 1 - (row + 0.5) / radius;
	return (int)ceil(radius * (1 - sqrt(sqrt(1 - t * t * t * t))));
}

/* Cache the footprint locally so moving the node never rebuilds the hole. */
static void update_geometry(struct wlf_scene_shadow *shadow, bool clip_only) {
	struct wlf_scene_node *node = &shadow->base;
	const struct wlf_scene_shadow_margins *m = &shadow->margins;
	node->state.width = m->left + shadow->width + m->right;
	node->state.height = m->top + shadow->height + m->bottom;
	pixman_region32_t *region = &shadow->painted_region;
	pixman_region32_clear(region);
	pixman_region32_union_rect(region, region, 0, 0, node->state.width, node->state.height);

	int inset = ceil(fmin(shadow->inner_offset,
		fmin(shadow->width, shadow->height) / 2));
	int width = shadow->width - inset - inset;
	int height = shadow->height - inset - inset;
	if (width > 0 && height > 0) {
		pixman_region32_t hole;
		pixman_region32_init(&hole);
		int x = m->left + inset, y = m->top + inset;
		int top = fmax(0, ceil(fmax(shadow->top_left_radius,
			shadow->top_right_radius)) - inset);
		int bottom_start = height - fmax(0, ceil(fmax(shadow->bottom_left_radius,
			shadow->bottom_right_radius)) - inset);
		/* Expand an inset hole by one pixel, but never push a flush
		 * shadow away from the outline when no inset was requested. */
		int pad = inset > 0 ? 1 : 0;
		for (int row = 0; row < height; row++) {
			if (row == top && row < bottom_start) {
				pixman_region32_union_rect(&hole, &hole, x - pad, y + row - pad,
					width + 2 * pad, bottom_start - row + 2 * pad);
				row = bottom_start - 1;
				continue;
			}
			bool bottom = row >= height / 2;
			int edge = bottom ? height - 1 - row : row;
			int left = corner_cut((bottom ? shadow->bottom_left_radius :
				shadow->top_left_radius) - inset, edge);
			int right = corner_cut((bottom ? shadow->bottom_right_radius :
				shadow->top_right_radius) - inset, edge);
			if (left + right < width) {
				pixman_region32_union_rect(&hole, &hole, x + left - pad, y + row - pad,
					width - left - right + 2 * pad, 1 + 2 * pad);
			}
		}
		pixman_region32_subtract(region, region, &hole);
		pixman_region32_fini(&hole);
	}
	if (!clip_only || !node->scene) {
		wlf_scene_node_update(node, NULL);
		return;
	}

	/* Texture mapping is unchanged. Damage only pixels entering or leaving
	 * the visible footprint, accounting for occlusion by higher nodes. */
	pixman_region32_t damage, common;
	pixman_region32_init(&damage);
	pixman_region32_init(&common);
	pixman_region32_copy(&damage, &node->state.visible);
	wlf_scene_recalculate_visibility(node->scene);
	pixman_region32_intersect(&common, &damage, &node->state.visible);
	pixman_region32_union(&damage, &damage, &node->state.visible);
	pixman_region32_subtract(&damage, &damage, &common);
	wlf_scene_damage(node->scene, &damage);
	pixman_region32_fini(&common);
	pixman_region32_fini(&damage);
}

static void scene_node_bounds(struct wlf_scene_node *node, int x, int y,
		pixman_region32_t *bounds) {
	if (scene_node_invisible(node)) {
		return;
	}
	struct wlf_scene_shadow *shadow = wlf_scene_shadow_from_node(node);
	pixman_region32_t region;
	pixman_region32_init(&region);
	pixman_region32_copy(&region, &shadow->painted_region);
	pixman_region32_translate(&region, x, y);
	pixman_region32_union(bounds, bounds, &region);
	pixman_region32_fini(&region);
}

static void slice_axis(int src[4], int dst[4], int size, int total,
		int start, int end, int before, int after) {
	src[0] = dst[0] = 0;
	src[1] = start;
	src[2] = size - end;
	src[3] = size;
	/* Avoid overlapping the corners on small destinations. */
	dst[1] = start + end <= total ? start : before;
	dst[2] = total - (start + end <= total ? end : after);
	dst[3] = total;
}

static void scene_node_render(struct wlf_render_list_entry *entry,
		const struct wlf_render_data *data) {
	struct wlf_scene_shadow *shadow = wlf_scene_shadow_from_node(entry->node);
	if (scene_node_invisible(entry->node) || !data->scene->texture_pass) {
		return;
	}
	pixman_region32_t clip;
	if (!wlf_scene_node_init_render_region(entry, data, &clip)) {
		pixman_region32_fini(&clip);
		return;
	}

	struct wlf_scene_shadow_cache *cache = shadow->cache;
	const struct wlf_scene_shadow_slices *s = &cache->slices;
	const struct wlf_scene_shadow_margins *m = &shadow->margins;
	int sx[4], sy[4], dx[4], dy[4];
	slice_axis(sx, dx, cache->width, entry->node->state.width,
		s->left, s->right, m->left, m->right);
	slice_axis(sy, dy, cache->height, entry->node->state.height,
		s->top, s->bottom, m->top, m->bottom);
	for (int row = 0; row < 3; row++) {
		for (int col = 0; col < 3; col++) {
			if ((row == 1 && col == 1) || sx[col] == sx[col + 1] ||
					sy[row] == sy[row + 1] || dx[col] == dx[col + 1] ||
					dy[row] == dy[row + 1]) {
				continue;
			}
			struct wlf_render_texture_options options = {
				.texture = cache->texture,
				.src_box = { sx[col], sy[row], sx[col + 1] - sx[col], sy[row + 1] - sy[row] },
				.dst_box = { entry->x + dx[col], entry->y + dy[row],
					dx[col + 1] - dx[col], dy[row + 1] - dy[row] },
				.opacity = entry->node->state.opacity,
				.clip = &clip,
				.filter_mode = WLF_SCALE_FILTER_BILINEAR,
				.blend_mode = WLF_RENDER_BLEND_MODE_PREMULTIPLIED,
			};
			wlf_render_pass_add_texture(data->scene->texture_pass, data->target, &options);
		}
	}
	pixman_region32_fini(&clip);
}

static const struct wlf_scene_node_impl scene_node_impl = {
	.destroy = scene_node_destroy,
	.bounds = scene_node_bounds,
	.get_size = wlf_shape_node_common_get_size,
	.in_box = wlf_shape_node_common_in_box,
	.visibility = wlf_shape_node_common_visibility,
	.invisible = scene_node_invisible,
	.construct_render_list_iterator = wlf_scene_node_add_render_list_entry,
	.render = scene_node_render,
};

struct wlf_scene_shadow *wlf_scene_shadow_create(struct wlf_scene_node *parent, int x, int y,
		struct wlf_scene_shadow_cache *cache, int width, int height,
		const struct wlf_scene_shadow_margins *margins,
		float opacity) {
	if (!geometry_valid(width, height, margins) || !isfinite(opacity)) {
		return NULL;
	}

	struct wlf_scene_shadow *shadow = calloc(1, sizeof(*shadow));
	if (shadow == NULL) {
		return NULL;
	}

	wlf_linked_list_init(&shadow->cache_link);
	pixman_region32_init(&shadow->painted_region);
	wlf_scene_node_init(&shadow->base, &scene_node_impl, parent);
	shadow->width = width;
	shadow->height = height;
	shadow->margins = *margins;
	shadow->base.state.x = x;
	shadow->base.state.y = y;
	shadow->base.state.opacity = fminf(1, fmaxf(0, opacity));
	shadow_set_cache(shadow, cache);

	update_geometry(shadow, false);
	return shadow;
}

void wlf_scene_shadow_set_size(struct wlf_scene_shadow *shadow,
		int width, int height) {
	if (!geometry_valid(width, height, &shadow->margins) ||
			(shadow->width == width && shadow->height == height)) {
		return;
	}

	shadow->width = width;
	shadow->height = height;
	shadow->top_left_radius = clamp_radius(shadow->top_left_radius, width, height);
	shadow->top_right_radius = clamp_radius(shadow->top_right_radius, width, height);
	shadow->bottom_left_radius = clamp_radius(shadow->bottom_left_radius, width, height);
	shadow->bottom_right_radius = clamp_radius(shadow->bottom_right_radius, width, height);
	update_geometry(shadow, false);
}

void wlf_scene_shadow_set_margins(struct wlf_scene_shadow *shadow,
		const struct wlf_scene_shadow_margins *margins) {
	if (!geometry_valid(shadow->width, shadow->height, margins) ||
			memcmp(&shadow->margins, margins, sizeof(*margins)) == 0) {
		return;
	}

	shadow->margins = *margins;
	update_geometry(shadow, false);
}

void wlf_scene_shadow_set_corner_radius(struct wlf_scene_shadow *shadow,
		float top_left, float top_right,
		float bottom_left, float bottom_right) {
	top_left = clamp_radius(top_left, shadow->width, shadow->height);
	top_right = clamp_radius(top_right, shadow->width, shadow->height);
	bottom_left = clamp_radius(bottom_left, shadow->width, shadow->height);
	bottom_right = clamp_radius(bottom_right, shadow->width, shadow->height);

	if (shadow->top_left_radius == top_left &&
			shadow->top_right_radius == top_right &&
			shadow->bottom_left_radius == bottom_left &&
			shadow->bottom_right_radius == bottom_right) {
		return;
	}

	shadow->top_left_radius = top_left;
	shadow->top_right_radius = top_right;
	shadow->bottom_left_radius = bottom_left;
	shadow->bottom_right_radius = bottom_right;
	update_geometry(shadow, true);
}

void wlf_scene_shadow_set_inner_offset(struct wlf_scene_shadow *shadow,
		float inner_offset) {
	if (isfinite(inner_offset) && inner_offset >= 0 &&
			shadow->inner_offset != inner_offset) {
		shadow->inner_offset = inner_offset;
		update_geometry(shadow, true);
	}
}

void wlf_scene_shadow_set_opacity(struct wlf_scene_shadow *shadow, float opacity) {
	if (isfinite(opacity)) {
		wlf_scene_node_set_opacity(&shadow->base, opacity);
	}
}

void wlf_scene_shadow_set_cache(struct wlf_scene_shadow *shadow,
		struct wlf_scene_shadow_cache *cache) {
	if (shadow->cache == cache) {
		return;
	}

	shadow_set_cache(shadow, cache);
	wlf_scene_node_update(&shadow->base, NULL);
}

bool wlf_scene_node_is_shadow(const struct wlf_scene_node *node) {
	return node && node->impl == &scene_node_impl;
}

struct wlf_scene_shadow *wlf_scene_shadow_from_node(
		struct wlf_scene_node *node) {
	assert(wlf_scene_node_is_shadow(node));

	struct wlf_scene_shadow *shadow = wlf_container_of(node, shadow, base);
	return shadow;
}
