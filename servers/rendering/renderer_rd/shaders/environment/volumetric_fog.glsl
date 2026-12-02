#[compute]

#version 450

#VERSION_DEFINES

#ifdef USE_VULKAN_MEMORY_MODEL
#pragma use_vulkan_memory_model
#endif

#ifdef MODE_PIXEL
layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;
#else
layout(local_size_x = 4, local_size_y = 4, local_size_z = 4) in;
#endif

// Fixed point for the density sums (an atomic int per froxel). 1/1024 per metre cut off any fog thinner
// than about 4 km visibility (aerosol haze, 1e-4 to 1e-3 /m, rounded to nothing); 1/65536 resolves down to
// 1.5e-5 /m and still sums to 32768 /m. Writes are also dithered (stochastic rounding, varied per frame
// so the temporal reprojection averages it out), so the sum is unbiased below one step as well.
#define DENSITY_SCALE 65536.0

#include "../cluster_data_inc.glsl"
#include "../light_data_inc.glsl"

#define M_PI 3.14159265359

// Uniform [0, 1) per froxel, per frame and per stream (PCG hash, Jarzynski and Olano 2020).
uint fog_pcg(uint v) {
	uint state = v * 747796405u + 2891336453u;
	uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
	return (word >> 22u) ^ word;
}

float fog_dither(ivec3 p_pos, uint p_frame, uint p_stream) {
	uint h = fog_pcg(uint(p_pos.x) + fog_pcg(uint(p_pos.y) + fog_pcg(uint(p_pos.z) + fog_pcg(p_frame * 4u + p_stream))));
	return float(h >> 8u) * (1.0 / 16777216.0);
}

#include "../samplers_inc.glsl"

layout(set = 0, binding = 2, std430) restrict readonly buffer GlobalShaderUniformData {
	vec4 data[];
}
global_shader_uniforms;

layout(push_constant, std430) uniform Params {
	vec3 position;
	float pixel_distance; // Marched per pixel this close to the camera (FogVolume.pixel_distance); 0: froxels only.

	vec3 size;
	float pad2;

	ivec3 corner;
	uint shape;

	mat4 transform;
}
params;

#ifdef MODE_PIXEL
#elif defined(NO_IMAGE_ATOMICS)
layout(set = 1, binding = 1) volatile buffer emissive_only_map_buffer {
	uint emissive_only_map[];
};
#else
layout(r32ui, set = 1, binding = 1) uniform volatile uimage3D emissive_only_map;
#endif

layout(set = 1, binding = 2, std140) uniform SceneParams {
	vec2 fog_frustum_size_begin;
	vec2 fog_frustum_size_end;

	float fog_frustum_end;
	float z_near; //
	float z_far; //
	float time;

	ivec3 fog_volume_size;
	uint directional_light_count; //

	bool use_temporal_reprojection;
	uint temporal_frame;
	float detail_spread;
	float temporal_blend;

	mat4 to_prev_view;
	mat4 transform;

	mat4 inv_projection; // depth buffer NDC to view
	vec2 screen_size;
	uint frame;
	uint pad;
}
scene_params;

#ifdef MODE_PIXEL
layout(set = 1, binding = 5) uniform texture2D depth_buffer;
layout(rgba16f, set = 1, binding = 6) uniform restrict image2D color_buffer;
layout(set = 1, binding = 7) uniform texture3D light_cache; // light per unit scattering, per froxel
#elif defined(NO_IMAGE_ATOMICS)
layout(set = 1, binding = 3) volatile buffer density_only_map_buffer {
	uint density_only_map[];
};
layout(set = 1, binding = 4) volatile buffer light_only_map_buffer {
	uint light_only_map[];
};
#else
layout(r32ui, set = 1, binding = 3) uniform volatile uimage3D density_only_map;
layout(r32ui, set = 1, binding = 4) uniform volatile uimage3D light_only_map;
#endif

#ifdef MATERIAL_UNIFORMS_USED
/* clang-format off */
layout(set = 2, binding = 0, std140) uniform MaterialUniforms {
#MATERIAL_UNIFORMS
} material;
/* clang-format on */
#endif

#GLOBALS

float get_depth_at_pos(float cell_depth_size, int z) {
	float d = float(z) * cell_depth_size + cell_depth_size * 0.5; //center of voxels
	d = pow(d, scene_params.detail_spread);
	return scene_params.fog_frustum_end * d;
}

#define TEMPORAL_FRAMES 16

const vec3 halton_map[TEMPORAL_FRAMES] = vec3[](
		vec3(0.5, 0.33333333, 0.2),
		vec3(0.25, 0.66666667, 0.4),
		vec3(0.75, 0.11111111, 0.6),
		vec3(0.125, 0.44444444, 0.8),
		vec3(0.625, 0.77777778, 0.04),
		vec3(0.375, 0.22222222, 0.24),
		vec3(0.875, 0.55555556, 0.44),
		vec3(0.0625, 0.88888889, 0.64),
		vec3(0.5625, 0.03703704, 0.84),
		vec3(0.3125, 0.37037037, 0.08),
		vec3(0.8125, 0.7037037, 0.28),
		vec3(0.1875, 0.14814815, 0.48),
		vec3(0.6875, 0.48148148, 0.68),
		vec3(0.4375, 0.81481481, 0.88),
		vec3(0.9375, 0.25925926, 0.12),
		vec3(0.03125, 0.59259259, 0.32));

float fog_shape_sdf(vec3 local_pos, vec3 half_size) {
	float sdf = -1.0;
	if (params.shape == 0) {
		// Ellipsoid
		// https://www.shadertoy.com/view/tdS3DG
		float k0 = length(local_pos.xyz / half_size);
		float k1 = length(local_pos.xyz / (half_size * half_size));
		sdf = k0 * (k0 - 1.0) / k1;
	} else if (params.shape == 1) {
		// Cone
		// https://iquilezles.org/www/articles/distfunctions/distfunctions.htm

		// Compute the cone angle automatically to fit within the volume's size.
		float inv_height = 1.0 / max(0.001, half_size.y);
		float radius = 1.0 / max(0.001, (min(half_size.x, half_size.z) * 0.5));
		float hypotenuse = sqrt(radius * radius + inv_height * inv_height);
		float rsin = radius / hypotenuse;
		float rcos = inv_height / hypotenuse;
		vec2 c = vec2(rsin, rcos);

		float q = length(local_pos.xz);
		sdf = max(dot(c, vec2(q, local_pos.y - half_size.y)), -half_size.y - local_pos.y);
	} else if (params.shape == 2) {
		// Cylinder
		// https://iquilezles.org/www/articles/distfunctions/distfunctions.htm
		vec2 d = abs(vec2(length(local_pos.xz), local_pos.y)) - vec2(min(half_size.x, half_size.z), half_size.y);
		sdf = min(max(d.x, d.y), 0.0) + length(max(d, 0.0));
	} else if (params.shape == 3) {
		// Box
		// https://iquilezles.org/www/articles/distfunctions/distfunctions.htm
		vec3 q = abs(local_pos.xyz) - half_size;
		sdf = length(max(q, 0.0)) + min(max(q.x, max(q.y, q.z)), 0.0);
	}
	return sdf;
}

// The material's fog(), with the built-ins it reads.
void fog_eval(vec4 world, vec3 uvw, float sdf, inout float density, inout vec3 albedo, inout vec3 emission) {
#CODE : FOG
}

// The share the froxels draw: none within 80% of the per-pixel distance, all past it (the march takes the rest).
float fog_froxel_share(float p_distance) {
	return params.pixel_distance > 0.0 ? smoothstep(0.8 * params.pixel_distance, params.pixel_distance, p_distance) : 1.0;
}

#ifdef MODE_PIXEL

// Interleaved gradient noise (Jimenez 2014), offset by frame.
float fog_ign(vec2 p, uint f) {
	p += 5.588238 * float(f & 63u);
	return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

vec3 fog_view_at(vec2 ndc, float depth) {
	vec4 v = scene_params.inv_projection * vec4(ndc, depth, 1.0);
	return v.xyz / v.w;
}

// The light cache texel coordinate of a view position (the froxels' mapping, inverted).
vec3 fog_froxel_uvw(vec3 view) {
	float zl = clamp(-view.z / scene_params.fog_frustum_end, 0.0, 1.0);
	vec2 size = mix(scene_params.fog_frustum_size_begin, scene_params.fog_frustum_size_end, vec2(zl));
	vec2 xy = vec2(view.x, -view.y) / max(size, vec2(1e-6)) * 0.5 + 0.5;
	return vec3(xy, pow(zl, 1.0 / scene_params.detail_spread));
}

void main() {
	ivec2 px = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(px, ivec2(scene_params.screen_size)))) {
		return;
	}
	vec2 ndc = (vec2(px) + 0.5) / scene_params.screen_size * 2.0 - 1.0;
	float depth = texelFetch(sampler2D(depth_buffer, SAMPLER_NEAREST_CLAMP), px, 0).r;
	// Reverse Z: 1 is the near plane.
	vec3 o = fog_view_at(ndc, 1.0);
	vec3 e = fog_view_at(ndc, depth);
	float t_end = length(e - o);
	vec3 d = (e - o) / max(t_end, 1e-6);
	t_end = min(t_end, params.pixel_distance);

	// Clip the ray to the volume's box (its local space; every shape fits in it).
	mat4 to_local = params.transform * scene_params.transform;
	vec3 lo = (to_local * vec4(o, 1.0)).xyz;
	vec3 ld = mat3(to_local) * d;
	vec3 half_size = params.size * 0.5;
	float t0 = 0.0;
	float t1 = t_end;
	if (params.shape <= 3) {
		vec3 inv = 1.0 / mix(ld, vec3(1e-9), equal(ld, vec3(0.0)));
		vec3 ta = (-half_size - lo) * inv;
		vec3 tb = (half_size - lo) * inv;
		vec3 tmin = min(ta, tb);
		vec3 tmax = max(ta, tb);
		t0 = max(t0, max(tmin.x, max(tmin.y, tmin.z)));
		t1 = min(t1, min(tmax.x, min(tmax.y, tmax.z)));
	}
	if (t1 <= t0) {
		return;
	}

	// Cosine-spaced steps, dense at both ends of the segment (the fog at the camera, and the layer lying on the surface
	// the ray ends at, e.g. ground mist) and coarse in the middle: about 0.5 m a step over short segments, 8 to 48 of
	// them; jittered per pixel and frame (TAA averages it).
	float len = t1 - t0;
	int steps = clamp(int(ceil(len / 0.5)), 8, 48);
	float jitter = fog_ign(vec2(px), scene_params.frame);

	vec3 scatter = vec3(0.0);
	float transmittance = 1.0;
	float ta = t0;
	for (int i = 0; i < steps; i++) {
		float tb = t0 + len * (0.5 - 0.5 * cos(3.14159265 * float(i + 1) / float(steps)));
		float dt = tb - ta;
		float t = ta + jitter * dt;
		ta = tb;
		vec3 view = o + d * t;
		float share = 1.0 - fog_froxel_share(length(view));
		if (share <= 0.0) {
			break;
		}
		vec4 world = scene_params.transform * vec4(view, 1.0);
		vec3 local_pos = (params.transform * world).xyz;
		float sdf = fog_shape_sdf(local_pos, half_size);
		float cull_mask = 1.0;
		vec3 uvw = vec3(0.0);
		if (params.shape <= 3) {
#ifndef SDF_USED
			cull_mask = 1.0 - smoothstep(-0.1, 0.0, sdf);
#endif
			uvw = clamp((local_pos + half_size) / params.size, 0.0, 1.0);
		}
		if (cull_mask <= 0.0) {
			continue;
		}
		float density = 0.0;
		vec3 albedo = vec3(0.0);
		vec3 emission = vec3(0.0);
		fog_eval(world, uvw, sdf, density, albedo, emission);
		float sigma = max(density, 0.0) * cull_mask * share;
		if (sigma < 1e-6) {
			continue;
		}
		// As the froxels: scattering = albedo x density and emission x density, both with density clamped to 1.
		vec3 light = textureLod(sampler3D(light_cache, SAMPLER_LINEAR_CLAMP), fog_froxel_uvw(view), 0.0).rgb;
		vec3 source = (light * albedo + clamp(emission, vec3(0.0), vec3(4.0))) * min(sigma, 1.0);
		float step_t = exp(-sigma * dt);
		scatter += transmittance * source * (1.0 - step_t) / sigma;
		transmittance *= step_t;
		if (transmittance < 0.002) {
			break;
		}
	}
	if (transmittance >= 0.9999) {
		return;
	}
	vec4 c = imageLoad(color_buffer, px);
	c.rgb = scatter + c.rgb * transmittance;
	imageStore(color_buffer, px, c);
}

#else

void main() {
	vec3 fog_cell_size = 1.0 / vec3(scene_params.fog_volume_size);

	ivec3 pos = ivec3(gl_GlobalInvocationID.xyz) + params.corner;
	if (any(greaterThanEqual(pos, scene_params.fog_volume_size))) {
		return; //do not compute
	}
#ifdef NO_IMAGE_ATOMICS
	uint lpos = pos.z * scene_params.fog_volume_size.x * scene_params.fog_volume_size.y + pos.y * scene_params.fog_volume_size.x + pos.x;
#endif

	vec3 posf = vec3(pos);

	vec3 fog_unit_pos = posf * fog_cell_size + fog_cell_size * 0.5; //center of voxels
	fog_unit_pos.z = pow(fog_unit_pos.z, scene_params.detail_spread);

	vec3 view_pos;
	view_pos.xy = (fog_unit_pos.xy * 2.0 - 1.0) * mix(scene_params.fog_frustum_size_begin, scene_params.fog_frustum_size_end, vec2(fog_unit_pos.z));
	view_pos.z = -scene_params.fog_frustum_end * fog_unit_pos.z;
	view_pos.y = -view_pos.y;

	if (scene_params.use_temporal_reprojection) {
		vec3 prev_view = (scene_params.to_prev_view * vec4(view_pos, 1.0)).xyz;
		//undo transform into prev view
		prev_view.y = -prev_view.y;
		//z back to unit size
		prev_view.z /= -scene_params.fog_frustum_end;
		//xy back to unit size
		prev_view.xy /= mix(scene_params.fog_frustum_size_begin, scene_params.fog_frustum_size_end, vec2(prev_view.z));
		prev_view.xy = prev_view.xy * 0.5 + 0.5;
		//z back to unspread value
		prev_view.z = pow(prev_view.z, 1.0 / scene_params.detail_spread);

		if (all(greaterThan(prev_view, vec3(0.0))) && all(lessThan(prev_view, vec3(1.0)))) {
			//reprojectinon fits
			// Since we can reproject, now we must jitter the current view pos.
			// This is done here because cells that can't reproject should not jitter.

			fog_unit_pos = posf * fog_cell_size + fog_cell_size * halton_map[scene_params.temporal_frame]; //center of voxels, offset by halton table
			fog_unit_pos.z = pow(fog_unit_pos.z, scene_params.detail_spread);

			view_pos.xy = (fog_unit_pos.xy * 2.0 - 1.0) * mix(scene_params.fog_frustum_size_begin, scene_params.fog_frustum_size_end, vec2(fog_unit_pos.z));
			view_pos.z = -scene_params.fog_frustum_end * fog_unit_pos.z;
			view_pos.y = -view_pos.y;
		}
	}

	float density = 0.0;
	vec3 emission = vec3(0.0);
	vec3 albedo = vec3(0.0);

	float cell_depth_size = abs(view_pos.z - get_depth_at_pos(fog_cell_size.z, pos.z + 1));

	vec4 world = scene_params.transform * vec4(view_pos, 1.0);
	world.xyz /= world.w;

	vec3 uvw = fog_unit_pos;

	vec4 local_pos = params.transform * world;
	local_pos.xyz /= local_pos.w;

	vec3 half_size = params.size / 2.0;
	float sdf = fog_shape_sdf(local_pos.xyz, half_size);

	float cull_mask = 1.0; //used to cull cells that do not contribute
	if (params.shape <= 3) {
#ifndef SDF_USED
		cull_mask = 1.0 - smoothstep(-0.1, 0.0, sdf);
#endif
		uvw = clamp((local_pos.xyz + half_size) / params.size, 0.0, 1.0);
	}

	if (cull_mask > 0.0) {
		fog_eval(world, uvw, sdf, density, albedo, emission);

#ifdef DENSITY_USED
		density *= cull_mask * fog_froxel_share(length(view_pos));
		if (abs(density) > 1e-7) {
			int final_density = int(floor(clamp(density, -16384.0, 16384.0) * DENSITY_SCALE + fog_dither(pos, scene_params.temporal_frame, 0u)));
#ifdef NO_IMAGE_ATOMICS
			atomicAdd(density_only_map[lpos], uint(final_density));
#else
			imageAtomicAdd(density_only_map, pos, uint(final_density));
#endif

#ifdef EMISSION_USED
			{
				emission *= clamp(density, 0.0, 1.0);
				emission = clamp(emission, vec3(0.0), vec3(4.0));
				// Scale to fit into R11G11B10 with a range of 0-4
				uvec3 emission_u = uvec3(emission.r * 511.0, emission.g * 511.0, emission.b * 255.0);
				// R and G have 11 bits each and B has 10. Then pack them into a 32 bit uint
				uint final_emission = emission_u.r << 21 | emission_u.g << 10 | emission_u.b;
#ifdef NO_IMAGE_ATOMICS
				uint prev_emission = atomicAdd(emissive_only_map[lpos], final_emission);
#else
				uint prev_emission = imageAtomicAdd(emissive_only_map, pos, final_emission);
#endif

				// Adding can lead to colors overflowing, so validate
				uvec3 prev_emission_u = uvec3(prev_emission >> 21, (prev_emission << 11) >> 21, prev_emission % 1024);
				uint add_emission = final_emission + prev_emission;
				uvec3 add_emission_u = uvec3(add_emission >> 21, (add_emission << 11) >> 21, add_emission % 1024);

				bvec3 overflowing = lessThan(add_emission_u, prev_emission_u + emission_u);

				if (any(overflowing)) {
					uvec3 overflow_factor = mix(uvec3(0), uvec3(2047 << 21, 2047 << 10, 1023), overflowing);
					uint force_max = overflow_factor.r | overflow_factor.g | overflow_factor.b;
#ifdef NO_IMAGE_ATOMICS
					atomicOr(emissive_only_map[lpos], force_max);
#else
					imageAtomicOr(emissive_only_map, pos, force_max);
#endif
				}
			}
#endif
#ifdef ALBEDO_USED
			{
				vec3 scattering = albedo * clamp(density, 0.0, 1.0);
				scattering = clamp(scattering, vec3(0.0), vec3(1.0));
				// Thin fog scatters less than one 11-bit step (1/2047 per metre), so the rounding is dithered too.
				float d = fog_dither(pos, scene_params.temporal_frame, 1u);
				uvec3 scattering_u = uvec3(min(floor(scattering * vec3(2047.0, 2047.0, 1023.0) + d), vec3(2047.0, 2047.0, 1023.0)));
				// R and G have 11 bits each and B has 10. Then pack them into a 32 bit uint
				uint final_scattering = scattering_u.r << 21 | scattering_u.g << 10 | scattering_u.b;
#ifdef NO_IMAGE_ATOMICS
				uint prev_scattering = atomicAdd(light_only_map[lpos], final_scattering);
#else
				uint prev_scattering = imageAtomicAdd(light_only_map, pos, final_scattering);
#endif

				// Adding can lead to colors overflowing, so validate
				uvec3 prev_scattering_u = uvec3(prev_scattering >> 21, (prev_scattering << 11) >> 21, prev_scattering % 1024);
				uint add_scattering = final_scattering + prev_scattering;
				uvec3 add_scattering_u = uvec3(add_scattering >> 21, (add_scattering << 11) >> 21, add_scattering % 1024);

				bvec3 overflowing = lessThan(add_scattering_u, prev_scattering_u + scattering_u);

				if (any(overflowing)) {
					uvec3 overflow_factor = mix(uvec3(0), uvec3(2047 << 21, 2047 << 10, 1023), overflowing);
					uint force_max = overflow_factor.r | overflow_factor.g | overflow_factor.b;
#ifdef NO_IMAGE_ATOMICS
					atomicOr(light_only_map[lpos], force_max);
#else
					imageAtomicOr(light_only_map, pos, force_max);
#endif
				}
			}
#endif // ALBEDO_USED
		}
#endif // DENSITY_USED
	}
}

#endif // MODE_PIXEL
