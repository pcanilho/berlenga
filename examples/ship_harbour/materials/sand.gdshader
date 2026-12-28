shader_type spatial;
// Beach sand: wind ripples across the slope and grain, dark and glossy where the waves run up.

uniform vec3 dry : source_color = vec3(0.86, 0.72, 0.48);
uniform vec3 wet : source_color = vec3(0.40, 0.32, 0.22);
uniform float wet_height = 0.45; // world height the waves run up to

varying vec3 at;

void vertex() {
	at = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
}

float hash(vec2 p) {
	vec3 q = fract(vec3(p.xyx) * 0.1031);
	q += dot(q, q.yzx + 33.33);
	return fract((q.x + q.y) * q.z);
}

float noise(vec2 p) {
	vec2 i = floor(p);
	vec2 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
}

void fragment() {
	vec2 p = at.xz;
	float broad = noise(p * 0.35);
	float phase = p.x * 9.0 + noise(p * vec2(0.5, 0.25)) * 14.0;
	float seen = clamp(1.5 - fwidth(phase) * 0.6, 0.0, 1.0);
	float ripple = sin(phase) * seen;
	float soaked = smoothstep(wet_height + 0.12, wet_height - 0.12, at.y + (broad - 0.5) * 0.3);
	vec3 color = dry * (0.82 + 0.24 * broad + 0.07 * ripple * (1.0 - soaked));
	ALBEDO = mix(color, wet, soaked);
	ROUGHNESS = mix(0.95, 0.35, soaked);
	SPECULAR = 0.35;
	vec3 lean = vec3(-cos(phase) * 0.28 * seen * (1.0 - soaked), 0.0, 0.0);
	NORMAL = normalize(NORMAL + (VIEW_MATRIX * vec4(lean, 0.0)).xyz);
}
