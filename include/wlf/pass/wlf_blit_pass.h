/**
 * @file wlf_blit_pass.h
 * @brief Texture-to-texture copies on the active render target.
 */
#ifndef WLF_BLIT_PASS_H
#define WLF_BLIT_PASS_H

#include "wlf/math/wlf_rect.h"
#include "wlf/pass/wlf_pass.h"
#include "wlf/pass/wlf_render_target_info.h"

struct wlf_blit_texture_options {
	struct wlf_texture *texture; /**< Borrowed source. */
	struct wlf_texture *dst_texture; /**< Distinct writable texture on the same renderer. */
	struct wlf_rect src_box; /**< Texture pixels. Negative extents reverse an axis. */
	struct wlf_rect dst_box; /**< Texture pixels. Negative extents reverse an axis. */
	enum wlf_scale_filter_mode filter_mode;
};

/** Copy without blending. Both boxes must fit their respective textures. */
bool wlf_render_pass_blit(struct wlf_render_target_info *target,
	const struct wlf_blit_texture_options *options);

#endif
