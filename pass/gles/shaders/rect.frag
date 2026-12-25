#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif

uniform vec4 color;

uniform vec4 box; // Center and half size in framebuffer pixels.
uniform vec4 radii;

void main() {
	vec2 p = gl_FragCoord.xy - box.xy;
	vec2 row = p.y > 0.0 ? radii.xy : radii.zw;
	float r = p.x < 0.0 ? row.x : row.y;
	vec2 q = abs(p) - box.zw + r;
	float coverage = 1.0;
	if (r > 0.0 && min(q.x, q.y) > 0.0) {
		// Normalize before taking fourth powers to fit mediump precision.
		vec2 v = q / r;
		v *= v;
		float distanceToEdge = r * (sqrt(sqrt(dot(v, v))) - 1.0);
		coverage = clamp(0.5 - distanceToEdge, 0.0, 1.0);
	}
	gl_FragColor = color * coverage;
}
