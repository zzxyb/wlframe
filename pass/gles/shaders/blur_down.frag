#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif

varying vec2 uv;
uniform sampler2D tex;
uniform vec3 map_x;
uniform vec3 map_y;
uniform vec2 halfpixel;
uniform float offset;

void main() {
	vec3 p = vec3(uv, 1.0);
	vec2 coord = vec2(dot(p, map_x), dot(p, map_y));
	vec4 sum = texture2D(tex, coord) * 4.0;
	sum += texture2D(tex, coord - halfpixel * offset);
	sum += texture2D(tex, coord + halfpixel * offset);
	sum += texture2D(tex, coord + vec2(halfpixel.x, -halfpixel.y) * offset);
	sum += texture2D(tex, coord - vec2(halfpixel.x, -halfpixel.y) * offset);
	gl_FragColor = sum * 0.125;
}
