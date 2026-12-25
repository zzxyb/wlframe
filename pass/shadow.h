#ifndef WLF_PASS_SHADOW_H
#define WLF_PASS_SHADOW_H

#include "wlf/types/wlf_color.h"

struct wlf_renderer;
struct wlf_texture;

/* Validated cache geometry in texture pixels. The center texel stretches
 * along the edges. Both backends produce premultiplied RGBA. */
struct wlf_shadow_options {
	int width, height;
	int center_x, center_y;
	float half_size;
	float radii[4];
	float inner_offset;
	float fade_end;
	struct wlf_color color;
};

struct wlf_texture *wlf_gles_shadow_texture_create(struct wlf_renderer *renderer,
	const struct wlf_shadow_options *options);
struct wlf_texture *wlf_pixman_shadow_texture_create(struct wlf_renderer *renderer,
	const struct wlf_shadow_options *options);

#endif // WLF_PASS_SHADOW_H
