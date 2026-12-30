shader_type spatial;
#include "res://materials/water_light.gdshaderinc"
// Boards running along the object's longest way (its local axis "along"), each with its own tone and grain.

uniform vec3 wood : source_color = vec3(0.42, 0.26, 0.14);
uniform vec3 paint : source_color = vec3(0.42, 0.26, 0.14);
uniform float painted : hint_range(0.0, 1.0) = 0.0;
uniform float board = 0.22;
uniform int along : hint_enum("X", "Y", "Z") = 0;

varying vec3 at;
varying vec3 face;

void vertex() {
	at = VERTEX;
	face = NORMAL;
}

float hash(float p) {
	p = fract(p * 0.1031);
	p *= p + 33.33;
	return fract(p * (p + p));
}

float noise(vec2 p) {
	vec2 i = floor(p);
	vec2 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	float n = i.x + i.y * 57.0;
	return mix(mix(hash(n), hash(n + 1.0), f.x), mix(hash(n + 57.0), hash(n + 58.0), f.x), f.y);
}

void fragment() {
	vec3 q = along == 0 ? at : (along == 1 ? at.yzx : at.zxy);
	vec3 n = abs(along == 0 ? face : (along == 1 ? face.yzx : face.zxy));
	vec2 p = vec2(q.x, n.y > n.z ? q.z : q.y);
	float c = p.y / board;
	float w = fwidth(c);
	float edge = abs(fract(c) - 0.5) * 2.0;
	float seam = smoothstep(1.0 - 0.10 - w * 2.0, 1.0 - 0.02, edge) * clamp(1.0 - w * 1.5, 0.0, 1.0);
	float tone = mix(0.5, hash(floor(c) + 11.0), clamp(1.5 - w * 2.0, 0.0, 1.0));
	float grain = noise(vec2(p.x * 1.4, p.y * 26.0) + tone * 40.0);
	vec3 color = mix(wood, paint, painted) * (0.7 + 0.45 * tone) * (0.75 + 0.5 * mix(0.5, grain, clamp(1.0 - w * 4.0, 0.0, 1.0)));
	ALBEDO = color * (1.0 - 0.7 * seam);
	ROUGHNESS = 0.75;
	SPECULAR = 0.3;
	EMISSION = ALBEDO * water_light((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz, mat3(INV_VIEW_MATRIX) * NORMAL);
}
