#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif
varying vec2 uv;
uniform sampler2D tex;
uniform vec4 src;

void main() {
	gl_FragColor = texture2D(tex, src.xy + uv * src.zw);
}
