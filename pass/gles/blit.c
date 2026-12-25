#include "pass/gles/blur.h"
#include "wlf/pass/gles/render_target_info.h"
#include "wlf/utils/wlf_log.h"

#include "blit_vert_src.h"
#include "blit_frag_src.h"

#include <stdlib.h>

static bool attach_shader(GLuint program, GLenum type, const char *source) {
	GLuint shader = glCreateShader(type);
	if (!shader) {
		return false;
	}
	glShaderSource(shader, 1, &source, NULL);
	glCompileShader(shader);
	GLint ok;
	glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
	if (ok) {
		glAttachShader(program, shader);
	} else {
		char log[512] = {0};
		glGetShaderInfoLog(shader, sizeof(log), NULL, log);
		wlf_log(WLF_ERROR, "Failed to compile copy shader: %s", log);
	}
	glDeleteShader(shader);
	return ok;
}

static GLuint create_program(const char *fragment) {
	GLuint program = glCreateProgram();
	if (!program) {
		return 0;
	}
	if (!attach_shader(program, GL_VERTEX_SHADER, blit_vert_src) ||
			!attach_shader(program, GL_FRAGMENT_SHADER, fragment)) {
		glDeleteProgram(program);
		return 0;
	}
	glBindAttribLocation(program, 0, "pos");
	glLinkProgram(program);
	GLint ok;
	glGetProgramiv(program, GL_LINK_STATUS, &ok);
	if (!ok) {
		char log[512] = {0};
		glGetProgramInfoLog(program, sizeof(log), NULL, log);
		wlf_log(WLF_ERROR, "Failed to link copy program: %s", log);
		glDeleteProgram(program);
		return 0;
	}
	return program;
}

bool wlf_gles_copy_program(GLuint *program, const char *fragment) {
	if (!*program) {
		*program = create_program(fragment);
	}
	return *program != 0;
}

bool wlf_gles_copy_resize(struct wlf_gles_renderer *renderer,
		struct wlf_gles_texture **texture, int width, int height) {
	if (*texture && (*texture)->base.width == (uint32_t)width &&
			(*texture)->base.height == (uint32_t)height) {
		return true;
	}
	if (*texture) {
		wlf_texture_destroy(&(*texture)->base);
	}
	*texture = wlf_gles_texture_create_render_target(renderer, width, height);
	return *texture != NULL;
}

bool wlf_gles_copy_begin(struct wlf_gles_copy_state *s) {
	glGenFramebuffers(1, &s->fbo);
	if (!s->fbo) {
		return false;
	}
	glGetIntegerv(GL_FRAMEBUFFER_BINDING, &s->framebuffer);
	glGetIntegerv(GL_VIEWPORT, s->viewport);
	glGetIntegerv(GL_CURRENT_PROGRAM, &s->program);
	glGetIntegerv(GL_ACTIVE_TEXTURE, &s->active);
	glActiveTexture(GL_TEXTURE0);
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &s->texture);
	glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &s->buffer);
	glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &s->attrib_buffer);
	glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &s->enabled);
	glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_SIZE, &s->size);
	glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_TYPE, &s->type);
	glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_NORMALIZED, &s->normalized);
	glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_STRIDE, &s->stride);
	glGetVertexAttribPointerv(0, GL_VERTEX_ATTRIB_ARRAY_POINTER, &s->pointer);
	glGetBooleanv(GL_COLOR_WRITEMASK, s->mask);
	glGetIntegerv(GL_SCISSOR_BOX, s->scissor_box);
	glGetIntegerv(GL_BLEND_SRC_RGB, &s->blend_src);
	glGetIntegerv(GL_BLEND_DST_RGB, &s->blend_dst);
	glGetIntegerv(GL_BLEND_SRC_ALPHA, &s->blend_alpha_src);
	glGetIntegerv(GL_BLEND_DST_ALPHA, &s->blend_alpha_dst);
	s->blend = glIsEnabled(GL_BLEND);
	s->scissor = glIsEnabled(GL_SCISSOR_TEST);
	s->cull = glIsEnabled(GL_CULL_FACE);
	s->dither = glIsEnabled(GL_DITHER);
	glDisable(GL_BLEND);
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_CULL_FACE);
	glDisable(GL_DITHER);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glBindFramebuffer(GL_FRAMEBUFFER, s->fbo);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	static const GLfloat vertices[] = {0, 0, 2, 0, 0, 2};
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, vertices);
	return true;
}

bool wlf_gles_copy_end(struct wlf_gles_copy_state *s) {
	glBindFramebuffer(GL_FRAMEBUFFER, s->framebuffer);
	glDeleteFramebuffers(1, &s->fbo);
	glViewport(s->viewport[0], s->viewport[1], s->viewport[2], s->viewport[3]);
	glUseProgram(s->program);
	glBindTexture(GL_TEXTURE_2D, s->texture);
	glActiveTexture(s->active);
	glBindBuffer(GL_ARRAY_BUFFER, s->attrib_buffer);
	glVertexAttribPointer(0, s->size, s->type, s->normalized, s->stride, s->pointer);
	if (!s->enabled) {
		glDisableVertexAttribArray(0);
	}
	glBindBuffer(GL_ARRAY_BUFFER, s->buffer);
	glColorMask(s->mask[0], s->mask[1], s->mask[2], s->mask[3]);
	glScissor(s->scissor_box[0], s->scissor_box[1], s->scissor_box[2], s->scissor_box[3]);
	glBlendFuncSeparate(s->blend_src, s->blend_dst, s->blend_alpha_src, s->blend_alpha_dst);
	if (s->blend) {
		glEnable(GL_BLEND);
	} else {
		glDisable(GL_BLEND);
	}
	if (s->scissor) {
		glEnable(GL_SCISSOR_TEST);
	} else {
		glDisable(GL_SCISSOR_TEST);
	}
	if (s->cull) {
		glEnable(GL_CULL_FACE);
	}
	if (s->dither) {
		glEnable(GL_DITHER);
	}
	GLenum error = glGetError();
	if (error != GL_NO_ERROR) {
		wlf_log(WLF_ERROR, "GLES offscreen pass failed: %s", wlf_gles_error_str(error));
		return false;
	}
	return true;
}

bool wlf_gles_copy_target(struct wlf_gles_texture *texture) {
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture->tex, 0);
	return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
}

/* GLES3 uses the same read/draw framebuffer tokens as ANGLE_framebuffer_blit.
 * Save the bindings separately, as the caller may be reading a different FBO. */
struct blit_state {
	GLint read, draw;
	GLuint fbos[2];
	GLboolean scissor;
};

static bool begin_blit(struct blit_state *s, GLuint src, GLuint dst) {
	glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING_ANGLE, &s->read);
	glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING_ANGLE, &s->draw);
	s->scissor = glIsEnabled(GL_SCISSOR_TEST);
	glDisable(GL_SCISSOR_TEST);
	glGenFramebuffers(src ? 2 : 1, s->fbos);
	if (!s->fbos[0] || (src && !s->fbos[1])) {
		return false;
	}
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, s->fbos[0]);
	glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER_ANGLE, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dst, 0);
	if (src) {
		glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, s->fbos[1]);
		glFramebufferTexture2D(GL_READ_FRAMEBUFFER_ANGLE, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, src, 0);
	} else {
		glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, s->draw);
	}
	return glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER_ANGLE) == GL_FRAMEBUFFER_COMPLETE &&
		glCheckFramebufferStatus(GL_READ_FRAMEBUFFER_ANGLE) == GL_FRAMEBUFFER_COMPLETE;
}

static bool end_blit(struct blit_state *s) {
	glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, s->read);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, s->draw);
	glDeleteFramebuffers(2, s->fbos);
	if (s->scissor) {
		glEnable(GL_SCISSOR_TEST);
	}
	return glGetError() == GL_NO_ERROR;
}

bool wlf_gles_blit_capture(struct wlf_gles_renderer *renderer,
		struct wlf_gles_texture *dst, int height, const struct wlf_rect *box,
		const pixman_region32_t *damage) {
	struct blit_state state = {0};
	bool ok = begin_blit(&state, 0, dst->tex);
	if (ok) {
		int count;
		const pixman_box32_t *rects = pixman_region32_rectangles(damage, &count);
		for (int i = 0; i < count; i++) {
			const pixman_box32_t *r = &rects[i];
			renderer->procs.glBlitFramebuffer(r->x1, height - r->y1, r->x2, height - r->y2,
				r->x1 - box->x, r->y1 - box->y, r->x2 - box->x, r->y2 - box->y,
				GL_COLOR_BUFFER_BIT, GL_NEAREST);
		}
	}
	return end_blit(&state) && ok;
}

bool wlf_gles_blit(struct wlf_render_target_info *target,
		const struct wlf_blit_texture_options *options) {
	struct wlf_gles_renderer *renderer = wlf_gles_render_target_info_from_info(target)->renderer;
	if (!wlf_texture_is_gles(options->texture) || !wlf_texture_is_gles(options->dst_texture)) {
		return false;
	}
	struct wlf_gles_texture *src = wlf_gles_texture_from_texture(options->texture);
	struct wlf_gles_texture *dst = wlf_gles_texture_from_texture(options->dst_texture);
	if (src->tex == dst->tex) {
		return false;
	}
	const struct wlf_rect *s = &options->src_box, *d = &options->dst_box;
	GLenum filter = options->filter_mode == WLF_SCALE_FILTER_NEAREST ? GL_NEAREST : GL_LINEAR;
	if (renderer->procs.glBlitFramebuffer) {
		struct blit_state native = {0};
		bool ok = begin_blit(&native, src->tex, dst->tex);
		if (ok) {
			renderer->procs.glBlitFramebuffer(s->x, s->y, s->x + s->width, s->y + s->height,
				d->x, d->y, d->x + d->width, d->y + d->height, GL_COLOR_BUFFER_BIT, filter);
		}
		if (end_blit(&native) && ok) {
			return true;
		}
	}

	struct wlf_gles_copy_state state;
	if (!wlf_gles_copy_program(&renderer->blit_program, blit_frag_src) ||
			!wlf_gles_copy_begin(&state)) {
		return false;
	}
	bool ok = wlf_gles_copy_target(dst);
	if (ok) {
		bool flip_x = d->width < 0, flip_y = d->height < 0;
		glViewport(d->x + (flip_x ? d->width : 0), d->y + (flip_y ? d->height : 0),
			abs(d->width), abs(d->height));
		glUseProgram(renderer->blit_program);
		float w = src->base.width, h = src->base.height;
		glUniform4f(glGetUniformLocation(renderer->blit_program, "src"),
			(s->x + (flip_x ? s->width : 0)) / w, (s->y + (flip_y ? s->height : 0)) / h,
			(flip_x ? -s->width : s->width) / w, (flip_y ? -s->height : s->height) / h);
		glBindTexture(GL_TEXTURE_2D, src->tex);
		GLint min_filter, mag_filter;
		glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, &min_filter);
		glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, &mag_filter);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
		glDrawArrays(GL_TRIANGLES, 0, 3);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, min_filter);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, mag_filter);
	}
	return wlf_gles_copy_end(&state) && ok;
}
