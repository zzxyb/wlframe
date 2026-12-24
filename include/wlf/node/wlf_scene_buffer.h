#ifndef WLF_SCENE_BUFFER_H
#define WLF_SCENE_BUFFER_H

#include "wlf/node/wlf_texture_node.h"

/** A texture node displaying a snapshot of the last submitted buffer.
 * Use &node->texture_node.base for positioning and destruction. */
struct wlf_scene_buffer {
	struct wlf_texture_node texture_node;
	uint32_t dst_width, dst_height;
};

/** Create under a window scene. NULL buffer starts hidden. */
struct wlf_scene_buffer *wlf_scene_buffer_create(
	struct wlf_scene_node *parent, struct wlf_buffer *buffer);

/** Snapshot synchronously, even when resubmitting the same buffer.
 * Call after the producer has finished writing (e.g. capture frame ready).
 * The caller retains ownership and may reuse the source on return.
 * NULL clears the node. Failed imports preserve the previous frame. */
bool wlf_scene_buffer_set_buffer(struct wlf_scene_buffer *node,
	struct wlf_buffer *buffer);

/** Update changed pixels in buffer coordinates. NULL damage refreshes the
 * full image, an empty region leaves an existing image untouched. New sizes
 * and incompatible texture formats require a full snapshot. */
bool wlf_scene_buffer_set_buffer_with_damage(struct wlf_scene_buffer *node,
	struct wlf_buffer *buffer, const pixman_region32_t *damage);

/** Zero on either axis tracks that dimension of each new frame. */
void wlf_scene_buffer_set_dest_size(struct wlf_scene_buffer *node,
	uint32_t width, uint32_t height);

#endif
