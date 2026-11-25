#include "wlf/platform/linux/timer.h"
#include "wlf/platform/wlf_backend.h"
#include "wlf/utils/wlf_log.h"

#include <errno.h>
#include <poll.h>
#include <stdlib.h>
#include <sys/timerfd.h>
#include <unistd.h>

struct wlf_linux_timer {
	struct wlf_timer base;
	int fd;
};

static bool timer_start(struct wlf_timer *timer, int64_t interval_ms,
		enum wlf_timer_mode mode) {
	struct wlf_linux_timer *linux_timer = (struct wlf_linux_timer *)timer;
	struct itimerspec spec = {0};
	int64_t seconds = interval_ms / 1000;
	spec.it_value.tv_sec = (time_t)seconds;
	if ((int64_t)spec.it_value.tv_sec != seconds) {
		return false;
	}
	spec.it_value.tv_nsec = (interval_ms % 1000) * 1000000;
	if (mode == WLF_TIMER_REPEAT) {
		spec.it_interval = spec.it_value;
	}
	if (timerfd_settime(linux_timer->fd, 0, &spec, NULL) < 0) {
		wlf_log_errno(WLF_ERROR, "Failed to arm timer");
		return false;
	}
	return true;
}

static void timer_stop(struct wlf_timer *timer) {
	struct wlf_linux_timer *linux_timer = (struct wlf_linux_timer *)timer;
	struct itimerspec spec = {0};
	if (timerfd_settime(linux_timer->fd, 0, &spec, NULL) < 0) {
		wlf_log_errno(WLF_ERROR, "Failed to disarm timer");
	}
}

static void timer_destroy(struct wlf_timer *timer) {
	struct wlf_linux_timer *linux_timer = (struct wlf_linux_timer *)timer;
	wlf_backend_remove_event_source(timer->backend, linux_timer->fd, linux_timer);
	close(linux_timer->fd);
	free(linux_timer);
}

static const struct wlf_timer_impl timer_impl = {
	.start = timer_start,
	.stop = timer_stop,
	.destroy = timer_destroy,
};

static void timer_dispatch(struct wlf_backend *backend, int fd,
		uint32_t revents, void *data) {
	struct wlf_linux_timer *timer = data;
	if (revents & (POLLERR | POLLHUP | POLLNVAL)) {
		wlf_log(WLF_ERROR, "Timer event source failed");
		wlf_timer_stop(&timer->base);
		return;
	}
	uint64_t expirations;
	ssize_t size;
	do {
		size = read(fd, &expirations, sizeof(expirations));
	} while (size < 0 && errno == EINTR);
	if (size == (ssize_t)sizeof(expirations)) {
		/* Coalesce expirations; the callback may destroy timer. */
		wlf_timer_dispatch(&timer->base);
	} else if (size < 0 && errno != EAGAIN) {
		wlf_log_errno(WLF_ERROR, "Failed to read timer");
	}
}

struct wlf_timer *wlf_linux_timer_create(struct wlf_backend *backend) {
	struct wlf_linux_timer *timer = calloc(1, sizeof(*timer));
	if (timer == NULL) {
		return NULL;
	}
	timer->fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
	if (timer->fd < 0) {
		wlf_log_errno(WLF_ERROR, "Failed to create timerfd");
		free(timer);
		return NULL;
	}
	if (!wlf_backend_add_event_source(backend, timer->fd, POLLIN,
			timer_dispatch, timer)) {
		close(timer->fd);
		free(timer);
		return NULL;
	}
	wlf_timer_init(&timer->base, backend, &timer_impl);
	return &timer->base;
}
