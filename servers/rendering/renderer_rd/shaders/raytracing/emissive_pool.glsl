#[compute]

#version 450

#VERSION_DEFINES

// Points on the emissive surfaces, drawn once a frame before the trace (docs/ideas/emissive-light-pool.md). A shaded
// point then reads one record of 32 bytes, where its own draw reads the entries' CDF, a triangle's indices, positions,
// normals and texture coordinates, a material and a texture, each from another place in memory. Capcom's RE Engine
// draws its emissive samples ahead of the trace for the same reason (GDC 2026).
//
// First every triangle of theirs is weighed. RTXDI (PrepareLights) and RTXPT also turn each emissive triangle into a light
// of its own, weighed by its flux; dividing by its squared distance from the camera is ours, for want of their resampling:
//   MODE_WEIGH  the weights of the triangles, or of bins of consecutive ones when there are many, summed within each group,
//   MODE_SUM    the groups' weights summed the same way, twice, down to the one weight of them all,
//   MODE_DRAW   a triangle by its weight, found through the three levels of sums, and a point on it uniformly.
// A bounce ray's hit is weighed against the same density (rt_emissive_hit_weight()), so it stays exact.
// The random number is stratified over the records: each triangle holds its share of them to within one, so its
// light does not flicker with the pool.

#ifdef MODE_DRAW
layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;
#else
layout(local_size_x = 256, local_size_y = 1, local_size_z = 1) in; // RT_EMISSIVE_GROUP
#endif

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference2 : require
#extension GL_ARB_gpu_shader_int64 : require
#extension GL_EXT_nonuniform_qualifier : require

layout(push_constant, std430) uniform Params {
	vec4 origin; // rt_origin
	uint frame;
	uint level; // MODE_SUM: the level of sums it writes.
	uint pad0;
	uint pad1;
}
params;
#define rt_origin params.origin

#include "raytracing_inc.glsl"

#include "raytracing_hit_inc.glsl"

layout(set = 0, binding = 0, std430) readonly buffer GeometryBuffer {
	GeometryData geometries[];
};

layout(set = 0, binding = 1, std430) readonly buffer MaterialBuffer {
	MaterialData materials[];
};

layout(set = 0, binding = 2, std430) restrict buffer LightGridBuffer {
	uint rt_light_grid[]; // raytracing_lights_inc.glsl
};

layout(set = 0, binding = 3) uniform sampler SAMPLER_NEAREST_REPEAT;
layout(set = 0, binding = 4) uniform sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT;
layout(set = 0, binding = 5) uniform sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT;

layout(set = 1, binding = 0) uniform texture2D bindless_textures[];

#include "raytracing_entry_material_inc.glsl"

// The drawn entry's transforms, for materials mapped in object space.
mat4x3 pool_object_to_world = mat4x3(1.0);
mat4x3 pool_world_to_object = mat4x3(1.0);
#undef RT_OBJECT_TO_WORLD
#undef RT_WORLD_TO_OBJECT
#define RT_OBJECT_TO_WORLD pool_object_to_world
#define RT_WORLD_TO_OBJECT pool_world_to_object
#define RT_MATERIAL_WITHOUT_RAY
#include "raytracing_material_eval_inc.glsl"

#include "raytracing_emissive_inc.glsl"

#ifdef MODE_DRAW

void main() {
	uint index = gl_GlobalInvocationID.x;
	if (index >= RT_EMISSIVE_POOL_RECORDS) {
		return;
	}
	uint record = rt_light_grid[10] + index * RT_EMISSIVE_POOL_UINTS;
	rt_light_grid[record + 3u] = 0u; // Nothing, unless the draw below ends in light.
	uint rng_state = init_rng(uvec2(index & 255u, index >> 8u), params.frame, 15731u);

	RTEmissivePick pick;
	if (!rt_emissive_pick((float(index) + rand(rng_state)) / float(RT_EMISSIVE_POOL_RECORDS), pick)) {
		return;
	}
	uint base = pick.base;
	GeometryData geom = pick.geom;
	uint i0 = pick.i0;
	uint i1 = pick.i1;
	uint i2 = pick.i2;
	vec3 n_triangle = pick.normal;
	vec2 r = rand2(rng_state);
	float sr = sqrt(r.x);
	vec3 bary = vec3(1.0 - sr, sr * (1.0 - r.y), sr * r.y);
	vec3 p_light = pick.p0 * bary.x + pick.p1 * bary.y + pick.p2 * bary.z;

	pool_object_to_world = transpose(mat3x4(
			uintBitsToFloat(uvec4(rt_light_grid[base], rt_light_grid[base + 1u], rt_light_grid[base + 2u], rt_light_grid[base + 3u])),
			uintBitsToFloat(uvec4(rt_light_grid[base + 4u], rt_light_grid[base + 5u], rt_light_grid[base + 6u], rt_light_grid[base + 7u])),
			uintBitsToFloat(uvec4(rt_light_grid[base + 8u], rt_light_grid[base + 9u], rt_light_grid[base + 10u], rt_light_grid[base + 11u]))));
	// The surface's normal there, as a hit would shade it (mat3(gl_ObjectToWorldEXT), columns normalized).
	vec3 n_light = n_triangle;
	if (geom.normal_byte_offset != OFFSET_NONE) {
		vec3 n_world = mat3(pool_object_to_world) * fetch_tbn(geom, i0, i1, i2, bary).normal;
		if (dot(n_world, n_world) > 0.0) {
			n_light = normalize(n_world);
		}
	}

	// The emitted radiance at the point, as a bounce ray hitting it would read it.
	MaterialData mat = rt_entry_material(pick.geometry_idx);
	if ((mat.flags & (RT_MAT_FLAG_TRIPLANAR | RT_MAT_FLAG_UV2_TRIPLANAR)) != 0u) {
		mat3 to_object = inverse(mat3(pool_object_to_world));
		pool_world_to_object = mat4x3(to_object[0], to_object[1], to_object[2], -(to_object * pool_object_to_world[3]));
	}
	vec2 uv = fetch_uv(geom, i0, i1, i2, bary);
	vec2 uv2 = vec2(0.0);
	if ((mat.flags & RT_MAT_FLAG_EMISSION_UV2) != 0u) {
		uv2 = fetch_uv_at(geom, geom.uv2_byte_offset, geom.uv2_scale_packed, i0, i1, i2, bary);
	}
	MaterialUV muv = material_uv_channel_from_world(material_uv1_channel(mat), uv, p_light, n_light);
	vec3 Le = max(material_emission(mat, muv, uv2, p_light, n_light) * rt_material_emission_indirect(mat), vec3(0.0));
	float peak = max(Le.r, max(Le.g, Le.b));
	if (!(peak > 0.0) || isinf(peak)) {
		return;
	}
	uvec3 color = uvec3(round(Le / peak * 1023.0));
	rt_light_grid[record + 0u] = floatBitsToUint(p_light.x);
	rt_light_grid[record + 1u] = floatBitsToUint(p_light.y);
	rt_light_grid[record + 2u] = floatBitsToUint(p_light.z);
	rt_light_grid[record + 3u] = floatBitsToUint(pick.pdf_area);
	rt_light_grid[record + 4u] = color.r | (color.g << 10u) | (color.b << 20u) | ((rt_light_grid[base + 13u] & 3u) << 30u);
	rt_light_grid[record + 5u] = floatBitsToUint(peak);
	rt_light_grid[record + 6u] = packSnorm2x16(vec3_to_oct(n_triangle) * 2.0 - 1.0);
	rt_light_grid[record + 7u] = packSnorm2x16(vec3_to_oct(n_light) * 2.0 - 1.0);
}

#else

shared float sums[RT_EMISSIVE_GROUP];

#ifdef MODE_WEIGH
// The weight of a bin's triangles; 0 past the last one.
float weigh(uint p_bin) {
	if (p_bin >= rt_light_grid[rt_light_grid[9] + 4u]) {
		return 0.0;
	}
	RTEmissivePick pick;
	pick.base = rt_emissive_entry_base(rt_emissive_bin_entry(p_bin));
	pick.geometry_idx = rt_light_grid[pick.base + 12u];
	GeometryData geom = geometries[pick.geometry_idx];
	uvec2 range = rt_emissive_bin_triangles(p_bin, pick.base, geom.primitive_count);
	float sum = 0.0;
	for (uint n = range.x; n < range.y; n++) {
		pick.geom = geom;
		float weight;
		if (rt_emissive_read(n, pick, weight)) {
			sum += weight;
		}
	}
	return isinf(sum) || isnan(sum) ? 0.0 : sum;
}
#else
// The whole weight of a group of the level below.
float weigh(uint p_group) {
	uint below = rt_emissive_level(params.level - 1u);
	uint last = below + p_group * RT_EMISSIVE_GROUP + RT_EMISSIVE_GROUP - 1u;
	return last < rt_emissive_level(params.level) ? uintBitsToFloat(rt_light_grid[last]) : 0.0;
}
#endif

void main() {
	uint place = gl_LocalInvocationID.x;
	sums[place] = weigh(gl_GlobalInvocationID.x);
	barrier();
	// Each round adds the last sum of the block before to every place of a block (Sklansky 1960).
	for (uint half_block = 1u; half_block < RT_EMISSIVE_GROUP; half_block <<= 1u) {
		if ((place & half_block) != 0u) {
			sums[place] += sums[(place & ~(half_block - 1u)) - 1u];
		}
		barrier();
	}
#ifdef MODE_WEIGH
	uint first = rt_emissive_level(0u);
#else
	uint first = rt_emissive_level(params.level);
	if (params.level == 2u && place == RT_EMISSIVE_GROUP - 1u) {
		rt_light_grid[rt_light_grid[9] + 2u] = floatBitsToUint(sums[place]);
	}
#endif
	rt_light_grid[first + gl_GlobalInvocationID.x] = floatBitsToUint(sums[place]);
}

#endif // MODE_DRAW
