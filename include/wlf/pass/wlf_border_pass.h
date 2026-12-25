/**
 * @file wlf_border_pass.h
 * @brief Inward borders with independent rounded corners.
 */
#ifndef WLF_BORDER_PASS_H
#define WLF_BORDER_PASS_H

#include "wlf/math/wlf_frect.h"
#include "wlf/pass/wlf_render_target_info.h"
#include "wlf/types/wlf_color.h"
#include "wlf/utils/wlf_signal.h"

/** Geometry and clipping are specified in logical pixels. */
struct wlf_render_border_options {
	struct wlf_frect box; /**< Outer bounds. */
	struct wlf_color color; /**< Straight RGBA, including opacity. */
	float radii[4]; /**< Top left, top right, bottom left, bottom right. */
	float border_width; /**< Inward stroke width. Zero draws nothing. */
	float corner_smoothness; /**< Superellipse exponent. Zero selects four. */
	const pixman_region32_t *clip; /**< Optional damage clip. */
};

struct wlf_border_pass;

struct wlf_border_pass_impl {
	void (*destroy)(struct wlf_border_pass *pass);
	/** Receives scaled geometry and a non-null clip in buffer pixels. */
	bool (*render)(struct wlf_border_pass *pass,
		struct wlf_render_target_info *target,
		const struct wlf_render_border_options *options);
};

struct wlf_border_pass {
	const struct wlf_border_pass_impl *impl;
	struct {
		struct wlf_signal destroy;
	} events;
};

/** Create a border pass for the renderer, or NULL on failure. */
struct wlf_border_pass *wlf_border_pass_auto_create(struct wlf_renderer *renderer);
void wlf_border_pass_init(struct wlf_border_pass *pass,
	const struct wlf_border_pass_impl *impl);
void wlf_border_pass_destroy(struct wlf_border_pass *pass);

/** Draw an outline. Returns false for invalid input or rendering failure. */
bool wlf_render_pass_add_border(struct wlf_border_pass *pass,
	struct wlf_render_target_info *target,
	const struct wlf_render_border_options *options);

#endif // WLF_BORDER_PASS_H
