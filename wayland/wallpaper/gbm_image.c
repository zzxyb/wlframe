#define _POSIX_C_SOURCE 200809L

#include "gbm_image.h"
#include "wlf/image/wlf_image.h"

#include <drm_fourcc.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/dma-buf.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

static int copy_pixels(uint8_t *map, uint32_t stride, const struct wlf_image *image)
{
	int channels = wlf_image_get_channels(image);
	if (channels < 1 || channels > 4 || image->bit_depth != WLF_IMAGE_BIT_DEPTH_8 ||
			image->width > image->stride / (unsigned int)channels || image->width > stride / 4) {
		return -ENOTSUP;
	}

	bool gray = image->format == WLF_COLOR_TYPE_GRAY ||
		image->format == WLF_COLOR_TYPE_GRAY_ALPHA;
	bool alpha = image->format == WLF_COLOR_TYPE_RGBA ||
		image->format == WLF_COLOR_TYPE_GRAY_ALPHA;

	for (uint32_t y = 0; y < image->height; y++) {
		const uint8_t *src = image->data + (size_t)y * image->stride;
		uint8_t *dst = map + (size_t)y * stride;
		for (uint32_t x = 0; x < image->width; x++, src += channels, dst += 4) {
			unsigned int a = alpha ? src[channels - 1] : 255;
			unsigned int r = src[0];
			unsigned int g = gray ? r : src[1];
			unsigned int b = gray ? r : src[2];
			// DRM ARGB8888 uses little-endian BGRA and Wayland premultiplied alpha.
			dst[0] = (b * a + 127) / 255;
			dst[1] = (g * a + 127) / 255;
			dst[2] = (r * a + 127) / 255;
			dst[3] = a;
		}
	}
	return 0;
}

static int sync_write(int fd, uint64_t phase)
{
	struct dma_buf_sync sync = {.flags = DMA_BUF_SYNC_WRITE | phase};
	int ret;
	do {
		ret = ioctl(fd, DMA_BUF_IOCTL_SYNC, &sync);
	} while (ret < 0 && (errno == EINTR || errno == EAGAIN));
	return ret < 0 ? -errno : 0;
}

static int upload_pixels(struct gbm_bo *bo, const struct wlf_image *image,
	const struct wlf_dmabuf_attributes *attributes)
{
	uint32_t stride;
	void *map_data;
	uint8_t *map = gbm_bo_map(bo, 0, 0, image->width, image->height,
		GBM_BO_TRANSFER_WRITE, &stride, &map_data);
	if (map) {
		int ret = copy_pixels(map, stride, image);
		gbm_bo_unmap(bo, map_data);
		return ret;
	}

	// Some GBM drivers cannot map the BO even when its exported layout is linear.
	if (attributes->modifier != DRM_FORMAT_MOD_LINEAR || attributes->n_planes != 1) {
		return -ENOTSUP;
	}
	int fd = attributes->fd[0];
	uint32_t offset = attributes->offset[0];
	stride = attributes->stride[0];
	uint64_t length = (uint64_t)stride * image->height + offset;
	off_t size = lseek(fd, 0, SEEK_END);
	if (size < 0) {
		return -errno;
	}
	if (!length || length > (uint64_t)size || length > SIZE_MAX) {
		return -EINVAL;
	}
	map = mmap(NULL, length, PROT_WRITE, MAP_SHARED, fd, 0);
	if (map == MAP_FAILED) {
		return -errno;
	}
	int ret = sync_write(fd, DMA_BUF_SYNC_START);
	if (ret == 0) {
		ret = copy_pixels(map + offset, stride, image);
		int end = sync_write(fd, DMA_BUF_SYNC_END);
		if (ret == 0) {
			ret = end;
		}
	}
	munmap(map, length);
	return ret;
}

static int export_bo(struct gbm_bo *bo, struct wlf_dmabuf_attributes *attributes)
{
	int planes = gbm_bo_get_plane_count(bo);
	if (planes <= 0 || planes > GBM_MAX_PLANES) {
		return -ENOTSUP;
	}
	*attributes = (struct wlf_dmabuf_attributes){
		.width = gbm_bo_get_width(bo),
		.height = gbm_bo_get_height(bo),
		.format = gbm_bo_get_format(bo),
		.modifier = gbm_bo_get_modifier(bo),
	};
	for (int i = 0; i < planes; i++) {
		int fd = gbm_bo_get_fd_for_plane(bo, i);
		if (fd < 0) {
			wlf_dmabuf_attributes_finish(attributes);
			return -EIO;
		}
		attributes->fd[i] = fd;
		attributes->stride[i] = gbm_bo_get_stride_for_plane(bo, i);
		attributes->offset[i] = gbm_bo_get_offset(bo, i);
		attributes->n_planes++;
	}
	return 0;
}

int wallpaper_gbm_image_load(struct wallpaper_gbm_image *image, const char *path,
	const char *render_node, struct wlf_dmabuf_attributes *attributes)
{
	struct wlf_image *decoded = wlf_image_load(path);
	if (!decoded) {
		return -EINVAL;
	}
	int ret = -ENOTSUP;
	if (!decoded->data || !decoded->width || !decoded->height ||
			decoded->width > INT32_MAX || decoded->height > INT32_MAX) {
		goto finish;
	}

	image->fd = open(render_node, O_RDWR | O_CLOEXEC);
	if (image->fd < 0) {
		ret = -errno;
		goto finish;
	}
	image->device = gbm_create_device(image->fd);
	if (!image->device) {
		ret = -ENODEV;
		goto finish;
	}

	uint32_t format = decoded->is_opaque ? DRM_FORMAT_XRGB8888 : DRM_FORMAT_ARGB8888;
	uint64_t linear = DRM_FORMAT_MOD_LINEAR;
	image->bo = gbm_bo_create_with_modifiers2(image->device, decoded->width,
		decoded->height, format, &linear, 1, GBM_BO_USE_RENDERING);
	if (!image->bo) {
		image->bo = gbm_bo_create(image->device, decoded->width, decoded->height,
			format, GBM_BO_USE_LINEAR | GBM_BO_USE_RENDERING);
	}
	if (!image->bo) {
		ret = -ENOTSUP;
		goto finish;
	}
	ret = export_bo(image->bo, attributes);
	if (ret == 0) {
		ret = upload_pixels(image->bo, decoded, attributes);
		if (ret < 0) {
			wlf_dmabuf_attributes_finish(attributes);
		}
	}

finish:
	wlf_image_destroy(decoded);
	return ret;
}

void wallpaper_gbm_image_finish(struct wallpaper_gbm_image *image)
{
	if (image->bo) {
		gbm_bo_destroy(image->bo);
	}
	if (image->device) {
		gbm_device_destroy(image->device);
	}
	if (image->fd >= 0) {
		close(image->fd);
	}
}
