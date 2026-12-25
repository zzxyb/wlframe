wlf_files += files(
	'wlf_render_target_info.c',
	'wlf_blit_pass.c',
	'wlf_blur_pass.c',
	'wlf_border_pass.c',
	'wlf_rect_pass.c',
	'wlf_texture_pass.c',
	'wlf_vector_pass.c',
	'wlf_shape_geometry.c',
	'wlf_rect_shape_pass.c',
	'wlf_circle_pass.c',
	'wlf_ellipse_pass.c',
	'wlf_line_pass.c',
	'wlf_poly_pass.c',
	'wlf_path_pass.c',
)

if is_linux
	subdir('gles')
	subdir('pixman')
	subdir('vulkan')
endif
