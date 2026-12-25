/**
 * @file        wlf_renderer.h
 * @brief       Renderer interface and backend abstraction for wlframe.
 * @details     This file defines the renderer abstraction layer, allowing wlframe
 *              to support multiple rendering backends (such as GPU and CPU).
 *              It includes the renderer type enumeration, implementation interface,
 *              and functions for renderer creation and destruction.
 *
 * @author      YaoBing Xiao
 * @date        2025-11-03
 * @version     v1.0
 * @par Copyright:
 * @par History:
 *      version: v1.0, 2025-11-03, initial version.
 */

#ifndef RENDERER_WLF_RENDERER_H
#define RENDERER_WLF_RENDERER_H

#include "wlf/utils/wlf_signal.h"
#include "wlf/texture/wlf_texture.h"
#include "wlf/buffer/wlf_buffer.h"

struct wlf_renderer;
struct wlf_backend;
struct wlf_render_target_info;
struct wlf_shadow_options;

/**
 * @struct wlf_buffer_pass_options
 * @brief Options used when beginning a render pass for a buffer.
 */
struct wlf_buffer_pass_options {
	const pixman_region32_t *damage; /**< Damage that will be rendered. */
};

/**
 * @enum wlf_renderer_type
 * @brief Renderer backend types.
 *
 * This enumeration specifies the type of renderer backend in use.
 * It helps wlframe choose appropriate rendering methods.
 */
enum wlf_renderer_type {
	GPU, /**< GPU-based renderer, typically using Vulkan or OpenGL. */
	CPU, /**< CPU-based renderer, typically using software rasterization (e.g., Pixman). */
};

/**
 * @struct wlf_renderer_impl
 * @brief Renderer implementation interface.
 *
 * This structure defines function pointers used by specific renderer implementations.
 * Custom renderers (e.g., VulkanRenderer, PixmanRenderer) must implement these callbacks.
 */
struct wlf_renderer_impl {
	void (*destroy)(struct wlf_renderer *render); /**< Releases implementation-specific resources. */
	/**
	 * @brief Begins rendering to a supported buffer.
	 *
	 * @param renderer Renderer to use.
	 * @param buffer Destination buffer.
	 * @param options Buffer rendering options.
	 * @return New render target, or NULL if unsupported or initialization fails.
	 */
	struct wlf_render_target_info *(*begin_buffer_pass)(
		struct wlf_renderer *renderer, struct wlf_buffer *buffer,
		const struct wlf_buffer_pass_options *options);
	/**
	 * @brief Creates a texture from a supported buffer.
	 *
	 * @param renderer Renderer to use.
	 * @param buffer Source buffer.
	 * @return New texture, or NULL if unsupported or allocation fails.
	 */
	struct wlf_texture *(*texture_from_buffer)(struct wlf_renderer *renderer,
		struct wlf_buffer *buffer);
	/** Create a rounded shadow texture for nine-slice rendering. */
	struct wlf_texture *(*shadow_texture_create)(struct wlf_renderer *renderer,
		const struct wlf_shadow_options *options);
};

/**
 * @struct wlf_renderer
 * @brief Core renderer object.
 *
 * This structure represents an initialized renderer with backend information,
 * event signals, and optional implementation data.
 */
struct wlf_renderer {
	const struct wlf_renderer_impl *impl; /**< Implementation virtual method table. */

	struct {
		struct wlf_signal destroy;  /**< Signal emitted when the renderer is destroyed. */
	} events;

	void *data;                    /**< Backend-specific user data (opaque pointer). */

	struct {
		bool damage;               /**< Whether the renderer supports damage-based partial updates. */
	} features;                    /**< Optional renderer feature capabilities. */

	enum wlf_renderer_type type;   /**< Type of renderer backend. */
};

/**
 * @brief Automatically creates a renderer instance for the given backend.
 *
 * This function selects and creates a suitable renderer implementation based
 * on the backend capabilities.
 *
 * @param backend Pointer to the backend used to create the renderer.
 * @return Pointer to the created renderer, or NULL on failure.
 */
struct wlf_renderer *wlf_renderer_autocreate(struct wlf_backend *backend);

/**
 * @brief Destroys a renderer instance.
 * @param render Pointer to the renderer to destroy
 */
void wlf_renderer_destroy(struct wlf_renderer *render);

/**
 * @brief Begins a render pass for a buffer using the renderer backend.
 *
 * @param renderer Renderer that will perform the rendering.
 * @param buffer Buffer to render into.
 * @param options Render-pass options, or NULL for default options.
 * @return Backend-independent render target info, or NULL on failure.
 */
struct wlf_render_target_info *wlf_renderer_begin_buffer_pass(
	struct wlf_renderer *renderer, struct wlf_buffer *buffer,
	const struct wlf_buffer_pass_options *options);

/**
 * @brief Initializes a renderer instance with the given implementation.
 *
 * This function initializes a renderer structure with backend-specific
 * implementation callbacks and sets up its internal state.
 *
 * @param render Pointer to the renderer to initialize.
 * @param impl Pointer to the renderer implementation interface.
 */
void wlf_renderer_init(struct wlf_renderer *render,
	const struct wlf_renderer_impl *impl);

#endif // RENDERER_WLF_RENDERER_H
