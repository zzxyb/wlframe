#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif

varying vec2 uv;
uniform vec4 radii;
uniform float alpha;
uniform float padding;
uniform sampler2D tex;
uniform vec2 size;
uniform float saturation;
uniform float brightness;
uniform float noise_amount;
uniform float material_contrast;
uniform vec4 tint;

float grain(vec2 p) {
	return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453);
}

void main() {
	vec2 v_pos = vec2(uv.x, 1.0 - uv.y);
	vec2 pixel = v_pos * size;
	vec4 color = texture2D(tex, (pixel + padding) / (size + 2.0 * padding));
	float luma = dot(color.rgb, vec3(0.2126, 0.7152, 0.0722));
	color.rgb = mix(vec3(luma), color.rgb, saturation) * brightness;
	color.rgb = mix(color.rgb, tint.rgb * color.a, tint.a);
	luma = dot(color.rgb, vec3(0.2126, 0.7152, 0.0722));
	float contrast_dir = smoothstep(0.50, 0.95, luma) -
		(1.0 - smoothstep(0.05, 0.50, luma));
	color.rgb -= vec3(contrast_dir * material_contrast * color.a);
	float noise = grain(floor(v_pos * size)) - 0.5;
	color.rgb += vec3(noise * noise_amount * color.a);
	color.rgb = clamp(color.rgb, vec3(0.0), vec3(color.a));

	vec2 row = v_pos.y < 0.5 ? radii.xy : radii.zw;
	float r = v_pos.x < 0.5 ? row.x : row.y;
	vec2 q = r - min(pixel, size - pixel);
	float coverage = 1.0;
	if (min(q.x, q.y) > 0.0) {
		vec2 v = q / r;
		v *= v;
		coverage = clamp(0.5 + r * (1.0 - sqrt(sqrt(dot(v, v)))), 0.0, 1.0);
	}
	gl_FragColor = color * (alpha * coverage);
}
