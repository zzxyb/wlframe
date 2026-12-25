#include "pass/shadow.h"
#include "wlf/renderer/gles/egl.h"
#include "wlf/renderer/gles/renderer.h"
#include "wlf/texture/gles/texture.h"
#include "wlf/utils/wlf_log.h"

#include "shadow_vert_src.h"
#include "shadow_frag_src.h"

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
		wlf_log(WLF_ERROR, "Failed to compile shadow shader: %s", log);
	}
	glDeleteShader(shader);
	return ok;
}

static GLuint create_program(void) {
	GLuint program = glCreateProgram();
	if (!program) {
		return 0;
	}
	if (!attach_shader(program, GL_VERTEX_SHADER, shadow_vert_src) ||
			!attach_shader(program, GL_FRAGMENT_SHADER, shadow_frag_src)) {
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
		wlf_log(WLF_ERROR, "Failed to link shadow program: %s", log);
		glDeleteProgram(program);
		return 0;
	}
	return program;
}

static bool draw_shadow(GLuint program, const struct wlf_shadow_options *options) {
	GLint viewport[4], old_program, buffer, attrib_buffer;
	GLint enabled, size, type, normalized, stride;
	void *pointer;
	GLboolean mask[4];
	glGetIntegerv(GL_VIEWPORT, viewport);
	glGetIntegerv(GL_CURRENT_PROGRAM, &old_program);
	glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &buffer);
	glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &attrib_buffer);
	glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &enabled);
	glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_SIZE, &size);
	glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_TYPE, &type);
	glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_NORMALIZED, &normalized);
	glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_STRIDE, &stride);
	glGetVertexAttribPointerv(0, GL_VERTEX_ATTRIB_ARRAY_POINTER, &pointer);
	glGetBooleanv(GL_COLOR_WRITEMASK, mask);
	const GLenum caps[] = {GL_BLEND, GL_SCISSOR_TEST, GL_CULL_FACE, GL_DITHER};
	GLboolean active[sizeof(caps) / sizeof(caps[0])];
	for (size_t i = 0; i < sizeof(caps) / sizeof(caps[0]); i++) {
		active[i] = glIsEnabled(caps[i]);
		glDisable(caps[i]);
	}

	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glViewport(0, 0, options->width, options->height);
	glUseProgram(program);
	glUniform2f(glGetUniformLocation(program, "size"), options->width, options->height);
	glUniform2f(glGetUniformLocation(program, "center"),
		options->center_x + 0.5f, options->center_y + 0.5f);
	glUniform1f(glGetUniformLocation(program, "half_size"), options->half_size);
	glUniform4fv(glGetUniformLocation(program, "radii"), 1, options->radii);
	glUniform1f(glGetUniformLocation(program, "inner_offset"), options->inner_offset);
	glUniform1f(glGetUniformLocation(program, "fade_end"), options->fade_end);
	const struct wlf_color *c = &options->color;
	glUniform4f(glGetUniformLocation(program, "color"), c->r, c->g, c->b, c->a);

	/* One triangle covers the entire color attachment. */
	const GLfloat vertices[] = {-1, -1, 3, -1, -1, 3};
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, vertices);
	glDrawArrays(GL_TRIANGLES, 0, 3);

	glBindBuffer(GL_ARRAY_BUFFER, attrib_buffer);
	glVertexAttribPointer(0, size, type, normalized, stride, pointer);
	if (!enabled) {
		glDisableVertexAttribArray(0);
	}
	glBindBuffer(GL_ARRAY_BUFFER, buffer);
	glUseProgram(old_program);
	glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
	glColorMask(mask[0], mask[1], mask[2], mask[3]);
	for (size_t i = 0; i < sizeof(caps) / sizeof(caps[0]); i++) {
		if (active[i]) {
			glEnable(caps[i]);
		}
	}
	GLenum error = glGetError();
	if (error != GL_NO_ERROR) {
		wlf_log(WLF_ERROR, "Failed to render shadow: %s", wlf_gles_error_str(error));
		return false;
	}
	return true;
}

static struct wlf_texture *create_shadow(struct wlf_gles_renderer *renderer,
		const struct wlf_shadow_options *options) {
	if (!renderer->shadow_program) {
		renderer->shadow_program = create_program();
		if (!renderer->shadow_program) {
			return NULL;
		}
	}
	struct wlf_gles_texture *texture = wlf_gles_texture_create_render_target(
		renderer, options->width, options->height);
	if (!texture) {
		return NULL;
	}
	GLint previous;
	glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous);
	GLuint fbo = 0;
	glGenFramebuffers(1, &fbo);
	if (!fbo) {
		wlf_texture_destroy(&texture->base);
		return NULL;
	}
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
		GL_TEXTURE_2D, texture->tex, 0);
	bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
	if (ok) {
		ok = draw_shadow(renderer->shadow_program, options);
	} else {
		wlf_log(WLF_ERROR, "Incomplete shadow framebuffer");
	}
	glBindFramebuffer(GL_FRAMEBUFFER, previous);
	glDeleteFramebuffers(1, &fbo);
	if (!ok) {
		wlf_texture_destroy(&texture->base);
		return NULL;
	}
	return &texture->base;
}

struct wlf_texture *wlf_gles_shadow_texture_create(struct wlf_renderer *base,
		const struct wlf_shadow_options *options) {
	struct wlf_gles_renderer *renderer = wlf_gles_renderer_from_renderer(base);
	EGLContext context = eglGetCurrentContext();
	if (context == renderer->egl->context) {
		return create_shadow(renderer, options);
	}

	EGLDisplay display = eglGetCurrentDisplay();
	EGLSurface draw = eglGetCurrentSurface(EGL_DRAW);
	EGLSurface read = eglGetCurrentSurface(EGL_READ);
	if (!wlf_egl_make_current(renderer->egl, EGL_NO_SURFACE, EGL_NO_SURFACE)) {
		return NULL;
	}
	struct wlf_texture *texture = create_shadow(renderer, options);
	if (!eglMakeCurrent(display == EGL_NO_DISPLAY ? renderer->egl->display : display,
			draw, read, context)) {
		wlf_log(WLF_ERROR, "Failed to restore EGL context after shadow rendering");
		wlf_texture_destroy(texture);
		return NULL;
	}
	return texture;
}
