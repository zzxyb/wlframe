/**
 * @file wlf_blur_pass.h
 * @brief Dual Kawase filtering and backdrop capture.
 */
#ifndef WLF_BLUR_PASS_H
#define WLF_BLUR_PASS_H

#include "wlf/math/wlf_frect.h"
#include "wlf/math/wlf_rect.h"
#include "wlf/pass/wlf_pass.h"
#include "wlf/pass/wlf_render_target_info.h"
#include "wlf/types/wlf_color.h"

#define WLF_BLUR_BUFFER_MAX_PASSES 8

/** Two affine rows mapping normalized output coordinates to texture UVs.
 * Supplied to the backend by wlf_render_pass_add_blur(). */
struct wlf_blur_mapping {
	float x[3], y[3];
};

/** Boxes, clip, padding, offset and radii are in physical pixels. */
struct wlf_render_blur_buffer_options {
	struct wlf_texture *texture;
	struct wlf_frect src_box; /**< Empty selects the whole texture. */
	struct wlf_rect dst_box;
	int padding; /**< Crop this many pixels on each side after filtering. */
	const float *alpha; /**< Optional opacity, defaults to one. */
	const pixman_region32_t *clip;
	enum wlf_output_transform transform;
	enum wlf_render_blend_mode blend_mode;
	float radii[4]; /**< Top left, top right, bottom left, bottom right. */
	int iterations; /**< Zero selects four. */
	float offset; /**< Zero selects 1.8. */
	float saturation; /**< Zero selects 1.35. */
	float brightness; /**< Zero selects 1.06. */
	float noise_amount;
	float material_contrast;
	struct wlf_color tint; /**< Straight RGBA. */
};

/** Return an owned, top-down snapshot of the current framebuffer. */
struct wlf_texture *wlf_render_pass_capture_blur(struct wlf_render_target_info *target);

/** Update an owned snapshot. A NULL box selects the full target. Damage is
 * in target coordinates. A new texture always captures the entire box. */
bool wlf_render_pass_update_blur_capture(struct wlf_render_target_info *target,
	struct wlf_texture **texture, const struct wlf_rect *box,
	const pixman_region32_t *damage);

bool wlf_render_pass_add_blur(struct wlf_render_target_info *target,
	const struct wlf_render_blur_buffer_options *options);

#endif
