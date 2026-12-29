/* clang-format off */
#[compute]
#version 450

// The waves of a small repeating patch of water, and where each point of it throws the sunlight it mirrors
// (WaterLightMap). The waves fit the patch and are drawn on the processor from the sea's own spectrum, all with the same
// slope.

layout(local_size_x = 8, local_size_y = 8) in;

// xy: the ray's run over its rise (m across a metre up) past still water's; z: the water's height (m); w: the light it
// carries, as a share of what level ground gets from the sun.
layout(set = 0, binding = 0, rgba16f) uniform restrict writeonly image2D thrown;

layout(set = 0, binding = 1, std140) uniform Waves {
	uvec4 waves[24]; // two a vector: x whole waves across the patch (two halves), y phase now (float)
};

layout(push_constant, std430) uniform Pc {
	vec4 sun; // xyz the way the sun's light travels, in the patch's frame; w the patch's side (m)
	float slope; // of each wave
	float cell; // of the patch a texel
	vec2 pad;
};

void main() {
	vec2 x = vec2(gl_GlobalInvocationID.xy) * cell;
	float height = 0.0;
	vec2 rise = vec2(0.0);
	// Two waves a turn, for one load. Each column starts at another pair, which adds up to the same and keeps a phone's
	// compiler from working all the waves out ahead: that filled its registers and spilled 0.5 KB a texel (Mali-G68).
	for (int i = 0; i < 24; i++) {
		uvec4 pair = waves[(i + int(gl_LocalInvocationID.x)) % 24];
		vec4 k = vec4(unpackHalf2x16(pair.x), unpackHalf2x16(pair.z));
		vec2 per_k = inversesqrt(vec2(dot(k.xy, k.xy), dot(k.zw, k.zw)));
		vec2 p = 6.28318531 * vec2(dot(k.xy, x), dot(k.zw, x)) + uintBitsToFloat(pair.yw);
		height += dot(cos(p), per_k);
		vec2 s = sin(p) * per_k;
		rise -= k.xy * s.x + k.zw * s.y;
	}
	height *= slope * sun.w / 6.28318531;
	rise *= slope;

	vec3 n = normalize(vec3(-rise.x, 1.0, -rise.y));
	float c = max(-dot(sun.xyz, n), 0.0);
	vec3 r = sun.xyz + 2.0 * c * n;
	// Schlick's Fresnel (water's 1.333), times the sun this facet catches over what level water would.
	float m = 1.0 - c;
	float m2 = m * m;
	float light = r.y > 0.05 ? (0.02 + 0.98 * m2 * m2 * m) * c / (n.y * -sun.y) : 0.0;
	imageStore(thrown, ivec2(gl_GlobalInvocationID.xy), vec4(r.xz / max(r.y, 0.05) + sun.xz / sun.y, height, light));
}
