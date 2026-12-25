#include "wlf/pass/wlf_blur_pass.h"

#include <limits.h>
#include <math.h>

bool wlf_render_pass_update_blur_capture(struct wlf_render_target_info *target,
		struct wlf_texture **texture, const struct wlf_rect *box,
		const pixman_region32_t *damage) {
	if (!target || !target->impl->capture || !texture) {
		return false;
	}
	struct wlf_rect full = {0, 0, target->buffer_width, target->buffer_height};
	if (!box) {
		box = &full;
	}
	if (box->width <= 0 || box->height <= 0 || box->x < 0 || box->y < 0 ||
			(int64_t)box->x + box->width > full.width ||
			(int64_t)box->y + box->height > full.height) {
		return false;
	}
	if (*texture && ((*texture)->width != (uint32_t)box->width ||
			(*texture)->height != (uint32_t)box->height ||
			(*texture)->renderer != target->impl->get_renderer(target))) {
		return false;
	}
	pixman_region32_t clip;
	pixman_region32_init_rect(&clip, box->x, box->y, box->width, box->height);
	if (*texture && damage) {
		pixman_region32_intersect(&clip, &clip, damage);
	}
	struct wlf_texture *updated = *texture;
	if (pixman_region32_not_empty(&clip)) {
		updated = target->impl->capture(target, *texture, box, &clip);
	}
	pixman_region32_fini(&clip);
	if (!updated) {
		return false;
	}
	*texture = updated;
	return true;
}

struct wlf_texture *wlf_render_pass_capture_blur(struct wlf_render_target_info *target) {
	struct wlf_texture *texture = NULL;
	wlf_render_pass_update_blur_capture(target, &texture, NULL, NULL);
	return texture;
}

static struct wlf_blur_mapping source_mapping(const struct wlf_render_blur_buffer_options *o) {
	/* Inverse output transform maps destination UVs back into the source. */
	static const struct wlf_blur_mapping transforms[] = {
		{{1, 0, 0}, {0, 1, 0}}, {{0, 1, 0}, {-1, 0, 1}},
		{{-1, 0, 1}, {0, -1, 1}}, {{0, -1, 1}, {1, 0, 0}},
		{{-1, 0, 1}, {0, 1, 0}}, {{0, 1, 0}, {1, 0, 0}},
		{{1, 0, 0}, {0, -1, 1}}, {{0, -1, 1}, {-1, 0, 1}},
	};
	struct wlf_blur_mapping m = transforms[o->transform];
	for (int i = 0; i < 3; i++) {
		m.x[i] *= o->src_box.width / o->texture->width;
		m.y[i] *= o->src_box.height / o->texture->height;
	}
	m.x[2] += o->src_box.x / o->texture->width;
	m.y[2] += o->src_box.y / o->texture->height;
	return m;
}

bool wlf_render_pass_add_blur(struct wlf_render_target_info *target,
		const struct wlf_render_blur_buffer_options *options) {
	if (!target || !target->impl->add_blur || !options || !options->texture ||
			options->texture->renderer != target->impl->get_renderer(target)) {
		return false;
	}
	struct wlf_render_blur_buffer_options o = *options;
	const struct wlf_rect *dst = &o.dst_box;
	if (dst->width <= 0 || dst->height <= 0 || o.padding < 0 || o.padding > 4096 ||
			dst->width > INT_MAX - 2 * o.padding || dst->height > INT_MAX - 2 * o.padding ||
			(int64_t)dst->x + dst->width > INT_MAX || (int64_t)dst->y + dst->height > INT_MAX ||
			(unsigned)o.transform > WLF_OUTPUT_TRANSFORM_FLIPPED_270 ||
			!isfinite(o.src_box.x) || !isfinite(o.src_box.y) ||
			!isfinite(o.src_box.width) || !isfinite(o.src_box.height) ||
			!isfinite(o.offset) || o.offset < 0 || !isfinite(o.saturation) ||
			!isfinite(o.brightness) || !isfinite(o.noise_amount) ||
			!isfinite(o.material_contrast) || (o.alpha && !isfinite(*o.alpha)) ||
			!isfinite(o.tint.r) || !isfinite(o.tint.g) || !isfinite(o.tint.b) ||
			!isfinite(o.tint.a)) {
		return false;
	}
	if (o.src_box.width <= 0 || o.src_box.height <= 0) {
		o.src_box = (struct wlf_frect){0, 0, o.texture->width, o.texture->height};
	}
	int side = dst->width < dst->height ? dst->width : dst->height;
	o.iterations = o.iterations > 0 ? o.iterations : 4;
	if (o.iterations > WLF_BLUR_BUFFER_MAX_PASSES) {
		o.iterations = WLF_BLUR_BUFFER_MAX_PASSES;
	}
	while (o.iterations > 1 && (side >> (o.iterations + 1)) == 0) {
		o.iterations--;
	}
	o.offset = o.offset > 0 ? o.offset : 1.8f;
	o.saturation = o.saturation != 0 ? o.saturation : 1.35f;
	o.brightness = o.brightness != 0 ? o.brightness : 1.06f;
	o.tint = wlf_color_clamp(&o.tint);
	float alpha = o.alpha ? fminf(1, fmaxf(0, *o.alpha)) : 1;
	o.alpha = &alpha;
	for (int i = 0; i < 4; i++) {
		o.radii[i] = isfinite(o.radii[i]) ? fminf(side * 0.5f, fmaxf(0, o.radii[i])) : 0;
	}
	pixman_region32_t clip;
	pixman_region32_init_rect(&clip, dst->x, dst->y, dst->width, dst->height);
	pixman_region32_intersect_rect(&clip, &clip, 0, 0, target->buffer_width, target->buffer_height);
	if (o.clip) {
		pixman_region32_intersect(&clip, &clip, o.clip);
	}
	o.clip = &clip;
	struct wlf_blur_mapping mapping = source_mapping(&o);
	bool ok = !pixman_region32_not_empty(&clip) || target->impl->add_blur(target, &o, &mapping);
	pixman_region32_fini(&clip);
	return ok;
}
