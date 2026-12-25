#include "pass/shadow.h"
#include "wlf/renderer/pixman/renderer.h"
#include "wlf/texture/pixman/texture.h"

#include <math.h>
#include <stdlib.h>

static double smooth_step(double t) {
	t = fmin(1, fmax(0, t));
	return t * t * (3 - 2 * t);
}

/* Distance along the ray to a fourth-order superellipse, as for the
 * rounded rectangle and border. Straight sections use the nearest edge. */
static double shadow_distance(double x, double y, double radius) {
	x += radius;
	y += radius;
	if (x <= 0 || y <= 0) {
		return fmax(x, y) - radius;
	}
	double length = hypot(x, y);
	double norm = sqrt(sqrt(x * x * x * x + y * y * y * y));
	return length * (1 - radius / norm);
}

struct wlf_texture *wlf_pixman_shadow_texture_create(struct wlf_renderer *renderer,
		const struct wlf_shadow_options *options) {
	int width = options->width, height = options->height;
	pixman_image_t *image = pixman_image_create_bits(PIXMAN_a8r8g8b8,
		width, height, NULL, 0);
	if (!image) {
		return NULL;
	}
	struct wlf_pixman_texture *texture = wlf_pixman_texture_create(
		wlf_pixman_renderer_from_renderer(renderer), WLF_FORMAT_ARGB8888, width, height);
	if (!texture) {
		pixman_image_unref(image);
		return NULL;
	}
	texture->image = image;
	uint32_t *pixels = pixman_image_get_data(image);
	size_t stride = pixman_image_get_stride(image) / sizeof(*pixels);
	struct wlf_color c = options->color;
	double fade = options->fade_end;
	double ramp = fmin(fade, 42 * 1.25);
	for (int y = 0; y < height; y++) {
		int dy = y - options->center_y;
		for (int x = 0; x < width; x++) {
			int dx = x - options->center_x;
			int corner = (dy >= 0 ? 2 : 0) + (dx >= 0);
			double dist = shadow_distance(abs(dx) - options->half_size,
				abs(dy) - options->half_size, options->radii[corner]);
			double d = fmax(0, dist);
			/* Narrow contact shadow and a wider ambient falloff. */
			double alpha = 0.42 * exp(-0.5 * d * d / (13 * 13)) +
				0.26 * exp(-0.5 * d * d / (42 * 42));
			double edge = fmin(fmin(x, width - 1 - x), fmin(y, height - 1 - y)) + 0.5;
			alpha *= c.a * smooth_step(dist + options->inner_offset) *
				smooth_step((fade - d) / ramp) * smooth_step(edge / 8);
			double a = 255 * alpha;
			pixels[(size_t)y * stride + x] = (uint32_t)lround(a) << 24 |
				(uint32_t)lround(c.r * a) << 16 | (uint32_t)lround(c.g * a) << 8 |
				(uint32_t)lround(c.b * a);
		}
	}
	return &texture->wlf_texture;
}
