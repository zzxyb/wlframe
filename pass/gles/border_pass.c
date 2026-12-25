#include "wlf/pass/gles/border_pass.h"

#include "wlf/pass/gles/render_target_info.h"
#include "wlf/renderer/gles/renderer.h"
#include "wlf/utils/wlf_log.h"

#include "border_frag_src.h"
#include "border_vert_src.h"

#include <GLES2/gl2.h>
#include <stdlib.h>

struct wlf_gles_border_pass {
	struct wlf_border_pass base;
	GLuint program;
	GLint attrib_pos;
	GLint uniform_viewport;
	GLint uniform_color;
	GLint uniform_box;
	GLint uniform_radii;
	GLint uniform_width;
	GLint uniform_smoothness;
};

static GLuint compile_shader(GLenum type, const char *source) {
	GLuint shader = glCreateShader(type);
	if (shader == 0) {
		wlf_log(WLF_ERROR, "glCreateShader failed: %s",
			wlf_gles_error_str(glGetError()));
		return 0;
	}

	glShaderSource(shader, 1, &source, NULL);
	glCompileShader(shader);

	GLint ok = GL_FALSE;
	glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
	if (ok != GL_TRUE) {
		char log[512] = {0};
		glGetShaderInfoLog(shader, sizeof(log), NULL, log);
		wlf_log(WLF_ERROR, "failed to compile GLES shader: %s", log);
		glDeleteShader(shader);
		return 0;
	}

	return shader;
}

static bool link_program(struct wlf_gles_border_pass *pass) {
	GLuint vertex_shader = compile_shader(GL_VERTEX_SHADER, border_vert_src);
	if (vertex_shader == 0) {
		return false;
	}

	GLuint fragment_shader = compile_shader(GL_FRAGMENT_SHADER, border_frag_src);
	if (fragment_shader == 0) {
		glDeleteShader(vertex_shader);
		return false;
	}

	pass->program = glCreateProgram();
	if (pass->program == 0) {
		wlf_log(WLF_ERROR, "glCreateProgram failed: %s",
			wlf_gles_error_str(glGetError()));
		glDeleteShader(vertex_shader);
		glDeleteShader(fragment_shader);
		return false;
	}

	glAttachShader(pass->program, vertex_shader);
	glAttachShader(pass->program, fragment_shader);
	glBindAttribLocation(pass->program, 0, "pos");
	glLinkProgram(pass->program);
	glDeleteShader(vertex_shader);
	glDeleteShader(fragment_shader);

	GLint ok = GL_FALSE;
	glGetProgramiv(pass->program, GL_LINK_STATUS, &ok);
	if (ok != GL_TRUE) {
		char log[512] = {0};
		glGetProgramInfoLog(pass->program, sizeof(log), NULL, log);
		wlf_log(WLF_ERROR, "failed to link GLES border program: %s", log);
		glDeleteProgram(pass->program);
		pass->program = 0;
		return false;
	}

	pass->attrib_pos = glGetAttribLocation(pass->program, "pos");
	pass->uniform_viewport = glGetUniformLocation(pass->program, "viewport");
	pass->uniform_color = glGetUniformLocation(pass->program, "color");
	pass->uniform_box = glGetUniformLocation(pass->program, "box");
	pass->uniform_radii = glGetUniformLocation(pass->program, "radii");
	pass->uniform_width = glGetUniformLocation(pass->program, "border_width");
	pass->uniform_smoothness = glGetUniformLocation(pass->program, "corner_smoothness");
	if (pass->uniform_width < 0 || pass->uniform_smoothness < 0 ||
			pass->uniform_box < 0 || pass->uniform_radii < 0 ||
			pass->attrib_pos < 0 || pass->uniform_viewport < 0 ||
			pass->uniform_color < 0) {
		wlf_log(WLF_ERROR, "failed to query GLES border program locations");
		glDeleteProgram(pass->program);
		pass->program = 0;
		return false;
	}

	return true;
}

static void gles_border_pass_destroy(struct wlf_border_pass *base) {
	struct wlf_gles_border_pass *pass =
		wlf_container_of(base, pass, base);
	if (pass->program != 0) {
		glDeleteProgram(pass->program);
	}
	free(pass);
}

static bool gles_border_pass_render(struct wlf_border_pass *base,
		struct wlf_render_target_info *target,
		const struct wlf_render_border_options *options) {
	if (!wlf_render_target_info_is_gles(target)) {
		return false;
	}
	struct wlf_gles_border_pass *pass = wlf_container_of(base, pass, base);
	const struct wlf_frect *box = &options->box;
	const struct wlf_color *color = &options->color;
	int width = target->buffer_width, height = target->buffer_height;
	glViewport(0, 0, width, height);
	glUseProgram(pass->program);
	glUniform2f(pass->uniform_viewport, width, height);
	glUniform4f(pass->uniform_box, box->x + box->width / 2,
		height - box->y - box->height / 2, box->width / 2, box->height / 2);
	glUniform4f(pass->uniform_color, color->r * color->a, color->g * color->a,
		color->b * color->a, color->a);
	glUniform4fv(pass->uniform_radii, 1, options->radii);
	glUniform1f(pass->uniform_width, options->border_width);
	glUniform1f(pass->uniform_smoothness, options->corner_smoothness);
	glEnable(GL_BLEND);
	glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	glEnableVertexAttribArray(pass->attrib_pos);
	int count;
	const pixman_box32_t *boxes = pixman_region32_rectangles(options->clip, &count);
	for (int i = 0; i < count; i++) {
		const pixman_box32_t *b = &boxes[i];
		const GLfloat vertices[] = {
			b->x1, b->y1, b->x2, b->y1,
			b->x1, b->y2, b->x2, b->y2,
		};
		glVertexAttribPointer(pass->attrib_pos, 2, GL_FLOAT, GL_FALSE, 0, vertices);
		glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	}
	glDisableVertexAttribArray(pass->attrib_pos);
	GLenum error = glGetError();
	if (error != GL_NO_ERROR) {
		wlf_log(WLF_ERROR, "GLES border render failed: %s", wlf_gles_error_str(error));
		return false;
	}
	return true;
}

static const struct wlf_border_pass_impl gles_border_pass_impl = {
	.destroy = gles_border_pass_destroy,
	.render = gles_border_pass_render,
};

struct wlf_border_pass *wlf_gles_border_pass_create(void) {
	struct wlf_gles_border_pass *pass = calloc(1, sizeof(*pass));
	if (pass == NULL) {
		wlf_log_errno(WLF_ERROR, "failed to allocate wlf_gles_border_pass");
		return NULL;
	}

	if (!link_program(pass)) {
		free(pass);
		return NULL;
	}

	wlf_border_pass_init(&pass->base, &gles_border_pass_impl);
	return &pass->base;
}
