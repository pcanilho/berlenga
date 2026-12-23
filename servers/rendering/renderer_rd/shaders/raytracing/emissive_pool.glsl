#[compute]

#version 450

#VERSION_DEFINES

// Points on the emissive surfaces, drawn once a frame before the trace (docs/ideas/emissive-light-pool.md). A shaded
// point then reads one record of 32 bytes, where its own draw reads the entries' CDF, a triangle's indices, positions,
// normals and texture coordinates, a material and a texture, each from another place in memory. Capcom's RE Engine
// draws its emissive samples ahead of the trace for the same reason (GDC 2026).
//
// Every record is drawn as lights_emissive_sample() drew its own: an entry by its probability, a triangle uniformly, a
// point on it uniformly. So the density a bounce ray's hit is weighed against (rt_emissive_hit_weight()) stays exact.
// The entry's random number is stratified over the records: each entry holds its share of them to within one, so its
// light does not flicker with the pool.

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference2 : require
#extension GL_ARB_gpu_shader_int64 : require
#extension GL_EXT_nonuniform_qualifier : require

layout(push_constant, std430) uniform Params {
	vec4 origin; // rt_origin
	uint frame;
	uint pad0;
	uint pad1;
	uint pad2;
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

void main() {
	uint index = gl_GlobalInvocationID.x;
	if (index >= RT_EMISSIVE_POOL_RECORDS) {
		return;
	}
	uint record = rt_light_grid[10] + index * RT_EMISSIVE_POOL_UINTS;
	rt_light_grid[record + 3u] = 0u; // Nothing, unless the draw below ends in light.
	uint n = rt_emissive_count();
	if (n == 0u) {
		return;
	}
	uint rng_state = init_rng(uvec2(index & 255u, index >> 8u), params.frame, 15731u);

	// The entry: binary search of the CDF.
	float u = (float(index) + rand(rng_state)) / float(RT_EMISSIVE_POOL_RECORDS);
	uint lo = 0u;
	uint hi = n - 1u;
	while (lo < hi) {
		uint mid = (lo + hi) >> 1u;
		if (u < uintBitsToFloat(rt_light_grid[rt_emissive_entry_base(mid) + 14u])) {
			hi = mid;
		} else {
			lo = mid + 1u;
		}
	}
	uint base = rt_emissive_entry_base(lo);
	uint geometry_idx = rt_light_grid[base + 12u];
	GeometryData geom = geometries[geometry_idx];
	uint triangles = geom.primitive_count;
	if (triangles == 0u) {
		return;
	}
	uint prim = rt_emissive_level_triangle(geom, min(uint(rand(rng_state) * float(triangles)), triangles - 1u));
	// A level built from streamed pages: the triangle's corners and attributes come from its page.
	rt_resolve_streamed(geom, prim);
	vec3 p0, p1, p2;
	uint i0, i1, i2;
	rt_emissive_triangle(base, geom, prim, p0, p1, p2, i0, i1, i2);
	vec2 r = rand2(rng_state);
	float sr = sqrt(r.x);
	vec3 bary = vec3(1.0 - sr, sr * (1.0 - r.y), sr * r.y);
	vec3 p_light = p0 * bary.x + p1 * bary.y + p2 * bary.z;
	vec3 c = cross(p1 - p0, p2 - p0);
	float twice_area = length(c);
	if (!(twice_area > 0.0)) {
		return;
	}
	vec3 n_triangle = c / twice_area;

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
	MaterialData mat = rt_entry_material(geometry_idx);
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
	rt_light_grid[record + 3u] = floatBitsToUint(uintBitsToFloat(rt_light_grid[base + 15u]) / (float(triangles) * 0.5 * twice_area));
	rt_light_grid[record + 4u] = color.r | (color.g << 10u) | (color.b << 20u) | ((rt_light_grid[base + 13u] & 3u) << 30u);
	rt_light_grid[record + 5u] = floatBitsToUint(peak);
	rt_light_grid[record + 6u] = packSnorm2x16(vec3_to_oct(n_triangle) * 2.0 - 1.0);
	rt_light_grid[record + 7u] = packSnorm2x16(vec3_to_oct(n_light) * 2.0 - 1.0);
}
