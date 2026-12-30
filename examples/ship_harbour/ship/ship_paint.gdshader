shader_type spatial;
#include "res://materials/water_light.gdshaderinc"
// HullMesh's paint: planked sides with a painted wale and a dark bottom, and a pale scrubbed deck.

uniform vec3 side : source_color = vec3(0.45, 0.25, 0.12);
uniform vec3 wale : source_color = vec3(0.72, 0.14, 0.07);
uniform vec3 bottom : source_color = vec3(0.10, 0.13, 0.13);
uniform vec3 deck : source_color = vec3(0.70, 0.55, 0.36);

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
	float is_deck = step(0.5, COLOR.r);
	float strake = mix(COLOR.g * 14.0, UV.y / 0.16, is_deck);
	float w = fwidth(strake);
	float edge = abs(fract(strake) - 0.5) * 2.0;
	float seam = smoothstep(0.85 - w * 2.0, 0.98, edge) * clamp(1.0 - w * 1.5, 0.0, 1.0);
	float tone = hash(floor(strake) + 5.0);
	float grain = noise(vec2(UV.x * 2.0, strake * 5.0) + tone * 30.0);
	vec3 color = mix(bottom, side, smoothstep(0.42, 0.46, COLOR.g));
	color = mix(color, wale, smoothstep(0.70, 0.71, COLOR.g) * (1.0 - smoothstep(0.86, 0.87, COLOR.g)));
	color = mix(color, deck, is_deck);
	ALBEDO = color * (0.78 + 0.3 * tone) * (0.8 + 0.4 * grain) * (1.0 - 0.6 * seam);
	ROUGHNESS = mix(0.5, 0.8, is_deck);
	SPECULAR = 0.4;
	EMISSION = ALBEDO * water_light((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz, mat3(INV_VIEW_MATRIX) * NORMAL);
}
