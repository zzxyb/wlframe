#ifndef WLF_GLES_BLIT_H
#define WLF_GLES_BLIT_H

#include "wlf/pass/wlf_blit_pass.h"
#include "wlf/renderer/gles/renderer.h"
#include "wlf/texture/gles/texture.h"

bool wlf_gles_blit(struct wlf_render_target_info *target,
	const struct wlf_blit_texture_options *options);

/* State shared by the offscreen blit and filter draws. */
struct wlf_gles_copy_state {
	GLint framebuffer, viewport[4], program, active, texture, buffer;
	GLint attrib_buffer, enabled, size, type, normalized, stride;
	void *pointer;
	GLboolean mask[4], blend, scissor, cull, dither;
	GLint blend_src, blend_dst, blend_alpha_src, blend_alpha_dst, scissor_box[4];
	GLuint fbo;
};

bool wlf_gles_copy_begin(struct wlf_gles_copy_state *state);
bool wlf_gles_copy_end(struct wlf_gles_copy_state *state);
bool wlf_gles_copy_target(struct wlf_gles_texture *texture);
bool wlf_gles_copy_program(GLuint *program, const char *fragment);

#endif
