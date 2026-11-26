#include "vaapi_dmabuf.h"

#include <errno.h>
#include <stdint.h>
#include <unistd.h>
#include <libavutil/hwcontext.h>
#include <libavutil/hwcontext_vaapi.h>

int wallpaper_vaapi_export(const AVFrame *frame,
	VADRMPRIMESurfaceDescriptor *descriptor)
{
	if (frame->format != AV_PIX_FMT_VAAPI || !frame->hw_frames_ctx) {
		return AVERROR(EINVAL);
	}

	const AVHWFramesContext *frames = (const void *)frame->hw_frames_ctx->data;
	const AVVAAPIDeviceContext *device = frames->device_ctx->hwctx;
	VASurfaceID surface = (uintptr_t)frame->data[3];
	// Exporting a surface does not wait for VA-API to finish writing it.
	if (vaSyncSurface(device->display, surface) != VA_STATUS_SUCCESS) {
		return AVERROR(EIO);
	}

	VAStatus status = vaExportSurfaceHandle(device->display, surface,
		VA_SURFACE_ATTRIB_MEM_TYPE_DRM_PRIME_2,
		VA_EXPORT_SURFACE_READ_ONLY | VA_EXPORT_SURFACE_COMPOSED_LAYERS,
		descriptor);
	return status == VA_STATUS_SUCCESS ? 0 : AVERROR(ENOSYS);
}

void wallpaper_dmabuf_finish(const VADRMPRIMESurfaceDescriptor *descriptor)
{
	for (uint32_t i = 0; i < descriptor->num_objects; i++) {
		close(descriptor->objects[i].fd);
	}
}
