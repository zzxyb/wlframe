#include "wlf/node/wlf_scene_blur.h"
#include "wlf/node/wlf_rect_node.h"
#include "wlf/node/wlf_scene_tree.h"
#include "wlf/scene/wlf_scene.h"
#include "wlf/swapchain/wlf_swapchain.h"
#include "wlf/window/wlf_window.h"
#include "wlf/pass/wlf_blit_pass.h"
#include "wlf/pass/wlf_blur_pass.h"
#include "wlf/renderer/pixman/renderer.h"
#include "wlf/types/wlf_pixel_format.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
	if (!(expr)) { \
		fprintf(stderr, "Line %d: %s failed\n", __LINE__, #expr); \
		return EXIT_FAILURE; \
	} \
} while (0)

static uint32_t pixels[64][64];

static bool begin_access(struct wlf_buffer *buffer, uint32_t flags,
		void **data, uint32_t *format, size_t *stride) {
	*data = pixels;
	*format = WLF_FORMAT_ARGB8888;
	*stride = sizeof(pixels[0]);
	return true;
}

static void end_access(struct wlf_buffer *buffer) {
}

static const struct wlf_buffer_impl buffer_impl = {
	.destroy = wlf_buffer_finish,
	.begin_data_ptr_access = begin_access,
	.end_data_ptr_access = end_access,
};

static void present(struct wlf_swapchain *swapchain, const pixman_region32_t *damage) {
}

static void schedule_frame(struct wlf_window *window) {
}

/* Exercise real scene ordering and damage without a display server. */
static int test_backdrop(struct wlf_renderer *renderer, struct wlf_buffer *buffer) {
	struct wlf_swapchain chain = {
		.impl = &(struct wlf_swapchain_impl){.present = present},
		.width = 64, .height = 64, .back = buffer,
	};
	struct wlf_window window = {
		.impl = &(struct wlf_window_impl){.schedule_frame = schedule_frame},
		.state = {
			.renderer = renderer, .swapchain = &chain, .scale = 1,
			.geometry = {.width = 64, .height = 64},
			.server_side_decorated = true, .background_color = WLF_COLOR_BLACK,
		},
	};
	wlf_signal_init(&window.events.expose);
	wlf_signal_init(&window.events.resize);
	struct wlf_scene *scene = wlf_scene_create(&window);
	CHECK(scene);
	struct wlf_scene_node *root = &scene->tree->base;
	struct wlf_rect_node *under = wlf_rect_node_create(root, 0, 0, 24, 64, &WLF_COLOR_RED);
	struct wlf_scene_blur *blur = wlf_scene_blur_create(root, 24, 8, 32, 48);
	struct wlf_rect_node *over = wlf_rect_node_create(root, 0, 0, 24, 64, &WLF_COLOR_WHITE);
	CHECK(under && blur && over);
	wlf_scene_blur_set_blur(blur, 1, 1);
	wlf_scene_blur_set_appearance(blur, 1, 1, &WLF_COLOR_TRANSPARENT);
	wlf_scene_blur_set_noise(blur, 0);
	wlf_scene_blur_set_material_contrast(blur, 0);
	CHECK(wlf_scene_commit(scene));
	CHECK(pixels[32][23] == 0xffffffff);
	CHECK((pixels[32][24] & 0xff0000) && !(pixels[32][24] & 0xffff));

	/* A change outside the panel, behind opaque foreground, must reach it. */
	wlf_rect_node_set_color(under, &WLF_COLOR_BLUE);
	CHECK(wlf_scene_commit(scene));
	CHECK((pixels[32][24] & 0xff) && !(pixels[32][24] & 0xffff00));
	uint32_t snapshot[64][64];
	memcpy(snapshot, pixels, sizeof(pixels));
	wlf_scene_damage_whole(scene);
	CHECK(wlf_scene_commit(scene));
	CHECK(memcmp(snapshot, pixels, sizeof(pixels)) == 0);

	/* Swap sources and verify that a fresh backdrop does not capture itself. */
	struct wlf_readonly_data_buffer *source = wlf_readonly_data_buffer_create(
		WLF_FORMAT_ARGB8888, sizeof(snapshot[0]), 64, 64, snapshot);
	CHECK(source);
	wlf_scene_blur_set_buffer(blur, &source->base);
	CHECK(wlf_scene_commit(scene));
	CHECK(pixels[32][24] == 0xffffffff);
	wlf_scene_blur_set_backdrop(blur);
	wlf_readonly_data_buffer_drop(source);
	CHECK(wlf_scene_commit(scene));
	CHECK(memcmp(snapshot, pixels, sizeof(pixels)) == 0);
	wlf_scene_destroy(scene);
	return EXIT_SUCCESS;
}

int main(void) {
	struct wlf_pixman_renderer *renderer = wlf_pixman_renderer_create_from_backend(NULL);
	CHECK(renderer);
	struct wlf_buffer buffer;
	wlf_buffer_init(&buffer, &buffer_impl, 64, 64);
	struct wlf_render_target_info *target = wlf_renderer_begin_buffer_pass(
		&renderer->base, &buffer, NULL);
	CHECK(target);

	/* Capture a red/blue boundary, then update one pixel of the snapshot. */
	for (int y = 0; y < 64; y++) {
		for (int x = 0; x < 64; x++) {
			pixels[y][x] = y < 32 ? 0xffff0000 : 0xff0000ff;
		}
	}
	struct wlf_texture *src = wlf_render_pass_capture_blur(target);
	struct wlf_texture *dst = wlf_render_pass_capture_blur(target);
	CHECK(src && dst);
	memset(pixels, 0, sizeof(pixels));
	pixels[0][0] = 0xff00ff00;
	pixman_region32_t damage;
	pixman_region32_init_rect(&damage, 0, 0, 1, 1);
	CHECK(wlf_render_pass_update_blur_capture(target, &src, NULL, &damage));
	struct wlf_blit_texture_options blit = {
		.texture = src, .dst_texture = dst,
		.src_box = {0, 64, 64, -64}, .dst_box = {64, 0, -64, 64},
		.filter_mode = WLF_SCALE_FILTER_NEAREST,
	};
	CHECK(wlf_render_pass_blit(target, &blit));
	uint32_t result[64][64];
	CHECK(wlf_texture_read_pixels(dst, &(struct wlf_texture_read_pixels_options){
		.data = result, .stride = sizeof(result[0]), .format = WLF_FORMAT_ARGB8888,
	}));
	CHECK(result[63][63] == 0xff00ff00 && result[63][62] == 0xffff0000);
	CHECK(result[0][0] == 0xff0000ff);
	blit.src_box.width = 65;
	CHECK(!wlf_render_pass_blit(target, &blit));
	blit.src_box.width = 64;
	blit.dst_texture = src;
	CHECK(!wlf_render_pass_blit(target, &blit));

	/* A clipped rounded blur preserves the corners and mixes the boundary. */
	memset(pixels, 0, sizeof(pixels));
	pixman_region32_union_rect(&damage, &damage, 0, 0, 48, 64);
	CHECK(wlf_render_pass_add_blur(target, &(struct wlf_render_blur_buffer_options){
		.texture = src, .dst_box = {0, 0, 64, 64}, .clip = &damage,
		.radii = {16, 0, 0, 0}, .iterations = 1, .offset = 1,
		.saturation = 1, .brightness = 1,
	}));
	CHECK(!pixels[0][0] && !pixels[32][48]);
	CHECK(pixels[5][32] == 0xffff0000 && pixels[60][32] == 0xff0000ff);
	CHECK((pixels[32][32] & 0xff) && (pixels[32][32] & 0xff0000));

	struct wlf_scene_blur *blur = wlf_scene_blur_create(NULL, 0, 0, 0, 0);
	CHECK(blur && wlf_scene_node_invisible(&blur->base));
	size_t locks = buffer.n_locks;
	wlf_scene_blur_set_buffer(blur, &buffer);
	CHECK(buffer.n_locks == locks + 1 && blur->base.state.width == 64);
	wlf_scene_blur_set_backdrop(blur);
	CHECK(buffer.n_locks == locks && wlf_scene_node_invisible(&blur->base));
	wlf_scene_node_destroy(&blur->base);
	pixman_region32_fini(&damage);
	wlf_texture_destroy(src);
	wlf_texture_destroy(dst);
	wlf_render_target_info_destroy(target);
	CHECK(test_backdrop(&renderer->base, &buffer) == EXIT_SUCCESS);
	wlf_buffer_drop(&buffer);
	wlf_renderer_destroy(&renderer->base);
	return EXIT_SUCCESS;
}
