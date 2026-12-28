/* clang-format off */
#[vertex]

#version 450

#VERSION_DEFINES

#include "bokeh_dof_inc.glsl"

layout(location = 0) out vec2 uv_interp;
/* clang-format on */

void main() {
	// old code, ARM driver bug on Mali-GXXx GPUs and Vulkan API 1.3.xxx
	// https://github.com/godotengine/godot/pull/92817#issuecomment-2168625982
	//vec2 base_arr[3] = vec2[](vec2(-1.0, -1.0), vec2(-1.0, 3.0), vec2(3.0, -1.0));
	//gl_Position = vec4(base_arr[gl_VertexIndex], 0.0, 1.0);
	//uv_interp = clamp(gl_Position.xy, vec2(0.0, 0.0), vec2(1.0, 1.0)) * 2.0; // saturate(x) * 2.0

	vec2 vertex_base;
	if (gl_VertexIndex == 0) {
		vertex_base = vec2(-1.0, -1.0);
	} else if (gl_VertexIndex == 1) {
		vertex_base = vec2(-1.0, 3.0);
	} else {
		vertex_base = vec2(3.0, -1.0);
	}
	gl_Position = vec4(vertex_base, 0.0, 1.0);
	uv_interp = clamp(vertex_base, vec2(0.0, 0.0), vec2(1.0, 1.0)) * 2.0; // saturate(x) * 2.0
}

/* clang-format off */
#[fragment]

#version 450

#VERSION_DEFINES

#include "bokeh_dof_inc.glsl"

layout(location = 0) in vec2 uv_interp;
/* clang-format on */

#ifdef MODE_GEN_BLUR_SIZE
layout(location = 0) out float weight;

layout(set = 0, binding = 0) uniform sampler2D source_depth;
#else
layout(location = 0) out vec4 frag_color;
#ifdef OUTPUT_WEIGHT
layout(location = 1) out float weight;
#endif

layout(set = 0, binding = 0) uniform sampler2D source_color;
layout(set = 1, binding = 0) uniform sampler2D source_weight;
#ifdef MODE_COMPOSITE_BOKEH
layout(set = 2, binding = 0) uniform sampler2D original_weight;
#endif
#endif

// Dynamic resolution: past the drawn part's last texel the buffers hold another frame. The taps stop there, as the
// sampler's clamp does at a texture's edge.
vec2 part_uv_max() {
	return vec2(params.depth_uv_scale_x, params.depth_uv_scale_y);
}

#ifndef MODE_GEN_BLUR_SIZE
vec4 read_color(vec2 uv) {
	return textureLod(source_color, min(uv, part_uv_max()), 0.0);
}

float read_weight(vec2 uv) {
	return textureLod(source_weight, min(uv, part_uv_max()), 0.0).r;
}
#endif

//DOF
// Bokeh single pass implementation based on https://tuxedolabs.blogspot.com/2018/05/bokeh-depth-of-field-in-single-pass.html

#ifdef MODE_GEN_BLUR_SIZE

float get_depth_at_pos(vec2 uv) {
	const vec2 share = vec2(params.depth_share_x, params.depth_share_y);
	if (any(lessThan(share, vec2(1.0)))) {
		uv = min(uv * share, share - 0.5 / vec2(textureSize(source_depth, 0)));
	}
	float depth = textureLod(source_depth, min(uv, part_uv_max()), 0.0).x * 2.0 - 1.0;
	if (params.orthogonal) {
		depth = -(depth * (params.z_far - params.z_near) - (params.z_far + params.z_near)) / 2.0;
	} else {
		depth = 2.0 * params.z_near * params.z_far / (params.z_far + params.z_near + depth * (params.z_far - params.z_near));
	}
	return depth;
}

float get_blur_size(float depth) {
	if (params.blur_near_active && depth < params.blur_near_begin) {
		if (params.use_physical_near) {
			// Physically-based.
			float d = abs(params.blur_near_begin - depth);
			return -(d / (params.blur_near_begin - d)) * params.blur_size_near - DEPTH_GAP; // Near blur is negative.
		} else {
			// Non-physically-based.
			return -(1.0 - smoothstep(params.blur_near_end, params.blur_near_begin, depth)) * params.blur_size - DEPTH_GAP; // Near blur is negative.
		}
	}

	if (params.blur_far_active && depth > params.blur_far_begin) {
		if (params.use_physical_far) {
			// Physically-based.
			float d = abs(params.blur_far_begin - depth);
			return (d / (params.blur_far_begin + d)) * params.blur_size_far + DEPTH_GAP;
		} else {
			// Non-physically-based.
			return smoothstep(params.blur_far_begin, params.blur_far_end, depth) * params.blur_size + DEPTH_GAP;
		}
	}

	return 0.0;
}

#endif

#if defined(MODE_BOKEH_BOX) || defined(MODE_BOKEH_HEXAGONAL)

vec4 weighted_filter_dir(vec2 dir, vec2 uv, vec2 pixel_size) {
	dir *= pixel_size;
	vec4 color = read_color(uv);
	color.a = read_weight(uv);

	vec4 accum = color;
	float total = 1.0;

	if (params.use_jitter) {
		uv += dir * (hash12n(uv + params.jitter_seed) - 0.5);
	}

	for (int i = 1; i <= params.blur_steps; i++) {
		// Both sides at once: they share a radius.
		const float radius = float(i) * params.blur_scale;
		if (!params.blur_near_active && radius - 0.5 >= color.a) {
			// Without a near blur nothing reaches further than this pixel's own (the limits below), so what is left of the
			// line only repeats it.
			const float rest = 2.0 * float(params.blur_steps - i + 1);
			accum += color * rest;
			total += rest;
			break;
		}

		const vec4 side_a = vec4(read_color(uv - dir * radius).rgb, read_weight(uv - dir * radius));
		const vec4 side_b = vec4(read_color(uv + dir * radius).rgb, read_weight(uv + dir * radius));

		// The smaller of the two blurs, by size and sign, says whether they reach each other.
		const vec2 limit = mix(vec2(abs(color.a)), abs(vec2(side_a.a, side_b.a)), lessThan(vec2(side_a.a, side_b.a), vec2(color.a))) - DEPTH_GAP;
		const vec2 m = smoothstep(radius - 0.5, radius + 0.5, limit);

		accum += mix(color, side_a, m.x) + mix(color, side_b, m.y);
		total += 2.0;
	}

	return accum / total;
}

#endif

void main() {
	vec2 pixel_size = 1.0 / vec2(params.size);
	// Already the pixel's centre, unlike the compute version's integer coordinates: another half pixel would read between
	// texels and blur and shift what is in focus.
	vec2 uv = uv_interp;

#ifdef MODE_GEN_BLUR_SIZE
	float center_depth = get_depth_at_pos(uv);
	weight = get_blur_size(center_depth);
#endif

#ifdef MODE_BOKEH_BOX
	//pixel_size*=0.5; //resolution is doubled

	float alpha = read_color(uv).a; // retain this
	vec2 dir = (params.second_pass ? vec2(0.0, 1.0) : vec2(1.0, 0.0));

	vec4 color = weighted_filter_dir(dir, uv, pixel_size);

	frag_color = color;
	frag_color.a = alpha; // attempt to retain this in case we have a transparent background, ignored if half_size
#ifdef OUTPUT_WEIGHT
	weight = color.a;
#endif

#endif

#ifdef MODE_BOKEH_HEXAGONAL

	//pixel_size*=0.5; //resolution is doubled

	float alpha = read_color(uv).a; // retain this

	vec2 dir = (params.second_pass ? normalize(vec2(1.0, 0.577350269189626)) : vec2(0.0, 1.0));

	vec4 color = weighted_filter_dir(dir, uv, pixel_size);

	if (params.second_pass) {
		dir = normalize(vec2(-1.0, 0.577350269189626));

		vec4 color2 = weighted_filter_dir(dir, uv, pixel_size);

		color.rgb = min(color.rgb, color2.rgb);
		color.a = (color.a + color2.a) * 0.5;
	}

	frag_color = color;
	frag_color.a = alpha; // attempt to retain this in case we have a transparent background, ignored if half_size
#ifdef OUTPUT_WEIGHT
	weight = color.a;
#endif

#endif

#ifdef MODE_BOKEH_CIRCULAR
	if (params.half_size) {
		pixel_size *= 0.5; //resolution is doubled
	}

	vec4 color = read_color(uv);
	float alpha = color.a; // retain this
	color.a = read_weight(uv);

	vec4 color_accum = color;
	float accum = 1.0;

	float radius = params.blur_scale;
	for (float ang = 0.0; radius < params.blur_size; ang += GOLDEN_ANGLE) {
		vec2 uv_adj = uv + vec2(cos(ang), sin(ang)) * pixel_size * radius;

		vec4 sample_color = read_color(uv_adj);
		sample_color.a = read_weight(uv_adj);

		float limit = abs(sample_color.a);
		if (sample_color.a > color.a) {
			limit = clamp(limit, 0.0, abs(color.a) * 2.0);
		}

		limit -= DEPTH_GAP;

		float m = smoothstep(radius - 0.5, radius + 0.5, limit);
		color_accum += mix(color_accum / accum, sample_color, m);
		accum += 1.0;

		radius += params.blur_scale / radius;
	}

	color_accum = color_accum / accum;

	frag_color.rgb = color_accum.rgb;
	frag_color.a = alpha; // attempt to retain this in case we have a transparent background, ignored if half_size
#ifdef OUTPUT_WEIGHT
	weight = color_accum.a;
#endif

#endif

#ifdef MODE_COMPOSITE_BOKEH
	frag_color.rgb = read_color(uv).rgb;

	float blurred_weight = read_weight(uv);
	float sharp_weight = texture(original_weight, uv).r;

	// As in the compute version: near blur (negative) spreads over what is in focus behind it, far blur never covers
	// what is in focus in front of it.
	float mix_amount;
	if (blurred_weight < sharp_weight) {
		mix_amount = min(1.0, max(0.0, max(abs(sharp_weight), abs(blurred_weight)) - DEPTH_GAP));
	} else {
		mix_amount = min(1.0, max(0.0, abs(sharp_weight) - DEPTH_GAP));
	}

	// let alpha blending take care of mixing
	frag_color.a = mix_amount;
#endif
}
