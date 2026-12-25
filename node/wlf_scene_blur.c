#include "wlf/node/wlf_scene_blur.h"
#include "wlf/pass/wlf_blur_pass.h"
#include "wlf/scene/wlf_scene.h"
#include "wlf/window/wlf_window.h"
#include "wlf/utils/wlf_log.h"
#include "wlf_shape_node_common.h"

#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static void clear_capture(struct wlf_scene_blur *blur) {
	if (blur->capture) {
		wlf_linked_list_remove(&blur->renderer_destroy.link);
		wlf_texture_destroy(blur->capture);
		blur->capture = NULL;
	}
	blur->capture_dirty = true;
}

static void renderer_destroyed(struct wlf_listener *listener, void *data) {
	struct wlf_scene_blur *blur = wlf_container_of(listener, blur, renderer_destroy);
	clear_capture(blur);
}

static void blur_destroy(struct wlf_scene_node *node) {
	struct wlf_scene_blur *blur = wlf_scene_blur_from_node(node);
	clear_capture(blur);
	if (blur->buffer) {
		wlf_buffer_unlock(blur->buffer);
	}
	free(blur);
}

static bool blur_invisible(struct wlf_scene_node *node) {
	struct wlf_scene_blur *blur = wlf_scene_blur_from_node(node);
	return wlf_shape_node_common_invisible(node) ||
		(blur->source == WLF_SCENE_BLUR_SOURCE_BUFFER && !blur->buffer);
}

int wlf_scene_blur_get_damage_expansion(const struct wlf_scene_blur *blur, float scale) {
	if (!isfinite(scale) || scale <= 0) {
		return 0;
	}
	int multiplier = (1 << (blur->iterations + 2)) - 1;
	return fminf(4096, ceilf(blur->offset * scale * multiplier) + 8);
}

void wlf_scene_blur_prepare(struct wlf_scene_blur *blur, int x, int y,
		pixman_region32_t *remaining) {
	if (blur->source != WLF_SCENE_BLUR_SOURCE_BACKDROP ||
			!pixman_region32_not_empty(&blur->base.state.visible)) {
		return;
	}
	struct wlf_window *window = blur->base.scene->window;
	double scale = window->state.scale;
	if (!isfinite(scale) || scale <= 0) {
		return;
	}
	/* The first downsample also reads beyond the filter's padded box. */
	double pad = ceil((wlf_scene_blur_get_damage_expansion(blur, scale) +
		ceil(blur->offset * scale * 0.5) + 2) / scale);
	int x1 = fmax(0, x - pad), y1 = fmax(0, y - pad);
	int x2 = fmin(window->state.geometry.width, x + pad + blur->width);
	int y2 = fmin(window->state.geometry.height, y + pad + blur->height);
	struct wlf_rect box = {x1, y1, x2 - x1, y2 - y1};
	if (memcmp(&box, &blur->sample_box, sizeof(box)) != 0) {
		blur->sample_box = box;
		blur->capture_dirty = true;
	}
	pixman_region32_union_rect(remaining, remaining, x1, y1, box.width, box.height);
}

static struct wlf_rect scale_box(struct wlf_rect box, double scale) {
	double x = round(box.x * scale), y = round(box.y * scale);
	double width = round(((double)box.x + box.width) * scale) - x;
	double height = round(((double)box.y + box.height) * scale) - y;
	if (x < INT32_MIN || y < INT32_MIN || x > INT32_MAX || y > INT32_MAX ||
			width > INT32_MAX || height > INT32_MAX) {
		return (struct wlf_rect){0};
	}
	return (struct wlf_rect){x, y, width, height};
}

static bool update_capture(struct wlf_scene_blur *blur, const struct wlf_render_data *data,
		struct wlf_render_blur_buffer_options *options) {
	struct wlf_render_target_info *target = data->target;
	struct wlf_rect box = scale_box(blur->sample_box, target->scale);
	box.width = fmin(box.width, target->buffer_width - box.x);
	box.height = fmin(box.height, target->buffer_height - box.y);
	if (blur->capture && (blur->capture->width != (uint32_t)box.width ||
			blur->capture->height != (uint32_t)box.height ||
			blur->capture->renderer != data->scene->window->state.renderer)) {
		clear_capture(blur);
	}
	bool first = !blur->capture;
	pixman_region32_t damage;
	pixman_region32_init(&damage);
	wlf_render_target_info_scale_region(target, &data->damage, &damage);
	bool ok = wlf_render_pass_update_blur_capture(target, &blur->capture, &box,
		blur->capture_dirty ? NULL : &damage);
	pixman_region32_fini(&damage);
	if (!ok) {
		blur->capture_dirty = true;
		return false;
	}
	if (first) {
		wlf_signal_add(&blur->capture->renderer->events.destroy, &blur->renderer_destroy);
	}
	blur->capture_dirty = false;
	int pad = wlf_scene_blur_get_damage_expansion(blur, target->scale);
	options->padding = pad;
	options->offset *= target->scale;
	options->texture = blur->capture;
	options->src_box = (struct wlf_frect){
		options->dst_box.x - box.x - pad, options->dst_box.y - box.y - pad,
		options->dst_box.width + 2.0 * pad, options->dst_box.height + 2.0 * pad,
	};
	return true;
}

static void blur_render(struct wlf_render_list_entry *entry, const struct wlf_render_data *data) {
	struct wlf_scene_blur *blur = wlf_scene_blur_from_node(entry->node);
	if (blur_invisible(entry->node)) {
		return;
	}
	double scale = data->target->scale;
	struct wlf_render_blur_buffer_options options = {
		.dst_box = scale_box((struct wlf_rect){entry->x, entry->y,
			entry->node->state.width, entry->node->state.height}, scale),
		.alpha = &entry->node->state.opacity,
		.iterations = blur->iterations,
		.offset = blur->offset,
		.saturation = blur->saturation,
		.brightness = blur->brightness,
		.tint = blur->tint,
		.noise_amount = blur->noise_amount,
		.material_contrast = blur->material_contrast,
	};
	for (int i = 0; i < 4; i++) {
		options.radii[i] = blur->radii[i] * scale;
	}

	pixman_region32_t region, clip;
	bool visible = wlf_scene_node_init_render_region(entry, data, &region);
	pixman_region32_init(&clip);
	/* Update the cache at this exact stacking position, before this panel
	 * or any foreground node can contribute to its own backdrop. */
	if (blur->source == WLF_SCENE_BLUR_SOURCE_BACKDROP) {
		const struct wlf_rect *b = &blur->sample_box;
		pixman_box32_t sample = {b->x, b->y, b->x + b->width, b->y + b->height};
		if (!visible && pixman_region32_contains_rectangle(&data->damage, &sample) == PIXMAN_REGION_OUT) {
			goto out;
		}
		if (!update_capture(blur, data, &options)) {
			wlf_log(WLF_ERROR, "Failed to capture blur backdrop");
			goto out;
		}
	} else if (visible) {
		options.texture = wlf_texture_from_buffer(data->scene->window->state.renderer, blur->buffer);
	}
	if (visible) {
		wlf_render_target_info_scale_region(data->target, &region, &clip);
		options.clip = &clip;
		if (!wlf_render_pass_add_blur(data->target, &options)) {
			wlf_log(WLF_ERROR, "Failed to render blur");
		}
	}
	if (blur->source == WLF_SCENE_BLUR_SOURCE_BUFFER) {
		wlf_texture_destroy(options.texture);
	}
out:
	pixman_region32_fini(&region);
	pixman_region32_fini(&clip);
}

static const struct wlf_scene_node_impl blur_impl = {
	.destroy = blur_destroy,
	.get_size = wlf_shape_node_common_get_size,
	.invisible = blur_invisible,
	.visibility = wlf_shape_node_common_visibility,
	.bounds = wlf_shape_node_common_bounds,
	.in_box = wlf_shape_node_common_in_box,
	.construct_render_list_iterator = wlf_scene_node_add_render_list_entry,
	.render = blur_render,
};

bool wlf_scene_node_is_blur(const struct wlf_scene_node *node) {
	return node && node->impl == &blur_impl;
}

struct wlf_scene_blur *wlf_scene_blur_from_node(struct wlf_scene_node *node) {
	assert(wlf_scene_node_is_blur(node));
	struct wlf_scene_blur *blur = wlf_container_of(node, blur, base);
	return blur;
}

static void update_size(struct wlf_scene_blur *blur) {
	bool native = blur->buffer && (!blur->width || !blur->height);
	blur->base.state.width = native ? blur->buffer->width : (uint32_t)blur->width;
	blur->base.state.height = native ? blur->buffer->height : (uint32_t)blur->height;
	wlf_scene_node_update(&blur->base, NULL);
}

struct wlf_scene_blur *wlf_scene_blur_create(struct wlf_scene_node *parent,
		int x, int y, int width, int height) {
	if (width < 0 || height < 0) {
		return NULL;
	}
	struct wlf_scene_blur *blur = calloc(1, sizeof(*blur));
	if (!blur) {
		return NULL;
	}
	wlf_scene_node_init(&blur->base, &blur_impl, parent);
	blur->base.state.x = x;
	blur->base.state.y = y;
	blur->width = width;
	blur->height = height;
	blur->renderer_destroy.notify = renderer_destroyed;
	blur->source = WLF_SCENE_BLUR_SOURCE_BACKDROP;
	blur->capture_dirty = true;
	blur->iterations = 4;
	blur->offset = 1.8f;
	blur->saturation = 1.35f;
	blur->brightness = 1.06f;
	blur->noise_amount = 0.02f;
	blur->material_contrast = 0.04f;
	blur->tint = (struct wlf_color){.r = 1, .g = 1, .b = 1, .a = 0.14};
	update_size(blur);
	return blur;
}

void wlf_scene_blur_set_buffer(struct wlf_scene_blur *blur, struct wlf_buffer *buffer) {
	if (buffer) {
		wlf_buffer_lock(buffer);
	}
	if (blur->buffer) {
		wlf_buffer_unlock(blur->buffer);
	}
	clear_capture(blur);
	blur->source = WLF_SCENE_BLUR_SOURCE_BUFFER;
	blur->buffer = buffer;
	update_size(blur);
}

void wlf_scene_blur_set_backdrop(struct wlf_scene_blur *blur) {
	if (blur->source == WLF_SCENE_BLUR_SOURCE_BACKDROP) {
		return;
	}
	if (blur->buffer) {
		wlf_buffer_unlock(blur->buffer);
		blur->buffer = NULL;
	}
	blur->source = WLF_SCENE_BLUR_SOURCE_BACKDROP;
	update_size(blur);
}

void wlf_scene_blur_set_size(struct wlf_scene_blur *blur, int width, int height) {
	if (width < 0 || height < 0 || (blur->width == width && blur->height == height)) {
		return;
	}
	blur->width = width;
	blur->height = height;
	update_size(blur);
}

void wlf_scene_blur_set_corner_radius(struct wlf_scene_blur *blur,
		float top_left, float top_right, float bottom_left, float bottom_right) {
	float radii[] = {top_left, top_right, bottom_left, bottom_right};
	for (int i = 0; i < 4; i++) {
		if (!isfinite(radii[i]) || radii[i] < 0) {
			return;
		}
	}
	if (memcmp(blur->radii, radii, sizeof(radii)) != 0) {
		memcpy(blur->radii, radii, sizeof(radii));
		wlf_scene_node_update(&blur->base, NULL);
	}
}

void wlf_scene_blur_set_blur(struct wlf_scene_blur *blur, int iterations, float offset) {
	if (!isfinite(offset) || offset < 0) {
		return;
	}
	iterations = iterations > 0 ? fmin(iterations, WLF_BLUR_BUFFER_MAX_PASSES) : 4;
	offset = offset > 0 ? offset : 1.8f;
	if (blur->iterations != iterations || blur->offset != offset) {
		blur->iterations = iterations;
		blur->offset = offset;
		wlf_scene_node_update(&blur->base, NULL);
	}
}

void wlf_scene_blur_set_appearance(struct wlf_scene_blur *blur,
		float saturation, float brightness, const struct wlf_color *tint) {
	if (!isfinite(saturation) || !isfinite(brightness) || !tint) {
		return;
	}
	blur->saturation = saturation;
	blur->brightness = brightness;
	blur->tint = wlf_color_clamp(tint);
	wlf_scene_node_update(&blur->base, NULL);
}

void wlf_scene_blur_set_noise(struct wlf_scene_blur *blur, float amount) {
	if (isfinite(amount) && blur->noise_amount != fmaxf(0, amount)) {
		blur->noise_amount = fmaxf(0, amount);
		wlf_scene_node_update(&blur->base, NULL);
	}
}

void wlf_scene_blur_set_material_contrast(struct wlf_scene_blur *blur, float contrast) {
	if (isfinite(contrast) && blur->material_contrast != fmaxf(0, contrast)) {
		blur->material_contrast = fmaxf(0, contrast);
		wlf_scene_node_update(&blur->base, NULL);
	}
}
