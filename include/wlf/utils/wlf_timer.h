/**
 * @file        wlf_timer.h
 * @brief       Backend-driven single-shot and repeating timers for wlframe.
 * @details     This file provides a common timer interface and platform implementation hooks.
 *              Timers are driven by the backend event loop and notify a registered listener
 *              when they expire or are destroyed.
 * @author      YaoBing Xiao
 * @date        2026-11-25
 * @version     v1.0
 * @par Copyright(c):
 * @par History:
 *      version: v1.0, YaoBing Xiao, 2026-11-25, initial version\n
 */

#ifndef UTILS_WLF_TIMER_H
#define UTILS_WLF_TIMER_H

#include "wlf/utils/wlf_linked_list.h"

#include <stdbool.h>
#include <stdint.h>

struct wlf_backend;
struct wlf_timer;

/**
 * @brief Timer expiration mode.
 *
 * Specifies whether a timer fires once or repeats at a fixed interval.
 */
enum wlf_timer_mode {
	WLF_TIMER_SINGLE, /**< Fire once, becoming inactive before the callback. */
	WLF_TIMER_REPEAT, /**< Repeat until stopped or destroyed. */
};

/**
 * @brief Listener for timer expiration and lifecycle notifications.
 *
 * The listener is owned by the caller and must remain valid until replaced,
 * removed, or the timer is destroyed. Either callback may be NULL.
 *
 * @note The destroy callback runs before platform resources are released. It
 * must not recursively destroy this timer or destroy its backend.
 */
struct wlf_timer_listener {
	void (*timeout)(void *data, struct wlf_timer *timer); /**< Timer expired. */
	void (*destroy)(void *data, struct wlf_timer *timer); /**< Timer is being destroyed. */
};

/**
 * @brief Platform implementation methods for timer operations.
 *
 * All methods are required and the implementation must remain valid for the
 * timer lifetime. Concrete timer types embed wlf_timer as their first member.
 */
struct wlf_timer_impl {
	/**
	 * @brief Arms or rearms the platform timer.
	 *
	 * @param timer Timer to start.
	 * @param interval_ms Positive interval in milliseconds.
	 * @param mode Single-shot or repeating mode.
	 * @return true on success, false without changing the schedule on failure.
	 */
	bool (*start)(struct wlf_timer *timer, int64_t interval_ms,
		enum wlf_timer_mode mode);

	/**
	 * @brief Disarms the platform timer.
	 *
	 * @param timer Timer to stop.
	 */
	void (*stop)(struct wlf_timer *timer);

	/**
	 * @brief Releases platform resources and frees the concrete timer.
	 *
	 * @param timer Timer to destroy.
	 */
	void (*destroy)(struct wlf_timer *timer);
};

/**
 * @brief Base timer object managed by a backend.
 *
 * The backend owns registered timers and destroys remaining timers during
 * teardown. Timer fields are managed through the timer API.
 *
 * @note All operations and callbacks must run on the backend thread. Destroy
 * the backend only after its event loop returns.
 */
struct wlf_timer {
	const struct wlf_timer_impl *impl; /**< Platform implementation methods */
	struct wlf_backend *backend; /**< Backend owning this timer */
	struct {
		const struct wlf_timer_listener *listener; /**< Registered listener. */
		void *user_data; /**< User data passed to listener callbacks. */
		enum wlf_timer_mode mode; /**< Current timer mode. */
		bool active; /**< Whether the timer is armed. */
	} WLF_PRIVATE;
	struct wlf_linked_list link; /**< List node for linking backend timers */
};

/**
 * @brief Creates a timer using the implementation for the current platform.
 *
 * The timer is initially inactive and has no registered listener.
 *
 * @param backend Backend whose event loop drives the timer.
 * @return Created timer, or NULL if unsupported or creation fails.
 */
struct wlf_timer *wlf_timer_autocreate(struct wlf_backend *backend);

/**
 * @brief Destroys a timer and detaches it from its backend.
 *
 * The registered destroy listener is notified before platform resources are
 * released. This function may be called from the timer's timeout callback.
 *
 * @param timer Timer to destroy. NULL is accepted.
 */
void wlf_timer_destroy(struct wlf_timer *timer);

/**
 * @brief Initializes a concrete timer and registers it with a backend.
 *
 * @param timer Timer to initialize.
 * @param backend Backend that owns the timer.
 * @param impl Platform implementation that remains valid for the timer lifetime.
 */
void wlf_timer_init(struct wlf_timer *timer, struct wlf_backend *backend,
	const struct wlf_timer_impl *impl);

/**
 * @brief Adds a listener for timer expiration and destruction.
 *
 * Only one listener can be registered at a time. Registering another listener
 * replaces the previous listener. Passing NULL removes the listener without
 * changing the timer schedule. The timer does not take ownership of the listener.
 *
 * @param timer Timer to monitor.
 * @param listener Listener owned by the caller, or NULL to remove it.
 * @param data User data passed to listener callbacks.
 */
void wlf_timer_add_listener(struct wlf_timer *timer,
	const struct wlf_timer_listener *listener, void *data);

/**
 * @brief Starts or restarts a timer from the current time.
 *
 * Repeating timers maintain their cadence and coalesce missed expirations into
 * one callback. A failed start leaves the existing schedule and mode unchanged.
 *
 * @param timer Timer to start.
 * @param interval_ms Positive interval in milliseconds.
 * @param mode WLF_TIMER_SINGLE or WLF_TIMER_REPEAT.
 * @return true on success, false if arguments are invalid or arming fails.
 */
bool wlf_timer_start(struct wlf_timer *timer, int64_t interval_ms,
	enum wlf_timer_mode mode);

/**
 * @brief Stops a timer without destroying it or changing its mode.
 *
 * Calling this function on an inactive timer has no effect.
 *
 * @param timer Timer to stop.
 */
void wlf_timer_stop(struct wlf_timer *timer);

/**
 * @brief Gets the timer's configured expiration mode.
 *
 * Stopping a timer does not change its mode.
 *
 * @param timer Timer to query.
 * @return Mode from the last successful start, or WLF_TIMER_SINGLE if never started.
 */
enum wlf_timer_mode wlf_timer_get_mode(const struct wlf_timer *timer);

/**
 * @brief Reports whether a timer is active.
 *
 * Single-shot timers become inactive before their timeout callback runs.
 *
 * @param timer Timer to query.
 * @return true if the timer is armed, false otherwise.
 */
bool wlf_timer_is_active(const struct wlf_timer *timer);

/**
 * @brief Dispatches an expiration notification from a platform implementation.
 *
 * Inactive timers are ignored. The timeout callback may stop, restart, or destroy
 * any timer, including itself.
 *
 * @param timer Timer whose expiration is being dispatched.
 * @note The platform implementation must not access the timer after this call,
 * because the callback may have destroyed it.
 */
void wlf_timer_dispatch(struct wlf_timer *timer);

#endif // UTILS_WLF_TIMER_H
