#include "wlf/platform/wlf_backend.h"
#include "wlf/utils/wlf_log.h"
#include "wlf/utils/wlf_time.h"
#include "wlf/utils/wlf_timer.h"

#include <inttypes.h>
#include <stdlib.h>

struct timer_test {
	struct wlf_backend *backend;
	int64_t start_time;
	unsigned int repeat_count;
	bool finished;
};

static int64_t monotonic_msec(void) {
	struct timespec now;
	wlf_get_monotonic_time(&now);
	return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static void single_timeout(void *data, struct wlf_timer *timer) {
	struct timer_test *test = data;
	wlf_log(WLF_INFO, "[+%" PRId64 " ms] Single timer fired (2500 ms)",
		monotonic_msec() - test->start_time);
}

static void repeat_timeout(void *data, struct wlf_timer *timer) {
	struct timer_test *test = data;
	test->repeat_count++;
	wlf_log(WLF_INFO, "[+%" PRId64 " ms] Repeat timer fired: %u (1000 ms interval)",
		monotonic_msec() - test->start_time, test->repeat_count);

	if (test->repeat_count == 5) {
		wlf_timer_stop(timer);
		wlf_log(WLF_INFO, "Repeat timer stopped after 5 callbacks; exiting event loop");
		test->finished = true;
		wlf_backend_quit(test->backend);
	}
}

static const struct wlf_timer_listener single_listener = {
	.timeout = single_timeout,
};

static const struct wlf_timer_listener repeat_listener = {
	.timeout = repeat_timeout,
};

int main(void) {
	wlf_log_init(WLF_INFO, NULL);

	struct timer_test test = {0};
	test.backend = wlf_backend_autocreate();
	if (test.backend == NULL) {
		wlf_log(WLF_ERROR, "Failed to create backend; run inside a Wayland or X11 session");
		return EXIT_FAILURE;
	}

	struct wlf_timer *single = wlf_timer_autocreate(test.backend);
	struct wlf_timer *repeat = wlf_timer_autocreate(test.backend);
	if (single == NULL || repeat == NULL) {
		wlf_log(WLF_ERROR, "Failed to create timers");
		wlf_backend_destroy(test.backend);
		return EXIT_FAILURE;
	}

	wlf_timer_add_listener(single, &single_listener, &test);
	wlf_timer_add_listener(repeat, &repeat_listener, &test);
	test.start_time = monotonic_msec();
	if (!wlf_timer_start(single, 2500, WLF_TIMER_SINGLE) ||
			!wlf_timer_start(repeat, 1000, WLF_TIMER_REPEAT)) {
		wlf_log(WLF_ERROR, "Failed to start timers");
		wlf_backend_destroy(test.backend);
		return EXIT_FAILURE;
	}

	wlf_log(WLF_INFO, "Using %s backend: single at 2500 ms, repeat every 1000 ms",
		test.backend->impl->name);
	wlf_log(WLF_INFO, "Watch the timer logs; the event loop exits after 5 repeat callbacks");
	wlf_backend_exe(test.backend);
	wlf_backend_destroy(test.backend);
	return test.finished ? EXIT_SUCCESS : EXIT_FAILURE;
}
