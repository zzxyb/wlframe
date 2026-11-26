#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <libavutil/mem.h>
#include <libavutil/time.h>

#include "decoder.h"
#include "window.h"

static int play(struct wallpaper_window *window, struct wallpaper_buffers *buffers,
	struct wallpaper_decoder *decoder, AVFrame *frame)
{
	AVStream *stream = decoder->format->streams[decoder->stream];
	AVRational rate = av_guess_frame_rate(decoder->format, stream, NULL);
	int64_t interval = rate.num > 0 && rate.den > 0
		? av_rescale_q(1, av_inv_q(rate), AV_TIME_BASE_Q) : AV_TIME_BASE / 30;
	int64_t pts_origin = AV_NOPTS_VALUE;
	int64_t deadline = av_gettime_relative();
	int64_t clock_origin = deadline;
	bool have_frame = false;

	while (!wallpaper_stopped && !window->closed) {
		int ret = wallpaper_decoder_next(decoder, frame);
		if (ret == AVERROR_EOF && have_frame) {
			ret = wallpaper_decoder_rewind(decoder);
			if (ret < 0) {
				return ret;
			}
			pts_origin = AV_NOPTS_VALUE;
			have_frame = false;
			continue;
		}
		if (ret < 0) {
			fprintf(stderr, "Video decode failed\n");
			return ret;
		}

		int64_t pts = frame->best_effort_timestamp;
		if (pts != AV_NOPTS_VALUE) {
			int64_t timestamp = av_rescale_q(pts, stream->time_base, AV_TIME_BASE_Q);
			if (pts_origin == AV_NOPTS_VALUE) {
				pts_origin = timestamp;
				clock_origin = deadline;
			}
			int64_t target = av_sat_add64(clock_origin, av_sat_sub64(timestamp, pts_origin));
			if (!have_frame || target >= av_sat_sub64(deadline, interval)) {
				deadline = target;
			}
		}

		while (!wallpaper_stopped && !window->closed) {
			int64_t remaining = av_sat_sub64(deadline, av_gettime_relative());
			if (remaining <= 0 && !buffers->frame_callback && buffers->count < 4) {
				break;
			}
			int timeout = remaining > 100000 || remaining <= 0 ? 100
				: (remaining + 999) / 1000;
			if (wallpaper_window_wait(window->display, timeout) < 0) {
				return AVERROR(EIO);
			}
		}
		if (wallpaper_stopped || window->closed) {
			break;
		}

		ret = wallpaper_buffer_present(buffers, window->display, window->dmabuf,
			window->surface, &window->destination, frame);
		if (ret < 0) {
			fprintf(stderr, "VA-API DMA-BUF export or Wayland import failed\n");
			return ret;
		}
		av_frame_unref(frame);
		deadline = av_sat_add64(deadline, interval);
		have_frame = true;
	}
	return 0;
}

int main(int argc, char **argv)
{
	if (argc == 2 && !strcmp(argv[1], "--help")) {
		printf("Usage: %s VIDEO [VAAPI_DEVICE]\n", argv[0]);
		return 0;
	}
	if (argc < 2 || argc > 3) {
		fprintf(stderr, "Usage: %s VIDEO [VAAPI_DEVICE]\n", argv[0]);
		return 2;
	}
	wallpaper_handle_signals();

	struct wallpaper_window window = {0};
	struct wallpaper_decoder decoder = {0};
	struct wallpaper_buffers buffers;
	wallpaper_buffers_init(&buffers);
	AVFrame *frame = av_frame_alloc();

	int ret = frame ? wallpaper_window_open(&window) : AVERROR(ENOMEM);
	if (ret == 0) {
		if (!wallpaper_stopped && !window.closed) {
			char *node = NULL;
			if (argc == 2) {
				node = wallpaper_dmabuf_render_node(window.display, window.registry,
					window.dmabuf_name, window.dmabuf_version, window.surface);
				if (node) {
					fprintf(stderr, "VA-API device from Wayland DMA-BUF feedback: %s\n", node);
				} else {
					fprintf(stderr, "No render node from Wayland DMA-BUF feedback, using FFmpeg device selection\n");
				}
			}
			ret = wallpaper_decoder_open(&decoder, argv[1], argc == 3 ? argv[2] : node);
			av_free(node);
			if (ret < 0) {
				fprintf(stderr, "Cannot open video or initialize VA-API\n");
			} else {
				ret = play(&window, &buffers, &decoder, frame);
			}
		}
	}
	if (ret < 0) {
		char message[AV_ERROR_MAX_STRING_SIZE];
		av_strerror(ret, message, sizeof(message));
		fprintf(stderr, "%s\n", message);
	}
	wallpaper_buffers_finish(&buffers);
	wallpaper_window_finish(&window);
	av_frame_free(&frame);
	wallpaper_decoder_finish(&decoder);
	return ret < 0;
}
