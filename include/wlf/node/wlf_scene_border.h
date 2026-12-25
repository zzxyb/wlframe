/**
 * @file wlf_scene_border.h
 * @brief Inward rectangle outline with independent corner radii.
 */
#ifndef WLF_SCENE_BORDER_H
#define WLF_SCENE_BORDER_H

#include "wlf/node/wlf_scene_node.h"
#include "wlf/types/wlf_color.h"

/** Border geometry is expressed in logical pixels. */
struct wlf_scene_border {
	struct wlf_scene_node base;
	struct wlf_color color;
	float top_left_radius, top_right_radius;
	float bottom_left_radius, bottom_right_radius;
	float border_width;
};

/**
 * Create an outline inside the given bounds. The center is transparent.
 * Width and radii are limited to half the shorter side. Negative and
 * non-finite values become zero. A zero-width border is invisible.
 */
struct wlf_scene_border *wlf_scene_border_create(struct wlf_scene_node *parent,
	int x, int y, uint32_t width, uint32_t height,
	float top_left_radius, float top_right_radius,
	float bottom_left_radius, float bottom_right_radius,
	float border_width, const struct wlf_color *color);

/** Resize the outline and clamp its width and radii to the new bounds. */
void wlf_scene_border_set_size(struct wlf_scene_border *border,
	uint32_t width, uint32_t height);
void wlf_scene_border_set_color(struct wlf_scene_border *border,
	const struct wlf_color *color);
void wlf_scene_border_set_border_width(struct wlf_scene_border *border,
	float border_width);

/** @name Radius setters return true when the effective radius changes.
 * @{
 */
bool wlf_scene_border_set_top_left_radius(struct wlf_scene_border *border,
	float radius);
bool wlf_scene_border_set_top_right_radius(struct wlf_scene_border *border,
	float radius);
bool wlf_scene_border_set_bottom_left_radius(struct wlf_scene_border *border,
	float radius);
bool wlf_scene_border_set_bottom_right_radius(struct wlf_scene_border *border,
	float radius);
/** @} */

bool wlf_scene_node_is_border(const struct wlf_scene_node *node);
struct wlf_scene_border *wlf_scene_border_from_node(struct wlf_scene_node *node);

#endif // WLF_SCENE_BORDER_H
