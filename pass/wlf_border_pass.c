#include "wlf/pass/wlf_border_pass.h"
#include "wlf/utils/wlf_linked_list.h"
#include "wlf/config.h"
#include "wlf/utils/wlf_log.h"
#include "wlf/renderer/wlf_renderer.h"
#if WLF_HAS_LINUX_PLATFORM
#include "wlf/pass/gles/border_pass.h"
#include "wlf/pass/pixman/border_pass.h"
#include "wlf/renderer/gles/renderer.h"
#include "wlf/renderer/pixman/renderer.h"
#endif

#include <assert.h>
#include <math.h>

struct wlf_border_pass *wlf_border_pass_auto_create(struct wlf_renderer *renderer) {
	struct wlf_border_pass *pass = NULL;
#if WLF_HAS_LINUX_PLATFORM
	if (wlf_renderer_is_gles(renderer)) {
		pass = wlf_gles_border_pass_create();
	} else if (wlf_renderer_is_pixman(renderer)) {
		pass = wlf_pixman_border_pass_create();
	} else {
		wlf_log(WLF_ERROR, "Scene rendering is unsupported by this renderer");
	}
#endif

	return pass;
}

void wlf_border_pass_init(struct wlf_border_pass *pass,
		const struct wlf_border_pass_impl *impl) {
	assert(impl->destroy);
	assert(impl->render);
	*pass = (struct wlf_border_pass){
		.impl = impl,
	};

	wlf_signal_init(&pass->events.destroy);
}

void wlf_border_pass_destroy(struct wlf_border_pass *pass) {
	if (pass == NULL) {
		return;
	}

	wlf_signal_emit_mutable(&pass->events.destroy, NULL);
	assert(wlf_linked_list_empty(&pass->events.destroy.listener_list));

	pass->impl->destroy(pass);
}

bool wlf_render_pass_add_border(struct wlf_border_pass *pass,
		struct wlf_render_target_info *target,
		const struct wlf_render_border_options *options) {
	if (!pass || !target || !options || !isfinite(target->scale) ||
			target->scale <= 0 || !isfinite(options->border_width)) {
		return false;
	}
	struct wlf_render_border_options scaled = *options;
	struct wlf_frect *box = &scaled.box;
	box->x *= target->scale;
	box->y *= target->scale;
	box->width *= target->scale;
	box->height *= target->scale;
	if (!isfinite(box->x) || !isfinite(box->y) ||
			!isfinite(box->width) || !isfinite(box->height)) {
		return false;
	}
	if (box->width <= 0 || box->height <= 0 || options->color.a <= 0 ||
			options->border_width <= 0 || target->buffer_width <= 0 ||
			target->buffer_height <= 0 || box->x >= target->buffer_width ||
			box->y >= target->buffer_height || box->x + box->width <= 0 ||
			box->y + box->height <= 0) {
		return true;
	}

	float limit = fmin(box->width, box->height) / 2;
	scaled.border_width = fmin(limit, options->border_width * target->scale);
	scaled.corner_smoothness = isfinite(options->corner_smoothness) &&
		options->corner_smoothness > 0 ? fmaxf(1, options->corner_smoothness) : 4;
	scaled.color = wlf_color_clamp(&options->color);
	float inset = scaled.border_width;
	for (int i = 0; i < 4; i++) {
		float r = options->radii[i];
		scaled.radii[i] = isfinite(r) ? fmin(limit, fmax(0, r * target->scale)) : 0;
		inset = fmaxf(inset, scaled.radii[i]);
	}

	int x1 = fmax(0, floor(box->x)), y1 = fmax(0, floor(box->y));
	int x2 = fmin(target->buffer_width, ceil(box->x + box->width));
	int y2 = fmin(target->buffer_height, ceil(box->y + box->height));
	if (x1 >= x2 || y1 >= y2) {
		return true;
	}
	pixman_region32_t clip;
	pixman_region32_init(&clip);
	if (options->clip) {
		wlf_render_target_info_scale_region(target, options->clip, &clip);
		pixman_region32_intersect_rect(&clip, &clip, x1, y1, x2 - x1, y2 - y1);
	} else {
		pixman_region32_union_rect(&clip, &clip, x1, y1, x2 - x1, y2 - y1);
	}

	/* Skip pixels fully inside the hole, including on large square windows. */
	double left = fmax(x1, ceil(box->x + inset));
	double top = fmax(y1, ceil(box->y + inset));
	double right = fmin(x2, floor(box->x + box->width - inset));
	double bottom = fmin(y2, floor(box->y + box->height - inset));
	if (right > left && bottom > top) {
		pixman_region32_t hole;
		pixman_region32_init_rect(&hole, left, top, right - left, bottom - top);
		pixman_region32_subtract(&clip, &clip, &hole);
		pixman_region32_fini(&hole);
	}
	scaled.clip = &clip;
	bool ok = !pixman_region32_not_empty(&clip) || pass->impl->render(pass, target, &scaled);
	pixman_region32_fini(&clip);
	return ok;
}
