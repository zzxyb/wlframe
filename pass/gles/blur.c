#include "pass/gles/blur.h"
#include "wlf/pass/gles/render_target_info.h"

#include "blur_down_frag_src.h"
#include "blur_up_frag_src.h"
#include "blur_final_frag_src.h"

#include <stdlib.h>

static struct wlf_gles_blur *get_blur(struct wlf_gles_renderer *renderer) {
	if (!renderer->blur) {
		renderer->blur = calloc(1, sizeof(*renderer->blur));
	}
	return renderer->blur;
}

void wlf_gles_blur_finish(struct wlf_gles_blur *blur) {
	if (!blur) {
		return;
	}
	for (int i = 0; i <= WLF_BLUR_BUFFER_MAX_PASSES; i++) {
		if (blur->levels[i]) {
			wlf_texture_destroy(&blur->levels[i]->base);
		}
	}
	if (blur->scratch) {
		wlf_texture_destroy(&blur->scratch->base);
	}
	glDeleteProgram(blur->down);
	glDeleteProgram(blur->up);
	glDeleteProgram(blur->final);
	free(blur);
}

struct wlf_texture *wlf_gles_capture(struct wlf_render_target_info *target,
		struct wlf_texture *previous, const struct wlf_rect *box,
		const pixman_region32_t *damage) {
	struct wlf_gles_renderer *renderer = wlf_gles_render_target_info_from_info(target)->renderer;
	struct wlf_gles_blur *blur = get_blur(renderer);
	if (!blur || (previous && !wlf_texture_is_gles(previous))) {
		return NULL;
	}
	struct wlf_gles_texture *dst = previous ? wlf_gles_texture_from_texture(previous) :
		wlf_gles_texture_create_render_target(renderer, box->width, box->height);
	if (!dst) {
		return NULL;
	}

	if (renderer->procs.glBlitFramebuffer &&
			wlf_gles_blit_capture(renderer, dst, target->buffer_height, box, damage)) {
		return &dst->base;
	}
	if (!wlf_gles_copy_resize(renderer, &blur->scratch, box->width, box->height)) {
		if (!previous) {
			wlf_texture_destroy(&dst->base);
		}
		return NULL;
	}

	/* GLES2 window buffers have no sampleable texture. Copy only damaged
	 * pixels, then invert framebuffer Y into the top-down texture cache. */
	GLint binding;
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &binding);
	int count;
	const pixman_box32_t *rects = pixman_region32_rectangles(damage, &count);
	bool ok = true;
	glBindTexture(GL_TEXTURE_2D, blur->scratch->tex);
	for (int i = 0; i < count && ok; i++) {
		const pixman_box32_t *r = &rects[i];
		int w = r->x2 - r->x1, h = r->y2 - r->y1;
		glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, r->x1, target->buffer_height - r->y2, w, h);
		ok = glGetError() == GL_NO_ERROR && wlf_render_pass_blit(target,
			&(struct wlf_blit_texture_options){
				.texture = &blur->scratch->base,
				.dst_texture = &dst->base,
				.src_box = {0, h, w, -h},
				.dst_box = {r->x1 - box->x, r->y1 - box->y, w, h},
				.filter_mode = WLF_SCALE_FILTER_NEAREST,
			});
	}
	glBindTexture(GL_TEXTURE_2D, binding);
	if (!ok && !previous) {
		wlf_texture_destroy(&dst->base);
	}
	return ok ? &dst->base : NULL;
}

static bool filter(GLuint program, struct wlf_gles_texture *src,
		struct wlf_gles_texture *dst, float offset, const struct wlf_blur_mapping *map) {
	if (!wlf_gles_copy_target(dst)) {
		return false;
	}
	glViewport(0, 0, dst->base.width, dst->base.height);
	glUseProgram(program);
	glBindTexture(GL_TEXTURE_2D, src->tex);
	glUniform2f(glGetUniformLocation(program, "halfpixel"),
		0.5f / src->base.width, 0.5f / src->base.height);
	glUniform1f(glGetUniformLocation(program, "offset"), offset);
	if (map) {
		glUniform3fv(glGetUniformLocation(program, "map_x"), 1, map->x);
		glUniform3fv(glGetUniformLocation(program, "map_y"), 1, map->y);
	}
	glDrawArrays(GL_TRIANGLES, 0, 3);
	return true;
}

static void composite(GLuint program, struct wlf_gles_texture *src,
		const struct wlf_render_blur_buffer_options *o, int height) {
	const struct wlf_rect *d = &o->dst_box;
	glViewport(d->x, height - d->y - d->height, d->width, d->height);
	glUseProgram(program);
	glBindTexture(GL_TEXTURE_2D, src->tex);
	glUniform2f(glGetUniformLocation(program, "size"), d->width, d->height);
	glUniform1f(glGetUniformLocation(program, "padding"), o->padding);
	glUniform1f(glGetUniformLocation(program, "alpha"), *o->alpha);
	glUniform4fv(glGetUniformLocation(program, "radii"), 1, o->radii);
	glUniform1f(glGetUniformLocation(program, "saturation"), o->saturation);
	glUniform1f(glGetUniformLocation(program, "brightness"), o->brightness);
	glUniform1f(glGetUniformLocation(program, "noise_amount"), o->noise_amount);
	glUniform1f(glGetUniformLocation(program, "material_contrast"), o->material_contrast);
	glUniform4f(glGetUniformLocation(program, "tint"), o->tint.r, o->tint.g, o->tint.b, o->tint.a);
	if (o->blend_mode != WLF_RENDER_BLEND_MODE_NONE) {
		glEnable(GL_BLEND);
		glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	}
	glEnable(GL_SCISSOR_TEST);
	int count;
	const pixman_box32_t *boxes = pixman_region32_rectangles(o->clip, &count);
	for (int i = 0; i < count; i++) {
		const pixman_box32_t *b = &boxes[i];
		glScissor(b->x1, height - b->y2, b->x2 - b->x1, b->y2 - b->y1);
		glDrawArrays(GL_TRIANGLES, 0, 3);
	}
}

bool wlf_gles_add_blur(struct wlf_render_target_info *target,
		const struct wlf_render_blur_buffer_options *o, const struct wlf_blur_mapping *map) {
	struct wlf_gles_renderer *renderer = wlf_gles_render_target_info_from_info(target)->renderer;
	struct wlf_gles_blur *blur = get_blur(renderer);
	if (!blur || !wlf_texture_is_gles(o->texture) ||
			!wlf_gles_copy_program(&blur->down, blur_down_frag_src) ||
			!wlf_gles_copy_program(&blur->up, blur_up_frag_src) ||
			!wlf_gles_copy_program(&blur->final, blur_final_frag_src)) {
		return false;
	}
	int w = o->dst_box.width + 2 * o->padding;
	int h = o->dst_box.height + 2 * o->padding;
	for (int i = 0; i <= o->iterations; i++) {
		w = w > 1 ? w / 2 : 1;
		h = h > 1 ? h / 2 : 1;
		if (!wlf_gles_copy_resize(renderer, &blur->levels[i], w, h)) {
			return false;
		}
	}

	struct wlf_gles_copy_state state;
	if (!wlf_gles_copy_begin(&state)) {
		return false;
	}
	struct wlf_gles_texture *src = wlf_gles_texture_from_texture(o->texture);
	glBindTexture(GL_TEXTURE_2D, src->tex);
	GLint min_filter, mag_filter;
	glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, &min_filter);
	glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, &mag_filter);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	bool ok = filter(blur->down, src, blur->levels[0], o->offset, map);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, min_filter);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, mag_filter);
	const struct wlf_blur_mapping identity = {{1, 0, 0}, {0, 1, 0}};
	for (int i = 1; ok && i <= o->iterations; i++) {
		ok = filter(blur->down, blur->levels[i - 1], blur->levels[i], o->offset, &identity);
	}
	for (int i = o->iterations; ok && i > 0; i--) {
		ok = filter(blur->up, blur->levels[i], blur->levels[i - 1], o->offset, NULL);
	}
	if (ok) {
		glBindFramebuffer(GL_FRAMEBUFFER, state.framebuffer);
		composite(blur->final, blur->levels[0], o, target->buffer_height);
	}
	return wlf_gles_copy_end(&state) && ok;
}
