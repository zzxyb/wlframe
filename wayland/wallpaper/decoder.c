#include "decoder.h"

static enum AVPixelFormat select_vaapi(AVCodecContext *codec,
	const enum AVPixelFormat *formats)
{
	(void)codec;
	for (; *formats != AV_PIX_FMT_NONE; formats++) {
		if (*formats == AV_PIX_FMT_VAAPI) {
			return *formats;
		}
	}
	return AV_PIX_FMT_NONE;
}

int wallpaper_decoder_open(struct wallpaper_decoder *decoder, const char *path,
	const char *device)
{
	int ret = avformat_open_input(&decoder->format, path, NULL, NULL);
	if (ret < 0) {
		return ret;
	}
	ret = avformat_find_stream_info(decoder->format, NULL);
	if (ret < 0) {
		return ret;
	}

	const AVCodec *codec;
	ret = av_find_best_stream(decoder->format, AVMEDIA_TYPE_VIDEO, -1, -1,
		&codec, 0);
	if (ret < 0) {
		return ret;
	}
	decoder->stream = ret;
	decoder->codec = avcodec_alloc_context3(codec);
	decoder->packet = av_packet_alloc();
	if (!decoder->codec || !decoder->packet) {
		return AVERROR(ENOMEM);
	}
	ret = avcodec_parameters_to_context(decoder->codec,
		decoder->format->streams[decoder->stream]->codecpar);
	if (ret < 0) {
		return ret;
	}
	ret = av_hwdevice_ctx_create(&decoder->codec->hw_device_ctx,
		AV_HWDEVICE_TYPE_VAAPI, device, NULL, 0);
	if (ret < 0) {
		return ret;
	}

	decoder->codec->get_format = select_vaapi;
	// Leave room for surfaces still held by the compositor.
	decoder->codec->extra_hw_frames = 4;
	return avcodec_open2(decoder->codec, codec, NULL);
}

int wallpaper_decoder_next(struct wallpaper_decoder *decoder, AVFrame *frame)
{
	for (;;) {
		int ret = avcodec_receive_frame(decoder->codec, frame);
		if (ret != AVERROR(EAGAIN)) {
			return ret;
		}
		if (decoder->draining) {
			return AVERROR_BUG;
		}

		do {
			ret = av_read_frame(decoder->format, decoder->packet);
			if (ret < 0) {
				break;
			}
			if (decoder->packet->stream_index == decoder->stream) {
				break;
			}
			av_packet_unref(decoder->packet);
		} while (1);

		if (ret == AVERROR_EOF) {
			decoder->draining = 1;
			ret = avcodec_send_packet(decoder->codec, NULL);
		} else if (ret >= 0) {
			ret = avcodec_send_packet(decoder->codec, decoder->packet);
			av_packet_unref(decoder->packet);
		}
		if (ret < 0) {
			return ret;
		}
	}
}

int wallpaper_decoder_rewind(struct wallpaper_decoder *decoder)
{
	AVStream *stream = decoder->format->streams[decoder->stream];
	int64_t start = stream->start_time == AV_NOPTS_VALUE ? 0 : stream->start_time;
	int ret = av_seek_frame(decoder->format, decoder->stream, start,
		AVSEEK_FLAG_BACKWARD);
	if (ret >= 0) {
		avcodec_flush_buffers(decoder->codec);
		decoder->draining = 0;
	}
	return ret;
}

void wallpaper_decoder_finish(struct wallpaper_decoder *decoder)
{
	av_packet_free(&decoder->packet);
	avcodec_free_context(&decoder->codec);
	avformat_close_input(&decoder->format);
}
