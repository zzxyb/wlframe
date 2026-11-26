#include "wayland_buffer.h"
#include "vaapi_dmabuf.h"

#include <errno.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <libavutil/mem.h>
#include <xf86drm.h>
#include "linux-dmabuf-v1-client-protocol.h"

struct device_feedback {
	dev_t main_device;
	bool have_device;
	bool done;
};

static void feedback_done(void *data, struct zwp_linux_dmabuf_feedback_v1 *feedback)
{
	(void)feedback;
	struct device_feedback *device = data;
	device->done = true;
}

static void feedback_table(void *data, struct zwp_linux_dmabuf_feedback_v1 *feedback,
	int32_t fd, uint32_t size)
{
	(void)data;
	(void)feedback;
	(void)size;
	close(fd);
}

static void feedback_main_device(void *data,
	struct zwp_linux_dmabuf_feedback_v1 *feedback, struct wl_array *id)
{
	(void)feedback;
	struct device_feedback *device = data;
	if (id->size == sizeof(device->main_device)) {
		memcpy(&device->main_device, id->data, sizeof(device->main_device));
		device->have_device = true;
	}
}

static void feedback_tranche_done(void *data, struct zwp_linux_dmabuf_feedback_v1 *feedback)
{
	(void)data;
	(void)feedback;
}

static void feedback_tranche_array(void *data,
	struct zwp_linux_dmabuf_feedback_v1 *feedback, struct wl_array *array)
{
	(void)data;
	(void)feedback;
	(void)array;
}

static void feedback_tranche_flags(void *data,
	struct zwp_linux_dmabuf_feedback_v1 *feedback, uint32_t flags)
{
	(void)data;
	(void)feedback;
	(void)flags;
}

static const struct zwp_linux_dmabuf_feedback_v1_listener device_listener = {
	.done = feedback_done,
	.format_table = feedback_table,
	.main_device = feedback_main_device,
	.tranche_done = feedback_tranche_done,
	.tranche_target_device = feedback_tranche_array,
	.tranche_formats = feedback_tranche_array,
	.tranche_flags = feedback_tranche_flags,
};

char *wallpaper_dmabuf_render_node(struct wl_display *display, struct wl_registry *registry,
	uint32_t name, uint32_t version, struct wl_surface *surface)
{
	if (version < ZWP_LINUX_DMABUF_V1_GET_SURFACE_FEEDBACK_SINCE_VERSION) {
		return NULL;
	}
	// Use a separate v4 binding for feedback. The import binding remains v3.
	struct zwp_linux_dmabuf_v1 *dmabuf = wl_registry_bind(registry, name,
		&zwp_linux_dmabuf_v1_interface, ZWP_LINUX_DMABUF_V1_GET_SURFACE_FEEDBACK_SINCE_VERSION);
	if (!dmabuf) {
		return NULL;
	}
	struct zwp_linux_dmabuf_feedback_v1 *feedback =
		zwp_linux_dmabuf_v1_get_surface_feedback(dmabuf, surface);
	char *node = NULL;
	if (feedback) {
		struct device_feedback device = {0};
		zwp_linux_dmabuf_feedback_v1_add_listener(feedback, &device_listener, &device);
		if (wl_display_roundtrip(display) >= 0 && device.done && device.have_device) {
			drmDevicePtr drm_device;
			if (drmGetDeviceFromDevId(device.main_device, 0, &drm_device) == 0) {
				if (drm_device->available_nodes & (1 << DRM_NODE_RENDER)) {
					node = av_strdup(drm_device->nodes[DRM_NODE_RENDER]);
				}
				drmFreeDevice(&drm_device);
			}
		}
		zwp_linux_dmabuf_feedback_v1_destroy(feedback);
	}
	zwp_linux_dmabuf_v1_destroy(dmabuf);
	return node;
}

struct wallpaper_buffer {
	struct wallpaper_buffers *owner;
	struct wl_list link;
	struct wl_buffer *proxy;
	AVFrame *frame;
};

static void buffer_destroy(struct wallpaper_buffer *buffer)
{
	wl_list_remove(&buffer->link);
	buffer->owner->count--;
	wl_buffer_destroy(buffer->proxy);
	av_frame_free(&buffer->frame);
	free(buffer);
}

static void buffer_release(void *data, struct wl_buffer *proxy)
{
	(void)proxy;
	buffer_destroy(data);
}

static const struct wl_buffer_listener buffer_listener = {
	.release = buffer_release,
};

struct import_result {
	struct wl_buffer *proxy;
	bool done;
};

static void params_created(void *data, struct zwp_linux_buffer_params_v1 *params,
	struct wl_buffer *proxy)
{
	(void)params;
	struct import_result *result = data;
	result->proxy = proxy;
	result->done = true;
}

static void params_failed(void *data, struct zwp_linux_buffer_params_v1 *params)
{
	(void)params;
	struct import_result *result = data;
	result->done = true;
}

static const struct zwp_linux_buffer_params_v1_listener params_listener = {
	.created = params_created,
	.failed = params_failed,
};

static int create_buffer(struct wl_display *display,
	struct zwp_linux_buffer_params_v1 *params, int32_t width, int32_t height,
	uint32_t format, struct wl_buffer **proxy)
{
	int ret = AVERROR(ENOTSUP);
	struct import_result result = {0};
	zwp_linux_buffer_params_v1_add_listener(params, &params_listener, &result);
	zwp_linux_buffer_params_v1_create(params, width, height, format, 0);
	// The compositor can complete the import asynchronously.
	while (!result.done) {
		if (wl_display_dispatch(display) < 0) {
			ret = AVERROR(EIO);
			break;
		}
	}
	*proxy = result.proxy;
	if (result.proxy) {
		ret = 0;
	}

	return ret;
}

int wallpaper_buffer_import(struct wl_display *display, struct zwp_linux_dmabuf_v1 *dmabuf,
	const struct wlf_dmabuf_attributes *attributes, struct wl_buffer **proxy)
{
	struct zwp_linux_buffer_params_v1 *params = zwp_linux_dmabuf_v1_create_params(dmabuf);
	if (!params) {
		return AVERROR(ENOMEM);
	}
	for (int i = 0; i < attributes->n_planes; i++) {
		zwp_linux_buffer_params_v1_add(params, attributes->fd[i], i,
			attributes->offset[i], attributes->stride[i],
			attributes->modifier >> 32, (uint32_t)attributes->modifier);
	}
	int ret = create_buffer(display, params, attributes->width, attributes->height,
		attributes->format, proxy);
	zwp_linux_buffer_params_v1_destroy(params);
	return ret;
}

static int import_buffer(struct wl_display *display,
	struct zwp_linux_dmabuf_v1 *dmabuf, const AVFrame *frame,
	struct wl_buffer **proxy)
{
	VADRMPRIMESurfaceDescriptor descriptor = {0};
	int ret = wallpaper_vaapi_export(frame, &descriptor);
	if (ret < 0) {
		return ret;
	}

	struct zwp_linux_buffer_params_v1 *params = NULL;
	ret = AVERROR(ENOTSUP);
	if (descriptor.num_layers != 1 || !descriptor.layers[0].num_planes ||
			descriptor.layers[0].num_planes > 4 ||
			frame->width <= 0 || frame->height <= 0 ||
			(uint32_t)frame->width > descriptor.width ||
			(uint32_t)frame->height > descriptor.height) {
		goto finish;
	}

	params = zwp_linux_dmabuf_v1_create_params(dmabuf);
	if (!params) {
		ret = AVERROR(ENOMEM);
		goto finish;
	}
	for (uint32_t i = 0; i < descriptor.layers[0].num_planes; i++) {
		uint32_t object = descriptor.layers[0].object_index[i];
		if (object >= descriptor.num_objects) {
			goto finish;
		}
		uint64_t modifier = descriptor.objects[object].drm_format_modifier;
		zwp_linux_buffer_params_v1_add(params, descriptor.objects[object].fd,
			i, descriptor.layers[0].offset[i], descriptor.layers[0].pitch[i],
			modifier >> 32, (uint32_t)modifier);
	}
	ret = create_buffer(display, params, frame->width, frame->height,
		descriptor.layers[0].drm_format, proxy);

finish:
	if (params) {
		zwp_linux_buffer_params_v1_destroy(params);
	}
	wallpaper_dmabuf_finish(&descriptor);
	return ret;
}

static void frame_done(void *data, struct wl_callback *callback, uint32_t time)
{
	(void)time;
	struct wallpaper_buffers *buffers = data;
	wl_callback_destroy(callback);
	buffers->frame_callback = NULL;
}

static const struct wl_callback_listener frame_listener = {
	.done = frame_done,
};

void wallpaper_buffers_init(struct wallpaper_buffers *buffers)
{
	wl_list_init(&buffers->inflight);
	buffers->count = 0;
	buffers->frame_callback = NULL;
}

void wallpaper_buffers_finish(struct wallpaper_buffers *buffers)
{
	if (buffers->frame_callback) {
		wl_callback_destroy(buffers->frame_callback);
		buffers->frame_callback = NULL;
	}
	struct wallpaper_buffer *buffer, *tmp;
	wl_list_for_each_safe(buffer, tmp, &buffers->inflight, link) {
		buffer_destroy(buffer);
	}
}

void wallpaper_buffer_attach(struct wl_surface *surface, struct wl_buffer *proxy,
	const struct wallpaper_surface_size *destination, int32_t buffer_width, int32_t buffer_height)
{
	wl_surface_attach(surface, proxy, 0, 0);
	if (wl_surface_get_version(surface) >= WL_SURFACE_DAMAGE_BUFFER_SINCE_VERSION) {
		wl_surface_damage_buffer(surface, 0, 0, buffer_width, buffer_height);
	} else {
		int32_t width = destination->width > 0 ? destination->width : buffer_width;
		int32_t height = destination->height > 0 ? destination->height : buffer_height;
		wl_surface_damage(surface, 0, 0, width, height);
	}
}

int wallpaper_buffer_present(struct wallpaper_buffers *buffers,
	struct wl_display *display, struct zwp_linux_dmabuf_v1 *dmabuf,
	struct wl_surface *surface, const struct wallpaper_surface_size *destination,
	const AVFrame *frame)
{
	if (buffers->frame_callback) {
		return AVERROR(EAGAIN);
	}

	struct wallpaper_buffer *buffer = calloc(1, sizeof(*buffer));
	if (!buffer) {
		return AVERROR(ENOMEM);
	}
	buffer->frame = av_frame_clone(frame);
	if (!buffer->frame) {
		free(buffer);
		return AVERROR(ENOMEM);
	}
	int ret = import_buffer(display, dmabuf, frame, &buffer->proxy);
	if (ret >= 0) {
		buffers->frame_callback = wl_surface_frame(surface);
		if (!buffers->frame_callback) {
			ret = AVERROR(ENOMEM);
		}
	}
	if (ret < 0) {
		if (buffer->proxy) {
			wl_buffer_destroy(buffer->proxy);
		}
		av_frame_free(&buffer->frame);
		free(buffer);
		return ret;
	}

	buffer->owner = buffers;
	wl_list_insert(&buffers->inflight, &buffer->link);
	buffers->count++;
	wl_buffer_add_listener(buffer->proxy, &buffer_listener, buffer);
	wallpaper_buffer_attach(surface, buffer->proxy, destination, frame->width, frame->height);
	wl_callback_add_listener(buffers->frame_callback, &frame_listener, buffers);
	wl_surface_commit(surface);
	return 0;
}
