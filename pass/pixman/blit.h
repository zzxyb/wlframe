#ifndef WLF_PIXMAN_BLIT_H
#define WLF_PIXMAN_BLIT_H

#include "wlf/pass/wlf_blit_pass.h"

bool wlf_pixman_blit(struct wlf_render_target_info *target,
	const struct wlf_blit_texture_options *options);

#endif
