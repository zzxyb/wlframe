#ifndef WLF_GLES_BLUR_H
#define WLF_GLES_BLUR_H

#include "wlf/pass/wlf_blit_pass.h"
#include "wlf/pass/wlf_blur_pass.h"
#include "wlf/renderer/gles/renderer.h"
#include "wlf/texture/gles/texture.h"

bool wlf_gles_blit(struct wlf_render_target_info *target,
	const struct wlf_blit_texture_options *options);
struct wlf_texture *wlf_gles_capture(struct wlf_render_target_info *target,
	struct wlf_texture *previous, const struct wlf_rect *box,
	const pixman_region32_t *damage);
bool wlf_gles_add_blur(struct wlf_render_target_info *target,
	const struct wlf_render_blur_buffer_options *options,
	const struct wlf_blur_mapping *mapping);

struct wlf_gles_blur {
	GLuint down, up, final;
	struct wlf_gles_texture *levels[WLF_BLUR_BUFFER_MAX_PASSES + 1];
	struct wlf_gles_texture *scratch;
};

/* State shared by the offscreen blit and filter draws. */
struct wlf_gles_copy_state {
	GLint framebuffer, viewport[4], program, active, texture, buffer;
	GLint attrib_buffer, enabled, size, type, normalized, stride;
	void *pointer;
	GLboolean mask[4], blend, scissor, cull, dither;
	GLint blend_src, blend_dst, blend_alpha_src, blend_alpha_dst, scissor_box[4];
	GLuint fbo;
};

bool wlf_gles_blit_capture(struct wlf_gles_renderer *renderer,
	struct wlf_gles_texture *dst, int height, const struct wlf_rect *box,
	const pixman_region32_t *damage);
void wlf_gles_blur_finish(struct wlf_gles_blur *blur);
bool wlf_gles_copy_begin(struct wlf_gles_copy_state *state);
bool wlf_gles_copy_end(struct wlf_gles_copy_state *state);
bool wlf_gles_copy_target(struct wlf_gles_texture *texture);
bool wlf_gles_copy_program(GLuint *program, const char *fragment);
bool wlf_gles_copy_resize(struct wlf_gles_renderer *renderer,
	struct wlf_gles_texture **texture, int width, int height);

#endif
