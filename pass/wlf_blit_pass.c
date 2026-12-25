#include "wlf/pass/wlf_blit_pass.h"

static bool valid_box(const struct wlf_texture *texture, const struct wlf_rect *box) {
	int64_t x2 = (int64_t)box->x + box->width;
	int64_t y2 = (int64_t)box->y + box->height;
	return box->width && box->height && box->x >= 0 && box->y >= 0 &&
		(uint32_t)box->x <= texture->width && (uint32_t)box->y <= texture->height &&
		x2 >= 0 && y2 >= 0 && x2 <= texture->width && y2 <= texture->height &&
		x2 <= INT32_MAX && y2 <= INT32_MAX;
}

bool wlf_render_pass_blit(struct wlf_render_target_info *target,
		const struct wlf_blit_texture_options *options) {
	if (!target || !target->impl->blit || !options || !options->texture ||
			!options->dst_texture || options->texture == options->dst_texture ||
			options->texture->renderer != options->dst_texture->renderer ||
			options->texture->renderer != target->impl->get_renderer(target) ||
			(options->filter_mode != WLF_SCALE_FILTER_BILINEAR &&
			 options->filter_mode != WLF_SCALE_FILTER_NEAREST) ||
			!valid_box(options->texture, &options->src_box) ||
			!valid_box(options->dst_texture, &options->dst_box)) {
		return false;
	}
	return target->impl->blit(target, options);
}
