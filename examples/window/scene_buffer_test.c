#include "wlf/allocator/wl-shm/allocator.h"
#include "wlf/buffer/wl-shm/buffer.h"
#include "wlf/node/wlf_scene_buffer.h"
#include "wlf/node/wlf_scene_tree.h"
#include "wlf/renderer/pixman/renderer.h"
#include "wlf/pass/wlf_render_target_info.h"
#include "wlf/window/wlf_window.h"
#include "wlf/scene/wlf_scene.h"
#include "wlf/wayland/wlf_capture.h"

#include <drm_fourcc.h>
#include <stdio.h>
#include <sys/socket.h>
#include <unistd.h>
#include <wayland-client.h>

#define CHECK(expr) do { if (!(expr)) { \
	fprintf(stderr, "Failed at line %d: %s\n", __LINE__, #expr); \
	return 1; \
} } while (0)

int main(void) {
	// Only client-side requests are needed. Leave the server end unread.
	int fds[2];
	CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
	struct wl_display *display = wl_display_connect_to_fd(fds[0]);
	CHECK(display);
	struct wl_registry *registry = wl_display_get_registry(display);
	struct wl_shm *shm = wl_registry_bind(registry, 1, &wl_shm_interface, 1);
	struct wlf_wl_shm_allocator alloc = { .wl_shm = shm };
	struct wlf_wl_shm_buffer *src = wlf_wl_shm_buffer_create(&alloc,
		2, 1, DRM_FORMAT_ARGB8888);
	CHECK(src);
	struct wl_buffer *proxy = wlf_buffer_get_wl_buffer(&src->base);
	CHECK(proxy && proxy == src->wl_buffer);
	struct wl_shm_pool *pool = wl_shm_create_pool(shm, src->shm.fd, src->size);
	struct wl_buffer *foreign = wl_shm_pool_create_buffer(pool, 0, 2, 1, 8,
		WL_SHM_FORMAT_ARGB8888);
	CHECK(foreign && !wlf_buffer_try_from_wl_buffer(foreign));
	wl_buffer_destroy(foreign);
	wl_shm_pool_destroy(pool);

	struct wlf_buffer *buffer = wlf_buffer_try_from_wl_buffer(proxy);
	CHECK(buffer == &src->base && buffer->n_locks == 1);
	wlf_buffer_drop(&src->base);
	struct wlf_pixman_renderer *renderer = wlf_pixman_renderer_create_from_backend(NULL);
	CHECK(renderer);
	struct wlf_window window = { .state.renderer = &renderer->base };
	struct wlf_scene_tree *root = wlf_root_scene_tree_create();
	CHECK(root);
	root->base.window = &window;
	struct wlf_scene_buffer *node = wlf_scene_buffer_create(&root->base, NULL);
	CHECK(node);
	struct wlf_scene_node *base = &node->texture_node.base;
	CHECK(wlf_scene_node_invisible(base));
	uint32_t *pixels = src->data;
	pixels[0] = 0xff123456;
	pixels[1] = 0xff334455;
	CHECK(wlf_scene_buffer_set_buffer(node, buffer));
	CHECK(!wlf_scene_node_invisible(base) && base->state.width == 2);
	wlf_scene_buffer_set_dest_size(node, 8, 0);
	uint32_t out[2];
	struct wlf_texture_read_pixels_options readback = {
		.data = out, .stride = sizeof(out), .format = DRM_FORMAT_ARGB8888,
	};
	pixels[0] = 0xffabcdef;
	CHECK(wlf_texture_read_pixels(node->texture_node.texture, &readback));
	CHECK(out[0] == 0xff123456);
	struct wlf_texture *original = node->texture_node.texture;
	pixman_region32_t damage;
	pixman_region32_init(&damage);
	CHECK(wlf_scene_buffer_set_buffer_with_damage(node, buffer, &damage));
	CHECK(wlf_texture_read_pixels(original, &readback));
	CHECK(out[0] == 0xff123456);
	// Deliberately change a pixel outside damage. It must not be uploaded.
	pixels[1] = 0xff998877;
	pixman_region32_union_rect(&damage, &damage, -1, 0, 2, 1);
	// A nearest-filtered source pixel covers four logical pixels after scaling.
	struct wlf_scene scene = { .window = &window, .frame_scheduled = true };
	window.state.geometry.width = 32;
	window.state.geometry.height = 16;
	pixman_region32_init(&scene.damage);
	wlf_scene_node_set_position(base, 3, 5);
	base->scene = &scene;
	node->texture_node.filter_mode = WLF_SCALE_FILTER_NEAREST;
	CHECK(wlf_scene_buffer_set_buffer_with_damage(node, buffer, &damage));
	pixman_box32_t *box = pixman_region32_extents(&scene.damage);
	CHECK(box->x1 == 3 && box->x2 == 7 && box->y1 == 5 && box->y2 == 6);
	base->scene = NULL;
	pixman_region32_fini(&scene.damage);
	wlf_scene_node_set_position(base, 0, 0);
	CHECK(node->texture_node.texture == original);
	CHECK(wlf_texture_read_pixels(original, &readback));
	CHECK(out[0] == 0xffabcdef && out[1] == 0xff334455);
	pixman_region32_fini(&damage);
	CHECK(base->state.width == 8 && base->state.height == 1);
	void *data;
	uint32_t format;
	size_t stride;
	CHECK(wlf_buffer_begin_data_ptr_access(buffer, WLF_BUFFER_DATA_PTR_ACCESS_WRITE,
		&data, &format, &stride));
	CHECK(!wlf_scene_buffer_set_buffer(node, buffer));
	wlf_buffer_end_data_ptr_access(buffer);
	wlf_buffer_unlock(buffer);
	CHECK(wlf_texture_read_pixels(node->texture_node.texture, &readback));
	CHECK(out[0] == 0xffabcdef);

	struct wlf_wl_shm_buffer *dst = wlf_wl_shm_buffer_create(&alloc,
		8, 1, DRM_FORMAT_ARGB8888);
	CHECK(dst);
	struct wlf_texture_pass *pass = wlf_texture_pass_auto_create(&renderer->base);
	struct wlf_render_target_info *target = wlf_renderer_begin_buffer_pass(
		&renderer->base, &dst->base, NULL);
	CHECK(pass && target);
	target->scale = 1;
	node->texture_node.filter_mode = WLF_SCALE_FILTER_NEAREST;
	wlf_texture_node_render(&node->texture_node, pass, target, NULL);
	wlf_render_target_info_destroy(target);
	for (int i = 0; i < 8; i++) {
		CHECK(((uint32_t *)dst->data)[i] == (i < 4 ? 0xffabcdef : 0xff334455));
	}
	wlf_render_texture_pass_destroy(pass);
	wlf_buffer_drop(&dst->base);
	CHECK(wlf_scene_buffer_set_buffer(node, NULL));
	CHECK(wlf_scene_node_invisible(base));
	// A rotated frame must transform its damage along with its pixels.
	struct wlf_wl_shm_buffer *rotated = wlf_wl_shm_buffer_create(&alloc,
		1, 2, DRM_FORMAT_ARGB8888);
	CHECK(rotated);
	pixels = rotated->data;
	pixels[0] = 0xff000001;
	pixels[1] = 0xff000002;
	struct wlf_capture_frame frame = {
		.buffer = &rotated->base, .transform = WL_OUTPUT_TRANSFORM_90,
	};
	CHECK(wlf_capture_frame_present(&frame, node));
	pixels[0] = 0xff000003;
	pixels[1] = 0xff000004;
	pixman_region32_init_rect(&damage, 0, 0, 1, 1);
	frame.damage = &damage;
	CHECK(wlf_capture_frame_present(&frame, node));
	CHECK(wlf_texture_read_pixels(node->texture_node.texture, &readback));
	CHECK(out[0] == 0xff000002 && out[1] == 0xff000003);
	pixman_region32_fini(&damage);
	wlf_buffer_drop(&rotated->base);
	wlf_scene_node_destroy(&root->base);
	wlf_renderer_destroy(&renderer->base);
	wl_shm_destroy(shm);
	wl_registry_destroy(registry);
	wl_display_disconnect(display);
	close(fds[1]);
	return 0;
}
