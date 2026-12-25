#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif

uniform vec4 color;
uniform vec4 box; // Center and half size in framebuffer pixels.
uniform vec4 radii;
uniform float border_width;
uniform float corner_smoothness;

float distanceToEdge(vec2 edge, float radius) {
	vec2 q = edge + radius;
	if (radius <= 0.0 || min(q.x, q.y) <= 0.0) {
		return max(edge.x, edge.y);
	}
	// Normalize before exponentiation to keep large corners in range.
	float scale = max(q.x, q.y);
	vec2 v = q / scale;
	if (corner_smoothness == 4.0) {
		v *= v;
		return scale * sqrt(sqrt(dot(v, v))) - radius;
	}
	v = pow(v, vec2(corner_smoothness));
	return scale * pow(v.x + v.y, 1.0 / corner_smoothness) - radius;
}

void main() {
	vec2 p = gl_FragCoord.xy - box.xy;
	vec2 row = p.y > 0.0 ? radii.xy : radii.zw;
	float r = p.x < 0.0 ? row.x : row.y;
	vec2 edge = abs(p) - box.zw;
	float outer = distanceToEdge(edge, r);
	float coverage = clamp(0.5 - outer, 0.0, 1.0);
	if (border_width < min(box.z, box.w)) {
		// Concentric arcs share the same center until the inner radius vanishes.
		float inner = (r > border_width ? outer : max(edge.x, edge.y)) + border_width;
		coverage -= clamp(0.5 - inner, 0.0, 1.0);
	}
	gl_FragColor = color * coverage;
}
