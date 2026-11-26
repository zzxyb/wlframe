#ifndef WLF_WALLPAPER_VAAPI_DMABUF_H
#define WLF_WALLPAPER_VAAPI_DMABUF_H

#include <libavutil/frame.h>
#include <va/va_drmcommon.h>

int wallpaper_vaapi_export(const AVFrame *frame,
	VADRMPRIMESurfaceDescriptor *descriptor);
void wallpaper_dmabuf_finish(const VADRMPRIMESurfaceDescriptor *descriptor);

#endif
