#[compute]

#version 450

#VERSION_DEFINES

#extension GL_EXT_samplerless_texture_functions : enable

// Screen-space sun shadows: a GLSL port of Bend Studio's bend_sss_gpu.h (Days Gone, SIGGRAPH 2023; thirdparty/bend_sss).
//
// Copyright 2023 Sony Interactive Entertainment.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.
//
// Changes from the original: GLSL, depth read with texelFetch and an explicit far-depth border (the original's
// clamp-to-border sampler), no wave-intrinsic early out (pixels at the far plane, the sky, are skipped after the
// shared-memory fill instead), the result written only inside the image, the debug outputs dropped, orthographic views
// (a thickness scale of their own), and a thickness of their own for the pixels of thin casters (THIN_CASTERS).

#define WAVE_SIZE 64
#define SAMPLE_COUNT 60
#define HARD_SHADOW_SAMPLES 4
#define FADE_OUT_SAMPLES 8
#define READ_COUNT (SAMPLE_COUNT / WAVE_SIZE + 2)

layout(local_size_x = WAVE_SIZE, local_size_y = 1, local_size_z = 1) in;

layout(set = 0, binding = 0) uniform texture2D depth_texture;
layout(r8, set = 0, binding = 1) uniform restrict writeonly image2D output_image;
#ifdef THIN_CASTERS
layout(set = 0, binding = 2) uniform texture2D thin_casters; // 1: a pixel of a thin caster, thin_thickness deep
#endif

layout(push_constant, std430) uniform Params {
	vec4 light_coordinate;
	ivec2 wave_offset;
	ivec2 depth_size;
	float far_depth;
	float near_depth;
	float surface_thickness;
	float bilinear_threshold;
	float shadow_contrast;
	uint ignore_edge_pixels;
	float orthogonal_depth_scale; // over 0: an orthographic view, what the thickness and edge threshold scale by
	float thin_thickness;
}
params;

shared float depth_data[READ_COUNT * WAVE_SIZE]; // THIN_CASTERS: the lowest bit says whether a thin caster's

float read_depth(vec2 p_xy) {
	ivec2 q = ivec2(floor(p_xy));
	if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, params.depth_size))) {
		return params.far_depth;
	}
	return texelFetch(depth_texture, q, 0).r;
}

// How far a caster's depth is from the receiver's in units of the caster's thickness, the receiver's start and scale for a
// solid caster in p_solid and for a thin one in p_thin.
float depth_delta_to(int p_index, vec2 p_solid, vec2 p_thin) {
	const float depth = depth_data[p_index];
#ifdef THIN_CASTERS
	const vec2 start_scale = (floatBitsToUint(depth) & 1u) != 0u ? p_thin : p_solid;
#else
	const vec2 start_scale = p_solid;
#endif
	return abs(start_scale.x - depth * start_scale.y);
}

void main() {
	const ivec3 group_id = ivec3(gl_WorkGroupID);
	const int thread_id = int(gl_LocalInvocationID.x);

	// ComputeWavefrontExtents().
	ivec2 xy = group_id.yz * WAVE_SIZE + params.wave_offset;
	vec2 light_xy = floor(params.light_coordinate.xy) + 0.5;
	vec2 light_xy_fraction = params.light_coordinate.xy - light_xy;
	bool reverse_direction = params.light_coordinate.w > 0.0;

	ivec2 sign_xy = sign(xy);
	bool horizontal = abs(xy.x + sign_xy.y) < abs(xy.y - sign_xy.x);

	ivec2 axis;
	axis.x = horizontal ? (+sign_xy.y) : 0;
	axis.y = horizontal ? 0 : (-sign_xy.x);

	xy = axis * group_id.x + xy;
	vec2 xy_f = vec2(xy);

	bool x_axis_major = abs(xy_f.x) > abs(xy_f.y);
	float major_axis = x_axis_major ? xy_f.x : xy_f.y;

	float major_axis_start = abs(major_axis);
	float major_axis_end = abs(major_axis) - float(WAVE_SIZE);

	float ma_light_frac = x_axis_major ? light_xy_fraction.x : light_xy_fraction.y;
	ma_light_frac = major_axis > 0.0 ? -ma_light_frac : ma_light_frac;

	vec2 start_xy = xy_f + light_xy;
	vec2 end_xy = mix(params.light_coordinate.xy, start_xy, (major_axis_end + ma_light_frac) / (major_axis_start + ma_light_frac));
	vec2 xy_delta = start_xy - end_xy;

	float thread_step = float(thread_id ^ (reverse_direction ? 0 : (WAVE_SIZE - 1)));

	vec2 pixel_xy = mix(start_xy, end_xy, thread_step / float(WAVE_SIZE));
	float pixel_distance = major_axis_start - thread_step + ma_light_frac;

	// WriteScreenSpaceShadow().
	float sampling_depth[READ_COUNT];
	float shadowing_depth[READ_COUNT];
	float depth_thickness_scale[READ_COUNT];
	float sample_distance[READ_COUNT];
#ifdef THIN_CASTERS
	uint thin[READ_COUNT];
#endif

	const float direction = -params.light_coordinate.w;
	const float z_sign = params.near_depth > params.far_depth ? -1.0 : 1.0;

	vec2 write_xy = floor(pixel_xy);

	for (int i = 0; i < READ_COUNT; i++) {
		vec2 read_xy = floor(pixel_xy);
		float minor_axis = x_axis_major ? pixel_xy.y : pixel_xy.x;
		const float edge_skip = 1e20;

		float bilinear = fract(minor_axis) - 0.5;
		float bias = bilinear > 0.0 ? 1.0 : -1.0;
		vec2 offset_xy = vec2(x_axis_major ? 0.0 : bias, x_axis_major ? bias : 0.0);

		vec2 depths;
		depths.x = read_depth(read_xy);
		depths.y = read_depth(read_xy + offset_xy);
#ifdef THIN_CASTERS
		thin[i] = texelFetch(thin_casters, clamp(ivec2(read_xy), ivec2(0), params.depth_size - 1), 0).r > 0.5 ? 1u : 0u;
#endif

		// In perspective, depth's distance to the far plane goes as 1 / distance: the thickness is a share of the distance.
		depth_thickness_scale[i] = params.orthogonal_depth_scale > 0.0 ? params.orthogonal_depth_scale : abs(params.far_depth - depths.x);

		bool use_point_filter = abs(depths.x - depths.y) > depth_thickness_scale[i] * params.bilinear_threshold;

		// BilinearSamplingOffsetMode false (the original's recommended start).
		sampling_depth[i] = depths.x;
		float edge_depth = params.ignore_edge_pixels != 0 ? edge_skip : depths.x;
		float shadow_depth = depths.x + abs(depths.x - depths.y) * z_sign;
		shadowing_depth[i] = use_point_filter ? edge_depth : shadow_depth;

		sample_distance[i] = pixel_distance + float(WAVE_SIZE * i) * direction;

		pixel_xy += xy_delta * direction;
	}

	// The sky (far plane) takes no shadow; it still fills its part of the shared depths.
	bool sky = sampling_depth[0] == params.far_depth;
	bool skip_pixel = any(lessThan(write_xy, vec2(0.0))) || any(greaterThanEqual(write_xy, vec2(params.depth_size)));

	for (int i = 0; i < READ_COUNT; i++) {
		float stored_depth = (shadowing_depth[i] - params.light_coordinate.z) / sample_distance[i];
		if (i != 0) {
			stored_depth = sample_distance[i] > 0.0 ? stored_depth : 1e10;
		}
#ifdef THIN_CASTERS
		stored_depth = uintBitsToFloat((floatBitsToUint(stored_depth) & ~1u) | thin[i]);
#endif
		depth_data[i * WAVE_SIZE + thread_id] = stored_depth;
	}

	memoryBarrierShared();
	barrier();

	if (skip_pixel) {
		return;
	}
	if (sky) {
		imageStore(output_image, ivec2(write_xy), vec4(1.0)); // not left as an earlier frame wrote it
		return;
	}

	float start_depth = sampling_depth[0];
	start_depth = (start_depth - params.light_coordinate.z) / sample_distance[0];

	int sample_index = thread_id + 1;

	vec4 shadow_value = vec4(1.0);
	float hard_shadow = 1.0;

	const vec2 depth_scale = min(vec2(sample_distance[0] + direction), 1.0 / vec2(params.surface_thickness, params.thin_thickness)) * sample_distance[0] / depth_thickness_scale[0];
	const vec2 solid = vec2(start_depth * depth_scale.x - z_sign, depth_scale.x);
	const vec2 thin_caster = vec2(start_depth * depth_scale.y - z_sign, depth_scale.y);

	for (int i = 0; i < HARD_SHADOW_SAMPLES; i++) {
		float depth_delta = depth_delta_to(sample_index + i, solid, thin_caster);
		hard_shadow = min(hard_shadow, depth_delta);
	}

	for (int i = HARD_SHADOW_SAMPLES; i < SAMPLE_COUNT - FADE_OUT_SAMPLES; i++) {
		float depth_delta = depth_delta_to(sample_index + i, solid, thin_caster);
		shadow_value[i & 3] = min(shadow_value[i & 3], depth_delta);
	}

	for (int i = SAMPLE_COUNT - FADE_OUT_SAMPLES; i < SAMPLE_COUNT; i++) {
		float depth_delta = depth_delta_to(sample_index + i, solid, thin_caster);
		const float fade_out = float(i + 1 - (SAMPLE_COUNT - FADE_OUT_SAMPLES)) / float(FADE_OUT_SAMPLES + 1) * 0.75;
		shadow_value[i & 3] = min(shadow_value[i & 3], depth_delta + fade_out);
	}

	shadow_value = clamp(shadow_value * params.shadow_contrast + (1.0 - params.shadow_contrast), 0.0, 1.0);
	hard_shadow = clamp(hard_shadow * params.shadow_contrast + (1.0 - params.shadow_contrast), 0.0, 1.0);

	float result = dot(shadow_value, vec4(0.25));
	result = min(hard_shadow, result);

	imageStore(output_image, ivec2(write_xy), vec4(result));
}
