#[vertex]

#version 450

#VERSION_DEFINES

// Snapdragon Game Super Resolution 2 (docs/ideas/mobile-temporal-upscaling.md), second pass: a port of
// sgsr2_upscale.fs, two-pass fragment version (github.com/SnapdragonGameStudios/snapdragon-gsr, sgsr/v2;
// Copyright (c) 2024 Qualcomm Innovation Center, Inc., BSD-3-Clause, see COPYRIGHT.txt): five samples of this
// frame's jittered image through a Lanczos-like kernel, over the last output, moved along and held to the range of
// colors around the pixel. Changes for the engine:
// - The input is linear HDR, before the tonemap, and Qualcomm's constants are for colors from 0 to 1: samples and
//   history are filtered through Karis's reversible tonemap ("Tone Mapping", 2013), which also keeps fireflies out.
// - The input may be a part of its texture (dynamic resolution), so every sample is clamped to the part.
// - The output is dithered to the small float and 10-bit formats, which would otherwise stop short of the average.
// - Alpha takes the same way through as the color, for transparent viewports.

layout(location = 0) out highp vec2 uv_interp;

void main() {
	vec2 vertex_base;
	if (gl_VertexIndex == 0) {
		vertex_base = vec2(-1.0, -1.0);
	} else if (gl_VertexIndex == 1) {
		vertex_base = vec2(-1.0, 3.0);
	} else {
		vertex_base = vec2(3.0, -1.0);
	}
	gl_Position = vec4(vertex_base, 0.0, 1.0);
	uv_interp = vertex_base * 0.5 + 0.5;
}

#[fragment]

#version 450

#VERSION_DEFINES

precision mediump float;
precision highp int;

layout(location = 0) in highp vec2 uv_interp;

layout(set = 0, binding = 0) uniform highp sampler2D source_color;
layout(set = 0, binding = 1) uniform highp sampler2D source_motion_edge;
layout(set = 0, binding = 2) uniform highp sampler2D source_history;
layout(set = 0, binding = 3) uniform highp sampler2D source_last_motion_edge;

layout(location = 0) out highp vec4 frag_color;

#define DITHER_NONE 0
#define DITHER_FLOAT_11_11_10 1
#define DITHER_UNORM_10 2

layout(push_constant, std430) uniform Params {
	highp vec2 part_size; // The part of the source drawn this frame, in texels.
	highp vec2 part_texel_size; // 1 / that.
	highp vec2 jitter; // Where the image is moved to this frame, in texels of the source, y down.
	highp vec2 output_size;
	highp float scale; // Output texels to one of the source, along x.
	highp float box_scale; // How far history may leave the colors around it where nothing moves.
	highp float still_contribution; // Of a history outside that range, once the camera rests.
	bool reset;
	int dither;
	highp float noise_offset;
	highp vec2 last_part; // The part of the last frame's motion that was drawn, in UV; 0: nothing moved by itself then.
}
params;

#include "../float_color_dither_inc.glsl"

#ifdef USE_ALPHA
#define hvec_color highp vec4
#define vec_color vec4
#define SWIZZLE rgba
#else
#define hvec_color highp vec3
#define vec_color vec3
#define SWIZZLE rgb
#endif

#define MAX_COLOR 64000.0

hvec_color tonemap(hvec_color p_color) {
	// In this order a NaN becomes 0. It would never leave the history.
	p_color = min(vec_color(MAX_COLOR), max(vec_color(0.0), p_color));
	p_color.rgb /= 1.0 + max(p_color.r, max(p_color.g, p_color.b));
	return p_color;
}

hvec_color tonemap_inverse(hvec_color p_color) {
	p_color.rgb /= max(1.0 / (1.0 + MAX_COLOR), 1.0 - max(p_color.r, max(p_color.g, p_color.b)));
	return p_color;
}

float fast_lanczos(float p_base) {
	float y = p_base - 1.0;
	float y2 = y * y;
	return (0.75 * y + y2) * y2;
}

// The history where the picture moved by a part of a texel, through a Catmull-Rom filter in five bilinear taps (Jimenez,
// "Filmic SMAA", SIGGRAPH 2016). Qualcomm's one bilinear tap softens it a little every frame, which adds up under a
// moving camera.
hvec_color history_filtered(highp vec2 p_uv) {
	highp vec2 texel_size = 1.0 / params.output_size;
	highp vec2 position = p_uv * params.output_size;
	highp vec2 center = floor(position - 0.5) + 0.5;
	vec2 f = vec2(position - center);
	vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
	vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
	vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
	vec2 w3 = f * f * (-0.5 + 0.5 * f);
	vec2 w12 = w1 + w2;
	highp vec2 uv0 = (center - 1.0) * texel_size;
	highp vec2 uv12 = (center + w2 / w12) * texel_size;
	highp vec2 uv3 = (center + 2.0) * texel_size;
	vec_color sum = tonemap(textureLod(source_history, uv12, 0.0).SWIZZLE) * (w12.x * w12.y);
	sum += tonemap(textureLod(source_history, vec2(uv12.x, uv0.y), 0.0).SWIZZLE) * (w12.x * w0.y);
	sum += tonemap(textureLod(source_history, vec2(uv0.x, uv12.y), 0.0).SWIZZLE) * (w0.x * w12.y);
	sum += tonemap(textureLod(source_history, vec2(uv3.x, uv12.y), 0.0).SWIZZLE) * (w3.x * w12.y);
	sum += tonemap(textureLod(source_history, vec2(uv12.x, uv3.y), 0.0).SWIZZLE) * (w12.x * w3.y);
	float weight = w12.x * w12.y + w12.x * w0.y + w0.x * w12.y + w3.x * w12.y + w12.x * w3.y;
	return clamp(sum / weight, vec_color(0.0), vec_color(1.0));
}

struct Samples {
	vec_color color; // Through the kernel.
	float weight;
	vec_color box_center;
	vec_color box_square;
	float box_weight;
	vec_color box_min;
	vec_color box_max;
};

void add_sample(inout Samples r_samples, highp ivec2 p_texel, ivec2 p_offset, vec2 p_distance, float p_kernel, float p_curve) {
	highp ivec2 texel = clamp(p_texel + p_offset, ivec2(0), ivec2(params.part_size) - 1);
	vec_color color = tonemap(texelFetch(source_color, texel, 0).SWIZZLE);
	vec2 apart = p_distance + vec2(p_offset);
	float apart_squared = dot(apart, apart);
	float weight = fast_lanczos(clamp(apart_squared * p_kernel, 0.0, 1.0));
	r_samples.color += color * weight;
	r_samples.weight += weight;
	float box_weight = exp(apart_squared * p_curve);
	r_samples.box_center += color * box_weight;
	r_samples.box_square += color * color * box_weight;
	r_samples.box_weight += box_weight;
	r_samples.box_min = min(r_samples.box_min, color);
	r_samples.box_max = max(r_samples.box_max, color);
}

void main() {
	highp vec2 jittered_uv = clamp(uv_interp + params.jitter * params.part_texel_size, 0.0, 1.0);
	highp ivec2 texel = min(ivec2(jittered_uv * params.part_size), ivec2(params.part_size) - 1);

	highp vec4 motion_edge = texelFetch(source_motion_edge, texel, 0);
	highp vec2 motion = motion_edge.xy;
	float edge = motion_edge.z;
	float motion_length = min(length(motion * params.output_size), 1000.0);

	float kernel_min = max(1.0, 0.3 + 0.3 * params.scale);
	float kernel = 0.5 * mix(params.scale, kernel_min, 0.25 * edge);
	float curve = mix(-2.0, -3.0, clamp(motion_length * 0.02, 0.0, 1.0));
	vec2 apart = vec2(texel) + 0.5 - params.jitter - uv_interp * params.part_size;

	Samples samples;
	samples.color = vec_color(0.0);
	samples.weight = 0.0;
	samples.box_center = vec_color(0.0);
	samples.box_square = vec_color(0.0);
	samples.box_weight = 0.0;
	samples.box_min = vec_color(1.0);
	samples.box_max = vec_color(0.0);
	add_sample(samples, texel, ivec2(0, 1), apart, kernel * kernel, curve);
	add_sample(samples, texel, ivec2(1, 0), apart, kernel * kernel, curve);
	add_sample(samples, texel, ivec2(-1, 0), apart, kernel * kernel, curve);
	add_sample(samples, texel, ivec2(0, 0), apart, kernel * kernel, curve);
	add_sample(samples, texel, ivec2(0, -1), apart, kernel * kernel, curve);

	vec_color box_center = samples.box_center / samples.box_weight;
	vec_color box_deviation = sqrt(abs(samples.box_square / samples.box_weight - box_center * box_center));
	// The kernel may overshoot the samples a little, and less near 1, which stands for the brightest color there is.
	float overshoot = 0.075 * (1.0 - max(samples.box_max.r, max(samples.box_max.g, samples.box_max.b)));
	vec_color color = clamp(samples.color / samples.weight, max(vec_color(0.0), samples.box_min - 0.075), min(vec_color(1.0), samples.box_max + overshoot));
	float color_weight = samples.weight * (1.0 / 3.0);

	highp vec2 history_uv = uv_interp - 0.5 * motion;
	if (!params.reset) {
		history_uv = clamp(history_uv, 0.0, 1.0);
		vec_color history;
		if (motion_length > 0.01) {
			history = history_filtered(history_uv);
		} else {
			history = tonemap(textureLod(source_history, history_uv, 0.0).SWIZZLE);
		}

		float history_weight = 1.0 - edge;
		history_weight = min(history_weight, mix(history_weight, color_weight * 10.0, clamp(10.0 * motion_length, 0.0, 1.0)));
		history_weight = min(history_weight, mix(history_weight, color_weight, clamp(motion_length * 0.05, 0.0, 1.0)));

		vec_color box_size = box_deviation * mix(params.box_scale, 1.0, max(edge, clamp(motion_length * 0.05, 0.0, 1.0)));
		vec_color box_min = max(samples.box_min, box_center - box_size);
		vec_color box_max = min(samples.box_max, box_center + box_size);
		vec_color clamped = clamp(history, box_min, box_max);

		// What something that moved by itself uncovers has that thing in its history. The range of colors around it keeps a
		// part of that where the background has detail, so their mean takes its place where it held another motion than there
		// is now (velocity rejection, as in Unity's HDRP; without the camera's part, or a jerky camera would lose it
		// everywhere).
		float uncovered = 0.0;
		if (params.last_part.x > 0.0) {
			highp float last_moved = textureLod(source_last_motion_edge, history_uv * params.last_part, 0.0).w;
			uncovered = clamp(abs(last_moved - motion_edge.w) * params.output_size.x - 0.5, 0.0, 1.0);
		}

		float contribution = 1.0;
		if (any(notEqual(clamped, history))) {
			contribution = abs(motion.x) + abs(motion.y) > 0.000001 ? 0.0 : params.still_contribution;
		}
		history = mix(clamped, history, contribution);
		history = mix(history, box_center, uncovered);
		history_weight = mix(min(history_weight, 0.1), history_weight, contribution * (1.0 - uncovered));

		color = mix(history, color, clamp(color_weight / max(0.0001, history_weight + color_weight), 0.0, 1.0));
	} else {
		// The kernel alone is noise where its weights cancel out.
		color = mix(box_center, color, clamp(color_weight / max(0.0001, 0.1 + color_weight), 0.0, 1.0));
	}

	hvec_color linear_color = tonemap_inverse(color);
#ifdef USE_ALPHA
	frag_color = linear_color;
#else
	frag_color = vec4(linear_color, 1.0);
#endif
	if (params.dither != DITHER_NONE) {
		highp vec3 noise = float_color_dither_noise(gl_FragCoord.xy + params.noise_offset);
		if (params.dither == DITHER_FLOAT_11_11_10) {
			frag_color.rgb = float_color_dither(frag_color.rgb, noise);
		} else {
			frag_color.rgb += (noise - 0.5) / 1023.0;
		}
	}
}
