utils_examples = {
	'utils_cmd_parser_test': {
		'src': ['utils_cmd_parser_test.c'],
		'dep': [],
	},
}

foreach example, info : utils_examples
	executable(
		example,
		info.get('src', []),
		dependencies: [wlframe] + info.get('dep', []),
	)
endforeach

if is_linux
	executable(
		'utils_timer_test',
		'utils_timer_test.c',
		dependencies: [wlframe],
	)
endif
