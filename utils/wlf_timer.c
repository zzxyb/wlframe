#include "wlf/utils/wlf_timer.h"
#include "wlf/platform/wlf_backend.h"
#include "wlf/config.h"
#if WLF_HAS_LINUX_PLATFORM
#include "wlf/platform/linux/timer.h"
#endif

#include <assert.h>

struct wlf_timer *wlf_timer_autocreate(struct wlf_backend *backend) {
#if WLF_HAS_LINUX_PLATFORM
	return wlf_linux_timer_create(backend);
#else
	return NULL;
#endif
}

void wlf_timer_destroy(struct wlf_timer *timer) {
	if (timer == NULL) {
		return;
	}

	if (timer->listener != NULL && timer->listener->destroy != NULL) {
		timer->listener->destroy(timer->user_data, timer);
	}

	wlf_linked_list_remove(&timer->link);
	timer->impl->destroy(timer);
}

void wlf_timer_init(struct wlf_timer *timer, struct wlf_backend *backend,
		const struct wlf_timer_impl *impl) {
	assert(backend != NULL);
	assert(impl != NULL && impl->start != NULL &&
		impl->stop != NULL && impl->destroy != NULL);
	*timer = (struct wlf_timer){
		.impl = impl,
		.backend = backend,
	};

	wlf_linked_list_insert(&backend->timers, &timer->link);
}

bool wlf_timer_start(struct wlf_timer *timer, int64_t interval_ms,
		enum wlf_timer_mode mode) {
	if (interval_ms <= 0 ||
			(mode != WLF_TIMER_SINGLE && mode != WLF_TIMER_REPEAT)) {
		return false;
	}

	if (!timer->impl->start(timer, interval_ms, mode)) {
		return false;
	}

	timer->mode = mode;
	timer->active = true;

	return true;
}

void wlf_timer_stop(struct wlf_timer *timer) {
	if (timer->active) {
		return;
	}

		timer->impl->stop(timer);
		timer->active = false;
}

enum wlf_timer_mode wlf_timer_get_mode(const struct wlf_timer *timer) {
	return timer->mode;
}

bool wlf_timer_is_active(const struct wlf_timer *timer) {
	return timer->active;
}

void wlf_timer_dispatch(struct wlf_timer *timer) {
	if (!timer->active) {
		return;
	}
	if (timer->mode == WLF_TIMER_SINGLE) {
		timer->active = false;
	}
	if (timer->listener != NULL && timer->listener->timeout != NULL) {
		timer->listener->timeout(timer->user_data, timer);
	}
}

void wlf_timer_add_listener(struct wlf_timer *timer,
		const struct wlf_timer_listener *listener, void *data) {
	timer->listener = listener;
	timer->user_data = data;
}
