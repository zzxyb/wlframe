#ifndef WLF_PIXMAN_BLUR_H
#define WLF_PIXMAN_BLUR_H

#include "wlf/pass/wlf_blit_pass.h"
#include "wlf/pass/wlf_blur_pass.h"

bool wlf_pixman_blit(struct wlf_render_target_info *target,
	const struct wlf_blit_texture_options *options);
struct wlf_texture *wlf_pixman_capture(struct wlf_render_target_info *target,
	struct wlf_texture *previous, const struct wlf_rect *box,
	const pixman_region32_t *damage);
bool wlf_pixman_add_blur(struct wlf_render_target_info *target,
	const struct wlf_render_blur_buffer_options *options,
	const struct wlf_blur_mapping *mapping);

#endif
