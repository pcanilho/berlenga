shader_type spatial;
#include "res://materials/water_light.gdshaderinc"
// Coursed ashlar on every face, in world or object space: no textures, so it holds at any distance.
// Joints are box-filtered over the pixel's footprint (Quilez, "filterable procedurals"), so far walls don't shimmer.

uniform vec3 stone : source_color = vec3(0.60, 0.53, 0.43);
uniform vec3 joint : source_color = vec3(0.30, 0.27, 0.23);
uniform vec3 weed : source_color = vec3(0.13, 0.19, 0.10);
uniform vec2 block = vec2(1.6, 0.7);
uniform float gap = 0.035;
uniform float tide = -100.0; // world height below which weed grows
uniform bool object_space = false;

varying vec3 at;
varying vec3 face;
varying float height;

void vertex() {
	vec3 world = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
	at = object_space ? VERTEX : world;
	face = object_space ? NORMAL : normalize(mat3(MODEL_MATRIX) * NORMAL);
	height = world.y;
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

// The share of [x - w/2, x + w/2] covered by lines of width g, one per unit.
float lines(float x, float w, float g) {
	w = max(w, 1e-4);
	vec2 e = x + vec2(-0.5, 0.5) * w + 0.5 * g;
	vec2 s = floor(e) * g + min(fract(e), vec2(g));
	return clamp((s.y - s.x) / w, 0.0, 1.0);
}

void fragment() {
	vec3 n = abs(face);
	vec2 p = n.y > max(n.x, n.z) ? at.xz : (n.x > n.z ? at.zy : at.xy);
	vec2 b = n.y > max(n.x, n.z) ? block.xx * vec2(1.0, 0.8) : block;
	vec2 c = p / b;
	float row = floor(c.y);
	c.x += 0.5 * mod(row, 2.0) + 0.23 * hash(vec2(row, 3.0));
	vec2 w = fwidth(p / b);
	float seam = max(lines(c.x, w.x, gap / b.x), lines(c.y, w.y, gap / b.y));
	float keep = clamp(1.5 - 2.0 * max(w.x, w.y), 0.0, 1.0);
	float tone = mix(0.5, hash(floor(c) + 7.0), keep);
	float grain = noise(p * 1.7) * 0.6 + noise(p * 6.0) * 0.4 * keep;
	vec3 color = stone * (0.72 + 0.36 * tone) * (0.78 + 0.44 * grain);
	color = mix(color, joint, seam * 0.8);
	float green = smoothstep(tide + 0.5, tide - 0.1, height + (grain - 0.5) * 0.7);
	ALBEDO = mix(color, weed * (0.6 + 0.8 * grain), green * 0.85);
	ROUGHNESS = mix(0.9, 0.45, green);
	SPECULAR = 0.35;
	EMISSION = ALBEDO * water_light((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz, mat3(INV_VIEW_MATRIX) * NORMAL);
}
