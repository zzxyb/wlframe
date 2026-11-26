wallpaper_deps = [
	wayland_client,
	drm,
	gbm,
	dependency('libavcodec', required: get_option('video-wallpaper')),
	dependency('libavformat', required: get_option('video-wallpaper')),
	dependency('libavutil', required: get_option('video-wallpaper')),
	dependency('libva', version: '>=1.1', required: get_option('video-wallpaper')),
]
have_video_wallpaper = not get_option('video-wallpaper').disabled()
foreach dep : wallpaper_deps
	have_video_wallpaper = have_video_wallpaper and dep.found()
endforeach

if have_video_wallpaper
	wallpaper_protocols = []
	wallpaper_headers = []
	foreach name : ['linux-dmabuf-v1', 'viewporter', 'xdg-shell']
		wallpaper_protocols += [protocols_code[name], protocols_client_header[name]]
		wallpaper_headers += protocols_client_header[name]
	endforeach

	wallpaper_inc = include_directories('.', '../protocols', '../../include')
	wallpaper_lib = static_library(
		'wlf_video_wallpaper',
		['decoder.c', 'vaapi_dmabuf.c', 'wayland_buffer.c', 'gbm_image.c'],
		wallpaper_protocols,
		dependencies: wallpaper_deps,
		include_directories: wallpaper_inc,
	)
	wallpaper = declare_dependency(
		link_with: wallpaper_lib,
		dependencies: wallpaper_deps,
		include_directories: wallpaper_inc,
		sources: wallpaper_headers,
	)
endif
