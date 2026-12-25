#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif

uniform vec2 size;
uniform vec2 center;
uniform float half_size;
uniform vec4 radii;
uniform float inner_offset;
uniform float fade_end;
uniform vec4 color;

// Match the radial distance to the fourth-order curve in the Pixman pass.
float shadowDistance(vec2 p, float radius) {
	vec2 q = abs(p) - half_size + radius;
	float scale = max(q.x, q.y);
	if (min(q.x, q.y) <= 0.0) {
		return scale - radius;
	}
	// Normalize before taking fourth powers to avoid mediump overflow.
	vec2 v = q / scale;
	vec2 v2 = v * v;
	float norm = sqrt(sqrt(dot(v2, v2)));
	return length(v) * (scale - radius / norm);
}

void main() {
	// Texture row zero is sampled at v = 0 by the texture pass.
	vec2 pixel = gl_FragCoord.xy;
	vec2 p = pixel - center;
	vec2 row = p.y < 0.0 ? radii.xy : radii.zw;
	float radius = p.x < 0.0 ? row.x : row.y;
	float dist = shadowDistance(p, radius);
	float d = max(0.0, dist);
	vec2 t = d / vec2(13.0, 42.0);
	float alpha = dot(vec2(0.42, 0.26), exp(-0.5 * t * t));
	alpha *= smoothstep(0.0, 1.0, dist + inner_offset);
	alpha *= smoothstep(0.0, min(fade_end, 52.5), fade_end - d);
	vec2 edge = min(pixel, size - pixel);
	alpha *= smoothstep(0.0, 8.0, min(edge.x, edge.y)) * color.a;
	gl_FragColor = vec4(color.rgb * alpha, alpha);
}
