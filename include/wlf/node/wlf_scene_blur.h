/**
 * @file wlf_scene_blur.h
 * @brief Rounded backdrop and buffer blur nodes.
 */
#ifndef WLF_SCENE_BLUR_H
#define WLF_SCENE_BLUR_H

#include "wlf/node/wlf_scene_node.h"
#include "wlf/types/wlf_color.h"
#include "wlf/math/wlf_rect.h"

enum wlf_scene_blur_source {
	WLF_SCENE_BLUR_SOURCE_BACKDROP,
	WLF_SCENE_BLUR_SOURCE_BUFFER,
};

struct wlf_scene_blur {
	struct wlf_scene_node base;
	enum wlf_scene_blur_source source;
	struct wlf_buffer *buffer; /**< Locked while selected. */
	int width, height; /**< Requested logical size. */
	float radii[4]; /**< Top left, top right, bottom left, bottom right. */
	int iterations;
	float offset, saturation, brightness, noise_amount, material_contrast;
	struct wlf_color tint;

	/* A wlframe scene belongs to a single window. */
	struct wlf_texture *capture;
	struct wlf_listener renderer_destroy;
	struct wlf_rect sample_box; /**< Logical backdrop dependency. */
	bool capture_dirty;
};

/** Create a backdrop blur at (x, y) in parent coordinates. */
struct wlf_scene_blur *wlf_scene_blur_create(struct wlf_scene_node *parent,
	int x, int y, int width, int height);
void wlf_scene_blur_set_size(struct wlf_scene_blur *blur, int width, int height);
void wlf_scene_blur_set_corner_radius(struct wlf_scene_blur *blur,
	float top_left, float top_right, float bottom_left, float bottom_right);
/** Set the number of Dual Kawase iterations (1..8) and sample offset.
 * Zero selects the default of four iterations and 1.8 pixels. */
void wlf_scene_blur_set_blur(struct wlf_scene_blur *blur, int iterations, float offset);
void wlf_scene_blur_set_appearance(struct wlf_scene_blur *blur,
	float saturation, float brightness, const struct wlf_color *tint);
void wlf_scene_blur_set_noise(struct wlf_scene_blur *blur, float amount);
void wlf_scene_blur_set_material_contrast(struct wlf_scene_blur *blur, float contrast);
/** Use a locked buffer. An empty requested size selects the buffer dimensions.
 * Passing NULL hides the node until another source is selected. */
void wlf_scene_blur_set_buffer(struct wlf_scene_blur *blur, struct wlf_buffer *buffer);
void wlf_scene_blur_set_backdrop(struct wlf_scene_blur *blur);
/** Return the filter support in buffer pixels. */
int wlf_scene_blur_get_damage_expansion(const struct wlf_scene_blur *blur, float scale);
/** Include underlying nodes needed to capture a visible backdrop. */
void wlf_scene_blur_prepare(struct wlf_scene_blur *blur, int x, int y,
	pixman_region32_t *remaining);
bool wlf_scene_node_is_blur(const struct wlf_scene_node *node);
struct wlf_scene_blur *wlf_scene_blur_from_node(struct wlf_scene_node *node);

#endif
