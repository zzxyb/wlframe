sh = find_program('sh', native: true)
embed = files('embed.sh')

shaders = [
	'blit.vert',
	'blit.frag',
	'blur_down.frag',
	'blur_up.frag',
	'blur_final.frag',
	'border.vert',
	'border.frag',
	'rect.vert',
	'rect.frag',
	'shadow.vert',
	'shadow.frag',
	'texture.vert',
	'texture.frag',
	'vector.vert',
	'vector.frag',
]

foreach name : shaders
	output = name.underscorify() + '_src.h'
	var = name.underscorify() + '_src'
	wlf_files += custom_target(
		output,
		command: [sh, embed, var],
		input: name,
		output: output,
		feed: true,
		capture: true,
	)
endforeach
