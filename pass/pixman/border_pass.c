#include "wlf/pass/pixman/border_pass.h"
#include "wlf/pass/pixman/render_target_info.h"

#include <math.h>
#include <stdlib.h>

static bool inside_corner(double x, double y, double radius, double exponent) {
	if (x < 0 || y < 0) {
		return false;
	}
	if (x >= radius || y >= radius) {
		return true;
	}
	double u = 1 - x / radius, v = 1 - y / radius;
	if (exponent == 4) {
		u *= u;
		v *= v;
		return u * u + v * v <= 1;
	}
	return pow(u, exponent) + pow(v, exponent) <= 1;
}

/* Measure distances to the nearest pair of edges in each quadrant. */
static uint8_t border_coverage(const struct wlf_render_border_options *options,
		double x, double y) {
	double width = options->box.width, height = options->box.height;
	double stroke = options->border_width;
	bool right = x >= width / 2, bottom = y >= height / 2;
	double radius = options->radii[right + 2 * bottom];
	double dx = right ? width - x : x, dy = bottom ? height - y : y;
	double exponent = options->corner_smoothness;

	/* Straight spans need no supersampling. */
	if (dx >= fmax(radius, stroke) + 0.5 || dy >= fmax(radius, stroke) + 0.5) {
		double edge = fmin(dx, dy);
		double outer = fmin(1, fmax(0, edge + 0.5));
		double hole = stroke < fmin(width, height) / 2 ?
			fmin(1, fmax(0, edge + 0.5 - stroke)) : 0;
		return lround((outer - hole) * 255);
	}

	/* Fractional box centers may split a pixel between quadrants. */
	int covered = 0;
	for (int sy = 0; sy < 4; sy++) {
		for (int sx = 0; sx < 4; sx++) {
			double px = x + (sx - 1.5) / 4, py = y + (sy - 1.5) / 4;
			double u = fmin(px, width - px), v = fmin(py, height - py);
			int corner = (px >= width / 2) + 2 * (py >= height / 2);
			double r = options->radii[corner];
			double inner = fmax(0, r - stroke);
			if (inside_corner(u, v, r, exponent) &&
					!inside_corner(u - stroke, v - stroke, inner, exponent)) {
				covered++;
			}
		}
	}
	return (covered * 255 + 8) / 16;
}

static bool pixman_border_pass_render(struct wlf_border_pass *pass,
		struct wlf_render_target_info *target,
		const struct wlf_render_border_options *options) {
	if (!wlf_render_target_info_is_pixman(target)) {
		return false;
	}
	struct wlf_pixman_render_target_info *info = wlf_pixman_render_target_info_from_info(target);
	if (!info->buffer || !info->buffer->image) {
		return false;
	}
	const struct wlf_color *c = &options->color;
	pixman_color_t color = {
		.red = lround(c->r * c->a * UINT16_MAX),
		.green = lround(c->g * c->a * UINT16_MAX),
		.blue = lround(c->b * c->a * UINT16_MAX),
		.alpha = lround(c->a * UINT16_MAX),
	};
	pixman_image_t *fill = pixman_image_create_solid_fill(&color);
	if (!fill) {
		return false;
	}
	int count;
	const pixman_box32_t *boxes = pixman_region32_rectangles(options->clip, &count);
	for (int i = 0; i < count; i++) {
		const pixman_box32_t *b = &boxes[i];
		int w = b->x2 - b->x1, h = b->y2 - b->y1;
		pixman_image_t *mask = pixman_image_create_bits(PIXMAN_a8, w, h, NULL, 0);
		if (!mask) {
			pixman_image_unref(fill);
			return false;
		}
		uint8_t *row = (uint8_t *)pixman_image_get_data(mask);
		for (int y = 0; y < h; y++) {
			for (int x = 0; x < w; x++) {
				row[x] = border_coverage(options, b->x1 + x + 0.5 - options->box.x,
					b->y1 + y + 0.5 - options->box.y);
			}
			row += pixman_image_get_stride(mask);
		}
		pixman_image_composite32(PIXMAN_OP_OVER, fill, mask, info->buffer->image,
			0, 0, 0, 0, b->x1, b->y1, w, h);
		pixman_image_unref(mask);
	}
	pixman_image_unref(fill);
	return true;
}

static void pixman_border_pass_destroy(struct wlf_border_pass *pass) {
	free(pass);
}

static const struct wlf_border_pass_impl pixman_border_pass_impl = {
	.destroy = pixman_border_pass_destroy,
	.render = pixman_border_pass_render,
};

struct wlf_border_pass *wlf_pixman_border_pass_create(void) {
	struct wlf_border_pass *pass = malloc(sizeof(*pass));
	if (pass) {
		wlf_border_pass_init(pass, &pixman_border_pass_impl);
	}
	return pass;
}
