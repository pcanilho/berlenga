#[compute]

#version 450

#VERSION_DEFINES

// The sky's importance map for its light sample (raytracing_sky_nee_inc.glsl; render_raytracing.cpp,
// _update_sky_importance): the radiance map's luminance over an equal-area octahedral grid (Clarberg 2008), each
// texel the mean of 2x2 directions in it, then the sums of each 2x2 block level by level up to one texel (Falcor's
// EnvMapSampler), plus a floor of 1% of the mean on every texel so that every direction keeps a density. One
// workgroup: the grid is small (128 x 128) and the levels need each other in order.

layout(local_size_x = 256, local_size_y = 1, local_size_z = 1) in;

#define PI 3.14159265359

#include "../oct_inc.glsl"

#ifdef USE_RADIANCE_OCTMAP_ARRAY
layout(set = 0, binding = 0) uniform texture2DArray radiance_octmap;
#else
layout(set = 0, binding = 0) uniform texture2D radiance_octmap;
#endif
layout(set = 0, binding = 1) uniform sampler radiance_sampler;

layout(set = 0, binding = 2, std430) restrict coherent buffer Importance {
	float data[];
}
importance;

layout(push_constant, std430) uniform Params {
	float border_size; // scene data radiance_border_size
	uint size; // N, a power of two
	uint levels; // log2(N) + 1
	uint flags; // SKY_BY_NEED, SKY_HAS_LAST
}
params;

// rendering/pathtracing/sky_light_sampling_by_need: whether the camera's hits need a direction drawn from this map beside
// their bounce ray. Of the two ways to find the sky's light, the second moments for a diffuse surface under an open sky
// (its bounce ray, drawn by the cosine: pi * integral L^2 cos; a draw from the map: integral L * integral L cos^2), summed
// over a few normals. The share of samples by what each strategy buys: Grittmann et al., "Efficiency-Aware Multiple
// Importance Sampling for Bidirectional Rendering Algorithms", 2022; Meyer et al., "MARS", 2024.
#define SKY_BY_NEED 1u
#define SKY_HAS_LAST 2u // importance.data[1] is the last frame's answer
// The map is left out from here, where dropping its draw takes the noise up by at most sqrt(1 + 1 / 1.5) = 1.29, and back
// below the second, so that a sky near the limit doesn't switch back and forth. A clear noon sky is 1.87, a low sun's 1.2.
#define SKY_EVEN 1.5
#define SKY_EVEN_KEEP 1.3
#define SKY_NORMALS 9u

shared vec2 moments[gl_WorkGroupSize.x];

#define HEADER 4u

uint level_offset(uint p_level) {
	uint n2 = params.size * params.size;
	return HEADER + ((n2 - (n2 >> (2u * p_level))) * 4u) / 3u;
}

// Equal-area octahedral map (Clarberg 2008; Falcor MathHelpers.slang), z up, square [-1, 1]^2. Must match
// rt_sky_ea_decode().
vec3 ea_decode(vec2 p) {
	float d = 1.0 - (abs(p.x) + abs(p.y));
	float r = 1.0 - abs(d);
	float phi = (r > 0.0) ? ((abs(p.y) - abs(p.x)) / r + 1.0) * (PI * 0.25) : 0.0;
	float f = r * sqrt(max(2.0 - r * r, 0.0));
	return vec3(f * sign(p.x) * cos(phi), f * sign(p.y) * sin(phi), sign(d) * (1.0 - r * r));
}

float sky_luminance(vec2 p) {
	vec3 l = ea_decode(p);
	vec3 s = normalize(vec3(l.x, l.z, l.y)); // the map's y is up
	vec2 uv = vec3_to_oct_with_border(s, vec2(params.border_size, 1.0 - params.border_size * 2.0));
#ifdef USE_RADIANCE_OCTMAP_ARRAY
	vec3 c = textureLod(sampler2DArray(radiance_octmap, radiance_sampler), vec3(uv, 0.0), 0.0).rgb;
#else
	vec3 c = textureLod(sampler2D(radiance_octmap, radiance_sampler), uv, 0.0).rgb;
#endif
	float y = dot(max(c, vec3(0.0)), vec3(0.2126, 0.7152, 0.0722));
	return (isnan(y) || isinf(y)) ? 0.0 : y;
}

void main() {
	const uint t = gl_LocalInvocationID.x;
	const uint n = params.size;
	const float inv_n = 1.0 / float(n);

	// The finest level: each texel's mean over 2x2 directions.
	for (uint i = t; i < n * n; i += 256u) {
		uvec2 xy = uvec2(i % n, i / n);
		float sum = 0.0;
		for (uint s = 0u; s < 4u; s++) {
			vec2 sub = vec2(float(s & 1u) * 0.5 + 0.25, float(s >> 1u) * 0.5 + 0.25);
			sum += sky_luminance((vec2(xy) + sub) * inv_n * 2.0 - 1.0);
		}
		importance.data[level_offset(0u) + i] = sum * 0.25;
	}
	memoryBarrierBuffer();
	barrier();

	// Each coarser level: the sum of the 2x2 texels under it.
	for (uint level = 1u; level < params.levels; level++) {
		uint res = n >> level;
		uint child = level_offset(level - 1u);
		uint here = level_offset(level);
		for (uint i = t; i < res * res; i += 256u) {
			uvec2 xy = uvec2(i % res, i / res);
			uint c0 = child + (xy.y * 2u) * (res * 2u) + xy.x * 2u;
			uint c1 = c0 + res * 2u;
			importance.data[here + i] = importance.data[c0] + importance.data[c0 + 1u] + importance.data[c1] + importance.data[c1 + 1u];
		}
		memoryBarrierBuffer();
		barrier();
	}

	// For each test normal the two second moments, over the sky above the horizon (the ground hides the rest).
	vec2 sum = vec2(0.0);
	if ((params.flags & SKY_BY_NEED) != 0u) {
		for (uint i = t; i < n * n; i += 256u) {
			vec3 l = ea_decode((vec2(uvec2(i % n, i / n)) + 0.5) * inv_n * 2.0 - 1.0);
			if (l.z <= 0.0) {
				continue;
			}
			float y = importance.data[level_offset(0u) + i];
			for (uint k = 0u; k < SKY_NORMALS; k++) {
				// Up, then four walls and four slopes between.
				float a = float(k & 3u) * (PI * 0.5);
				vec3 side = vec3(cos(a), sin(a), 0.0);
				vec3 normal = k == 8u ? vec3(0.0, 0.0, 1.0) : (k < 4u ? side : normalize(side + vec3(0.0, 0.0, 1.0)));
				float c = max(dot(normal, l), 0.0);
				sum += vec2(y * y * c, y * c * c);
			}
		}
	}
	moments[t] = sum;
	memoryBarrierShared();
	barrier();

	// The floor: 1% of the mean on every finest texel, so 4^level of it on each texel of a level. A black sky keeps a
	// uniform map.
	float total = importance.data[level_offset(params.levels - 1u)];
	float floor_texel = total > 0.0 ? 0.01 * total * inv_n * inv_n : 1.0;
	barrier();
	for (uint level = 0u; level < params.levels; level++) {
		uint res = n >> level;
		uint here = level_offset(level);
		float add = floor_texel * float(1u << (2u * level));
		for (uint i = t; i < res * res; i += 256u) {
			importance.data[here + i] += add;
		}
	}
	if (t == 0u) {
		importance.data[0] = 1.0;
		vec2 m = vec2(0.0);
		for (uint i = 0u; i < gl_WorkGroupSize.x; i++) {
			m += moments[i];
		}
		// Both integrals' solid angle a texel is 4 pi / n^2; total still lacks its own.
		float evenness = m.x > 0.0 ? (total * inv_n * inv_n * 4.0 * m.y) / m.x : 0.0;
		bool left_out = (params.flags & SKY_HAS_LAST) != 0u && importance.data[1] == 0.0;
		importance.data[1] = (params.flags & SKY_BY_NEED) != 0u && evenness >= (left_out ? SKY_EVEN_KEEP : SKY_EVEN) ? 0.0 : 1.0;
		importance.data[2] = evenness;
		importance.data[3] = total + floor_texel * float(n * n);
	}
}
