#include "pass/pixman/blur.h"
#include "wlf/pass/pixman/render_target_info.h"
#include "wlf/texture/pixman/texture.h"

#include <stdlib.h>

/* Views keep transforms, sampling modes and clipping private to this copy. */
static pixman_image_t *image_view(pixman_image_t *image) {
	return pixman_image_create_bits_no_clear(pixman_image_get_format(image),
		pixman_image_get_width(image), pixman_image_get_height(image),
		pixman_image_get_data(image), pixman_image_get_stride(image));
}

bool wlf_pixman_blit(struct wlf_render_target_info *target,
		const struct wlf_blit_texture_options *options) {
	struct wlf_pixman_texture *src = wlf_pixman_texture_from_texture(options->texture);
	struct wlf_pixman_texture *dst = wlf_pixman_texture_from_texture(options->dst_texture);
	struct wlf_pixman_buffer *buffer = wlf_pixman_render_target_info_from_info(target)->buffer;
	if (!src || !dst || !src->image || !dst->image ||
			pixman_image_get_data(src->image) == pixman_image_get_data(dst->image) ||
			pixman_image_get_data(dst->image) == pixman_image_get_data(buffer->image)) {
		return false;
	}
	pixman_image_t *src_image = image_view(src->image);
	pixman_image_t *dst_image = image_view(dst->image);
	bool ok = false;
	if (src_image && dst_image) {
		const struct wlf_rect *s = &options->src_box, *d = &options->dst_box;
		int dx = d->width < 0 ? d->x + d->width : d->x;
		int dy = d->height < 0 ? d->y + d->height : d->y;
		double sx = (double)s->width / d->width;
		double sy = (double)s->height / d->height;
		/* Map local destination pixel centers into source texture coordinates. */
		pixman_f_transform_t mapping = { .m = {
			{sx, 0, s->x + (dx - d->x) * sx},
			{0, sy, s->y + (dy - d->y) * sy},
			{0, 0, 1},
		} };
		pixman_transform_t transform;
		if (pixman_transform_from_pixman_f_transform(&transform, &mapping) &&
				pixman_image_set_transform(src_image, &transform) &&
				pixman_image_set_filter(src_image,
					options->filter_mode == WLF_SCALE_FILTER_NEAREST ?
					PIXMAN_FILTER_NEAREST : PIXMAN_FILTER_BILINEAR, NULL, 0)) {
			pixman_image_set_repeat(src_image, PIXMAN_REPEAT_PAD);
			pixman_image_composite32(PIXMAN_OP_SRC, src_image, NULL, dst_image,
				0, 0, 0, 0, dx, dy, abs(d->width), abs(d->height));
			ok = true;
		}
	}
	if (src_image != NULL) {
		pixman_image_unref(src_image);
	}
	if (dst_image != NULL) {
		pixman_image_unref(dst_image);
	}
	return ok;
}
