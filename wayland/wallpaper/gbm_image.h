#ifndef WLF_WALLPAPER_GBM_IMAGE_H
#define WLF_WALLPAPER_GBM_IMAGE_H

#include "wlf/dmabuf/wlf_dmabuf.h"

struct wallpaper_gbm_image {
	int fd;
	struct gbm_device *device;
	struct gbm_bo *bo;
};

int wallpaper_gbm_image_load(struct wallpaper_gbm_image *image, const char *path,
	const char *render_node, struct wlf_dmabuf_attributes *attributes);
void wallpaper_gbm_image_finish(struct wallpaper_gbm_image *image);

#endif
