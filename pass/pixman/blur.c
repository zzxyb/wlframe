#include "pass/pixman/blur.h"
#include "wlf/pass/pixman/render_target_info.h"
#include "wlf/texture/pixman/texture.h"

#include <math.h>
#include <stdlib.h>

struct level {
	int width, height;
	uint32_t *pixels;
};

static bool allocate(struct level *l, int width, int height) {
	if (width <= 0 || height <= 0 || (size_t)width > SIZE_MAX / 4 / height) {
		return false;
	}
	*l = (struct level){width, height, calloc((size_t)width * height, 4)};
	return l->pixels != NULL;
}

/* Pixel centers and clamp-to-edge match the GLES bilinear sampler. */
static void sample(const struct level *l, float x, float y, float out[4]) {
	x = fminf(fmaxf(x - .5f, 0), l->width - 1);
	y = fminf(fmaxf(y - .5f, 0), l->height - 1);
	int x0 = floorf(x), y0 = floorf(y);
	int x1 = x0 + 1 < l->width ? x0 + 1 : x0;
	int y1 = y0 + 1 < l->height ? y0 + 1 : y0;
	float fx = x - x0, fy = y - y0;
	uint32_t p[4] = {l->pixels[(size_t)y0 * l->width + x0], l->pixels[(size_t)y0 * l->width + x1],
		l->pixels[(size_t)y1 * l->width + x0], l->pixels[(size_t)y1 * l->width + x1]};
	for (int c = 0; c < 4; c++) {
		float a = (p[0] >> (c * 8)) & 255, b = (p[1] >> (c * 8)) & 255;
		float d = (p[2] >> (c * 8)) & 255, e = (p[3] >> (c * 8)) & 255;
		out[c] = ((a * (1 - fx) + b * fx) * (1 - fy) + (d * (1 - fx) + e * fx) * fy) / 255.f;
	}
}

static uint32_t pack(const float color[4]) {
	uint32_t pixel = 0;
	for (int c = 0; c < 4; c++) {
		pixel |= (uint32_t)lrintf(fminf(1, fmaxf(0, color[c])) * 255) << (c * 8);
	}
	return pixel;
}

static void filter(const struct level *src, struct level *dst, bool up,
		float offset, const struct wlf_blur_mapping *map) {
	static const float down[5][3] = {{0, 0, 4}, {-1, -1, 1}, {1, 1, 1}, {1, -1, 1}, {-1, 1, 1}};
	static const float upwards[8][3] = {{-2, 0, 1}, {-1, 1, 2}, {0, 2, 1}, {1, 1, 2}, {2, 0, 1},
		{1, -1, 2}, {0, -2, 1}, {-1, -1, 2}};
	const float (*taps)[3] = up ? upwards : down;
	for (int y = 0; y < dst->height; y++) {
		for (int x = 0; x < dst->width; x++) {
			float u = (x + .5f) / dst->width, v = (y + .5f) / dst->height;
			float sx = (map->x[0] * u + map->x[1] * v + map->x[2]) * src->width;
			float sy = (map->y[0] * u + map->y[1] * v + map->y[2]) * src->height;
			float sum[4] = {0};
			for (int t = 0; t < (up ? 8 : 5); t++) {
				float color[4];
				sample(src, sx + taps[t][0] * .5f * offset, sy + taps[t][1] * .5f * offset, color);
				for (int c = 0; c < 4; c++) {
					sum[c] += color[c] * taps[t][2] / (up ? 12.f : 8.f);
				}
			}
			dst->pixels[(size_t)y * dst->width + x] = pack(sum);
		}
	}
}

static float smooth(float a, float b, float x) {
	float t = fminf(1, fmaxf(0, (x - a) / (b - a)));
	return t * t * (3 - 2 * t);
}

static float coverage(const struct wlf_render_blur_buffer_options *o, int x, int y) {
	float dx = x + 0.5f, dy = y + 0.5f;
	int corner = (dx >= o->dst_box.width * 0.5f) + 2 * (dy >= o->dst_box.height * 0.5f);
	float r = o->radii[corner];
	float u = r - fminf(dx, o->dst_box.width - dx);
	float v = r - fminf(dy, o->dst_box.height - dy);
	if (u <= 0 || v <= 0) {
		return 1;
	}
	u *= u;
	v *= v;
	return fminf(1, fmaxf(0, 0.5f + r - sqrtf(sqrtf(u * u + v * v))));
}

bool wlf_pixman_add_blur(struct wlf_render_target_info *target,
		const struct wlf_render_blur_buffer_options *o, const struct wlf_blur_mapping *map) {
	struct wlf_pixman_buffer *buffer = wlf_pixman_render_target_info_from_info(target)->buffer;
	struct wlf_pixman_texture *texture = wlf_pixman_texture_from_texture(o->texture);
	if (!texture || !texture->image || !buffer->image) {
		return false;
	}
	bool ok = false;
	struct level source = {0}, levels[WLF_BLUR_BUFFER_MAX_PASSES + 1] = {0};
	pixman_image_t *image = texture->image;
	int sw = o->texture->width, sh = o->texture->height;
	/* Ignore any transform left on the source by the texture pass. */
	pixman_image_t *copy = NULL;
	if (pixman_image_get_format(image) == PIXMAN_a8r8g8b8 &&
			pixman_image_get_stride(image) == sw * 4) {
		source = (struct level){sw, sh, pixman_image_get_data(image)};
	} else {
		copy = pixman_image_create_bits(PIXMAN_a8r8g8b8, sw, sh, NULL, 0);
		if (!copy) {
			return false;
		}
		pixman_image_t *view = pixman_image_create_bits_no_clear(pixman_image_get_format(image),
			sw, sh, pixman_image_get_data(image), pixman_image_get_stride(image));
		if (!view) {
			goto done;
		}
		pixman_image_composite32(PIXMAN_OP_SRC, view, NULL, copy, 0, 0, 0, 0, 0, 0, sw, sh);
		pixman_image_unref(view);
		source = (struct level){sw, sh, pixman_image_get_data(copy)};
	}
	int width = o->dst_box.width + 2 * o->padding;
	int height = o->dst_box.height + 2 * o->padding;
	const struct wlf_blur_mapping identity = {{1, 0, 0}, {0, 1, 0}};
	for (int i = 0; i <= o->iterations; i++) {
		width = width > 1 ? width / 2 : 1;
		height = height > 1 ? height / 2 : 1;
		if (!allocate(&levels[i], width, height)) {
			goto done;
		}
		filter(i ? &levels[i - 1] : &source, &levels[i], false, o->offset, i ? &identity : map);
	}
	for (int i = o->iterations; i > 0; i--) {
		filter(&levels[i], &levels[i - 1], true, o->offset, &identity);
	}

	int count;
	const pixman_box32_t *boxes = pixman_region32_rectangles(o->clip, &count);
	const float tint[] = {o->tint.b, o->tint.g, o->tint.r};
	for (int i = 0; i < count; i++) {
		const pixman_box32_t *b = &boxes[i];
		int w = b->x2 - b->x1, h = b->y2 - b->y1;
		pixman_image_t *result = pixman_image_create_bits(PIXMAN_a8r8g8b8, w, h, NULL, 0);
		if (!result) {
			goto done;
		}
		uint32_t *pixels = pixman_image_get_data(result);
		for (int j = 0; j < h; j++) {
			int y = b->y1 + j - o->dst_box.y;
			for (int k = 0; k < w; k++) {
				int x = b->x1 + k - o->dst_box.x;
				float color[4];
				sample(&levels[0],
					(x + .5f + o->padding) * levels[0].width / (o->dst_box.width + 2 * o->padding),
					(y + .5f + o->padding) * levels[0].height / (o->dst_box.height + 2 * o->padding),
					color);
				float luma = color[2] * .2126f + color[1] * .7152f + color[0] * .0722f;
				for (int c = 0; c < 3; c++) {
					color[c] = (luma + (color[c] - luma) * o->saturation) * o->brightness;
				}
				for (int c = 0; c < 3; c++) {
					color[c] = color[c] * (1 - o->tint.a) + tint[c] * color[3] * o->tint.a;
				}
				luma = color[2] * .2126f + color[1] * .7152f + color[0] * .0722f;
				float contrast = smooth(.5f, .95f, luma) - (1 - smooth(.05f, .5f, luma));
				float adjustment = -contrast * o->material_contrast;
				if (o->noise_amount > 0) {
					float noise = sinf(x * 12.9898f + y * 78.233f) * 43758.5453f;
					adjustment += (noise - floorf(noise) - .5f) * o->noise_amount;
				}
				for (int c = 0; c < 3; c++) {
					color[c] = fminf(color[3], fmaxf(0, color[c] + adjustment * color[3]));
				}
				float alpha = *o->alpha * coverage(o, x, y);
				for (int c = 0; c < 4; c++) {
					color[c] *= alpha;
				}
				pixels[(size_t)j * w + k] = pack(color);
			}
		}
		pixman_op_t op = o->blend_mode == WLF_RENDER_BLEND_MODE_NONE ?
			PIXMAN_OP_SRC : PIXMAN_OP_OVER;
		pixman_image_composite32(op, result, NULL, buffer->image, 0, 0, 0, 0,
			b->x1, b->y1, w, h);
		pixman_image_unref(result);
	}
	ok = true;
done:
	if (copy) {
		pixman_image_unref(copy);
	}
	for (int i = 0; i <= o->iterations; i++) {
		free(levels[i].pixels);
	}
	return ok;
}

struct wlf_texture *wlf_pixman_capture(struct wlf_render_target_info *target,
		struct wlf_texture *previous, const struct wlf_rect *box,
		const pixman_region32_t *damage) {
	struct wlf_pixman_buffer *buffer = wlf_pixman_render_target_info_from_info(target)->buffer;
	struct wlf_pixman_texture *texture;
	if (previous) {
		texture = wlf_pixman_texture_from_texture(previous);
		if (!texture || !texture->image) {
			return NULL;
		}
	} else {
		pixman_image_t *image = pixman_image_create_bits(PIXMAN_a8r8g8b8,
			box->width, box->height, NULL, 0);
		if (!image) {
			return NULL;
		}
		texture = wlf_pixman_texture_create(buffer->renderer, WLF_FORMAT_ARGB8888,
			box->width, box->height);
		if (!texture) {
			pixman_image_unref(image);
			return NULL;
		}
		texture->image = image;
	}
	int count;
	const pixman_box32_t *rects = pixman_region32_rectangles(damage, &count);
	for (int i = 0; i < count; i++) {
		const pixman_box32_t *r = &rects[i];
		pixman_image_composite32(PIXMAN_OP_SRC, buffer->image, NULL, texture->image,
			r->x1, r->y1, 0, 0, r->x1 - box->x, r->y1 - box->y, r->x2 - r->x1, r->y2 - r->y1);
	}
	return &texture->wlf_texture;
}
