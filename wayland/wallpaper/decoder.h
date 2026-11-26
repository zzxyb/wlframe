#ifndef WLF_WALLPAPER_DECODER_H
#define WLF_WALLPAPER_DECODER_H

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>

struct wallpaper_decoder {
	AVFormatContext *format;
	AVCodecContext *codec;
	AVPacket *packet;
	int stream;
	int draining;
};

int wallpaper_decoder_open(struct wallpaper_decoder *decoder, const char *path,
	const char *device);
int wallpaper_decoder_next(struct wallpaper_decoder *decoder, AVFrame *frame);
int wallpaper_decoder_rewind(struct wallpaper_decoder *decoder);
void wallpaper_decoder_finish(struct wallpaper_decoder *decoder);

#endif
