#include "wlf/platform/wlf_backend.h"
#include "wlf/utils/wlf_timer.h"
#include "wlf/config.h"
#include "wlf/platform/wlf_theme.h"
#include "wlf/utils/wlf_linked_list.h"
#include "wlf/utils/wlf_log.h"
#include "wlf/utils/wlf_env.h"
#include "wlf/utils/wlf_signal.h"
#if WLF_HAS_LINUX_PLATFORM
#include "wlf/platform/wayland/backend.h"
#include "wlf/platform/xcb/backend.h"
#elif WLF_HAS_MACOS_PLATFORM
#include "wlf/platform/macos/backend.h"
#elif WLF_HAS_WINDOWS_PLATFORM
#include "wlf/platform/windows/backend.h"
#endif

#include <stdlib.h>
#include <string.h>
#include <assert.h>

void wlf_backend_init(struct wlf_backend *backend,
		const struct wlf_backend_impl *impl) {
	assert(impl->destroy != NULL &&
		impl->name != NULL &&
		impl->exe != NULL &&
		impl->native_display != NULL);

	*backend = (struct wlf_backend){
		.impl = impl,
	};

	wlf_signal_init(&backend->events.destroy);
	wlf_signal_init(&backend->events.output_added);
	wlf_signal_init(&backend->events.output_removed);
	wlf_linked_list_init(&backend->outputs);
	wlf_linked_list_init(&backend->timers);
}

struct wlf_backend *wlf_backend_autocreate(void) {
	struct wlf_backend *backend = NULL;

#if WLF_HAS_LINUX_PLATFORM
	const char *requested = wlf_get_env("WLF_BACKEND");
	const char *wayland_display = wlf_get_env("WAYLAND_DISPLAY");
	const char *display = wlf_get_env("DISPLAY");
	if (requested != NULL && strcmp(requested, "wayland") != 0 &&
			strcmp(requested, "xcb") != 0) {
		wlf_log(WLF_ERROR, "Unknown WLF_BACKEND: %s", requested);
		return NULL;
	}
	if ((requested != NULL && strcmp(requested, "wayland") == 0) ||
			(requested == NULL && wayland_display != NULL && *wayland_display != '\0')) {
		struct wlf_wl_backend *wayland = wayland_backend_create();
		backend = wayland != NULL ? &wayland->base : NULL;
	}
	if ((requested != NULL && strcmp(requested, "xcb") == 0) ||
			(requested == NULL && backend == NULL && display != NULL && *display != '\0')) {
		struct wlf_xcb_backend *xcb = wlf_xcb_backend_create();
		backend = xcb != NULL ? &xcb->base : NULL;
	}
#elif WLF_HAS_MACOS_PLATFORM
	struct wlf_backend_macos *macos = macos_backend_create();
	backend = macos != NULL ? &macos->base : NULL;
	if (backend == NULL) {
		wlf_log(WLF_ERROR, "Failed to create Mac backend");
		return NULL;
	}
#elif WLF_HAS_WINDOWS_PLATFORM
	struct wlf_windows_backend *windows = windows_backend_create();
	backend = windows != NULL ? &windows->base : NULL;
	if (backend == NULL) {
		wlf_log(WLF_ERROR, "Failed to create Windows backend");
		return NULL;
	}
#endif

	if (backend != NULL) {
		wlf_backend_init_theme(backend);
	}
	return backend;
}

bool wlf_backend_init_theme(struct wlf_backend *backend) {
	assert(backend != NULL);
	if (backend->theme != NULL) {
		return true;
	}

	backend->theme = wlf_theme_autocreate();
	if (backend->theme == NULL) {
		wlf_log(WLF_INFO, "No system theme backend is available");
		return false;
	}
	return true;
}

void wlf_backend_destroy(struct wlf_backend *backend) {
	if (backend == NULL) {
		return;
	}

	wlf_log(WLF_DEBUG, "Destroying backend %s", backend->impl->name);

	wlf_signal_emit_mutable(&backend->events.destroy, NULL);
	assert(wlf_linked_list_empty(&backend->events.destroy.listener_list));
	while (!wlf_linked_list_empty(&backend->timers)) {
		struct wlf_timer *timer = wlf_container_of(backend->timers.next, timer, link);
		wlf_timer_destroy(timer);
	}
	wlf_theme_destroy(backend->theme);
	backend->theme = NULL;
	free(backend->event_sources);
	backend->event_sources = NULL;
	backend->event_source_count = 0;
	backend->event_source_capacity = 0;

	if (backend->impl && backend->impl->destroy) {
		backend->impl->destroy(backend);
	} else {
		free(backend);
	}
}

void wlf_backend_exe(struct wlf_backend *backend) {
	backend->impl->exe(backend);
}

bool wlf_backend_add_event_source(struct wlf_backend *backend,
		int fd, short events,
		wlf_backend_event_source_dispatch_t dispatch,
		void *data) {
	assert(backend != NULL);
	assert(dispatch != NULL);

	if (fd < 0) {
		wlf_log(WLF_ERROR, "Invalid fd for backend event source");
		return false;
	}

	if (backend->event_source_count == backend->event_source_capacity) {
		size_t new_capacity = backend->event_source_capacity == 0 ? 4 : backend->event_source_capacity * 2;
		void *new_sources = realloc(backend->event_sources,
			new_capacity * sizeof(*backend->event_sources));
		if (new_sources == NULL) {
			wlf_log_errno(WLF_ERROR, "Failed to grow backend event source array");
			return false;
		}

		backend->event_sources = new_sources;
		backend->event_source_capacity = new_capacity;
	}

	if (backend->next_event_source_id == UINT64_MAX) {
		return false;
	}
	backend->event_sources[backend->event_source_count].id = ++backend->next_event_source_id;
	backend->event_sources[backend->event_source_count].fd = fd;
	backend->event_sources[backend->event_source_count].events = events;
	backend->event_sources[backend->event_source_count].dispatch = dispatch;
	backend->event_sources[backend->event_source_count].data = data;
	backend->event_source_count++;

	return true;
}

bool wlf_backend_remove_event_source(struct wlf_backend *backend,
		int fd, void *data) {
	assert(backend != NULL);

	for (size_t i = 0; i < backend->event_source_count; ++i) {
		if (backend->event_sources[i].fd == fd && backend->event_sources[i].data == data) {
			if (i + 1 < backend->event_source_count) {
				memmove(&backend->event_sources[i],
					&backend->event_sources[i + 1],
					(backend->event_source_count - i - 1) * sizeof(*backend->event_sources));
			}

			backend->event_source_count--;
			return true;
		}
	}

	return false;
}

void wlf_backend_quit(struct wlf_backend *backend) {
	backend->running = false;
}

bool wlf_backend_supports_server_side_decorations(
		const struct wlf_backend *backend) {
	assert(backend != NULL);
	return backend->features.server_side_decorations;
}
