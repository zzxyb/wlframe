#include "wlf/pass/pixman/rect_pass.h"
#include "wlf/pass/pixman/render_target_info.h"
#include "wlf/utils/wlf_log.h"
#include "wlf/utils/wlf_utils.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static uint16_t clamp_channel(double value) {
	if (value <= 0.0) {
		return 0;
	}
	if (value >= 1.0) {
		return UINT16_MAX;
	}

	return (uint16_t)(value * UINT16_MAX + 0.5);
}

static void pixman_rect_pass_destroy(struct wlf_rect_pass *pass) {
	free(pass);
}

/* Composite only the clipped corner pixels through an antialiasing mask.
 * The remaining region can still use the unmasked solid fill. */
static void render_corner(pixman_image_t *dst, pixman_image_t *solid,
		pixman_region32_t *remaining, int x, int y, int width, int height,
		int corner, double radius) {
	bool right = corner & 1, bottom = corner & 2;
	int size = (int)ceil(radius);
	int cx = right ? x + width : x;
	int cy = bottom ? y + height : y;
	pixman_region32_t region;
	pixman_region32_init(&region);
	pixman_region32_intersect_rect(&region, remaining,
		right ? cx - size : cx, bottom ? cy - size : cy, size, size);
	int count;
	pixman_box32_t *boxes = pixman_region32_rectangles(&region, &count);
	for (int i = 0; i < count; i++) {
		const pixman_box32_t *b = &boxes[i];
		int w = b->x2 - b->x1, h = b->y2 - b->y1;
		pixman_image_t *mask = pixman_image_create_bits(PIXMAN_a8, w, h, NULL, 0);
		if (!mask) {
			wlf_log(WLF_ERROR, "failed to allocate pixman corner mask");
			continue;
		}
		uint8_t *row = (uint8_t *)pixman_image_get_data(mask);
		for (int j = 0; j < h; j++) {
			double dy = fmax(0, radius - fabs(b->y1 + j + 0.5 - cy));
			dy *= dy;
			for (int k = 0; k < w; k++) {
				double dx = fmax(0, radius - fabs(b->x1 + k + 0.5 - cx));
				dx *= dx;
				double coverage = radius + 0.5 - sqrt(sqrt(dx * dx + dy * dy));
				row[k] = (uint8_t)(255 * fmin(1, fmax(0, coverage)) + 0.5);
			}
			row += pixman_image_get_stride(mask);
		}
		pixman_image_composite32(PIXMAN_OP_OVER, solid, mask, dst,
			0, 0, 0, 0, b->x1, b->y1, w, h);
		pixman_image_unref(mask);
		pixman_region32_t drawn;
		pixman_region32_init_rect(&drawn, b->x1, b->y1, w, h);
		pixman_region32_subtract(remaining, remaining, &drawn);
		pixman_region32_fini(&drawn);
	}
	pixman_region32_fini(&region);
}

static void pixman_rect_pass_render(struct wlf_rect_pass *pass,
		struct wlf_render_target_info *render_target_info,
		const struct wlf_render_rect_options *options) {
	WLF_UNUSED(pass);

	if (!wlf_render_target_info_is_pixman(render_target_info)) {
		wlf_log(WLF_ERROR, "pixman rect pass requires a pixman render target");
		return;
	}

	struct wlf_pixman_render_target_info *target =
		wlf_pixman_render_target_info_from_info(render_target_info);
	if (target->buffer == NULL || target->buffer->image == NULL) {
		return;
	}

	double scale = render_target_info->scale;
	int x = (int)floor(options->box.x * scale);
	int y = (int)floor(options->box.y * scale);
	int width = (int)ceil((options->box.x + options->box.width) * scale) - x;
	int height = (int)ceil((options->box.y + options->box.height) * scale) - y;
	if (width <= 0 || height <= 0) {
		return;
	}

	pixman_region32_t rect_region;
	pixman_region32_init_rect(&rect_region, x, y, (uint32_t)width, (uint32_t)height);

	pixman_region32_t clipped_region;
	pixman_region32_init(&clipped_region);
	if (options->clip != NULL) {
		pixman_region32_t scaled_clip;
		pixman_region32_init(&scaled_clip);
		wlf_render_target_info_scale_region(render_target_info,
			options->clip, &scaled_clip);
		pixman_region32_intersect(&clipped_region, &rect_region, &scaled_clip);
		pixman_region32_fini(&scaled_clip);
	} else {
		pixman_region32_copy(&clipped_region, &rect_region);
	}

	if (!pixman_region32_not_empty(&clipped_region)) {
		goto out;
	}

	struct wlf_color color = wlf_color_clamp(&options->color);
	pixman_color_t pixman_color = {
		.red = clamp_channel(color.r * color.a),
		.green = clamp_channel(color.g * color.a),
		.blue = clamp_channel(color.b * color.a),
		.alpha = clamp_channel(color.a),
	};
	pixman_image_t *solid = pixman_image_create_solid_fill(&pixman_color);
	if (solid == NULL) {
		wlf_log(WLF_ERROR, "failed to create pixman solid fill");
		goto out;
	}

	bool rounded = false;
	for (int i = 0; i < 4; i++) {
		if (options->radii[i] > 0) {
			rounded = true;
			render_corner(target->buffer->image, solid, &clipped_region,
				x, y, width, height, i, options->radii[i] * scale);
		}
	}
	int nrects;
	pixman_box32_t *rects = pixman_region32_rectangles(&clipped_region, &nrects);
	pixman_op_t op = !rounded && options->blend_mode == WLF_RENDER_BLEND_MODE_NONE ?
		PIXMAN_OP_SRC : PIXMAN_OP_OVER;
	for (int i = 0; i < nrects; i++) {
		const pixman_box32_t *r = &rects[i];
		pixman_image_composite32(op, solid, NULL, target->buffer->image,
			0, 0, 0, 0, r->x1, r->y1, r->x2 - r->x1, r->y2 - r->y1);
	}

	pixman_image_unref(solid);

out:
	pixman_region32_fini(&clipped_region);
	pixman_region32_fini(&rect_region);
}

static const struct wlf_rect_pass_impl pixman_rect_pass_impl = {
	.destroy = pixman_rect_pass_destroy,
	.render = pixman_rect_pass_render,
};

struct wlf_rect_pass *wlf_pixman_rect_pass_create(void) {
	struct wlf_rect_pass *pass = malloc(sizeof(*pass));
	if (pass == NULL) {
		wlf_log_errno(WLF_ERROR, "failed to allocate wlf_rect_pass");
		return NULL;
	}

	wlf_rect_pass_init(pass, &pixman_rect_pass_impl);
	return pass;
}
