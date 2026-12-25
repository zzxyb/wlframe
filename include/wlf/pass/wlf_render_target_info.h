/**
 * @file        wlf_render_target_info.h
 * @brief       Render target information interface in wlframe.
 * @details     This file defines the generic render target info abstraction used by
 *              rendering passes. Implementations provide lifecycle and renderer access.
 * @author      YaoBing Xiao
 * @date        2026-04-13
 * @version     v1.0
 * @par Copyright(c):
 * @par History:
 *      version: v1.0, YaoBing Xiao, 2026-04-13, initial version\n
 */

#ifndef PASS_WLF_RENDER_TARGET_INFO_H
#define PASS_WLF_RENDER_TARGET_INFO_H

#include "wlf/renderer/wlf_renderer.h"
#include "wlf/utils/wlf_signal.h"

#include <pixman.h>

struct wlf_render_target_info;
struct wlf_rect;
struct wlf_blit_texture_options;
struct wlf_render_blur_buffer_options;
struct wlf_blur_mapping;

/**
 * @brief Virtual method table for render target info implementations.
 */
struct wlf_render_target_info_impl {
	/**
	 * @brief Destroys render target specific resources.
	 *
	 * @param render_target Render target info instance.
	 */
	void (*destroy)(struct wlf_render_target_info *render_target);

	/**
	 * @brief Gets renderer associated with this render target.
	 *
	 * @param render_target Render target info instance.
	 * @return Renderer bound to this render target, or NULL when unavailable.
	 */
	struct wlf_renderer *(*get_renderer)(struct wlf_render_target_info *render_target);
	bool (*blit)(struct wlf_render_target_info *target,
		const struct wlf_blit_texture_options *options);
	struct wlf_texture *(*capture)(struct wlf_render_target_info *target,
		struct wlf_texture *previous, const struct wlf_rect *box,
		const pixman_region32_t *damage);
	bool (*add_blur)(struct wlf_render_target_info *target,
		const struct wlf_render_blur_buffer_options *options,
		const struct wlf_blur_mapping *mapping);
};

/**
 * @brief Base render target info object.
 */
struct wlf_render_target_info {
	const struct wlf_render_target_info_impl *impl; /**< Implementation vtable */
	int logical_width, /**< Render target width in logical pixels. */ logical_height; /**< Target size in logical coordinates. */
	int buffer_width, /**< Render buffer width in pixels. */ buffer_height;   /**< Target size in physical pixels. */
	double scale;                      /**< Logical-to-buffer pixel scale. */
	struct {
		struct wlf_signal destroy; /**< Emitted before target info is destroyed */
	} events;
};

/**
 * @brief Initializes a render target info object.
 *
 * @param render_target Render target info object to initialize.
 * @param impl Implementation vtable.
 */
void wlf_render_target_info_init(struct wlf_render_target_info *render_target,
	const struct wlf_render_target_info_impl *impl);

/**
 * @brief Destroys a render target info object.
 *
 * Calls implementation-specific destroy callback and emits destroy signal.
 *
 * @param render_target Render target info object to destroy.
 */
void wlf_render_target_info_destroy(struct wlf_render_target_info *render_target);

/**
 * @brief Converts a logical region into a covering buffer-pixel region.
 *
 * @param render_target Render target to inspect or convert.
 * @param logical Source region in logical coordinates.
 * @param buffer Destination region in buffer-pixel coordinates.
 */
void wlf_render_target_info_scale_region(
	const struct wlf_render_target_info *render_target,
	const pixman_region32_t *logical, pixman_region32_t *buffer);

#endif // PASS_WLF_RENDER_TARGET_INFO_H
