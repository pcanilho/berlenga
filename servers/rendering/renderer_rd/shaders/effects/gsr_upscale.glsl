#[vertex]

#version 450

#VERSION_DEFINES

// Snapdragon Game Super Resolution 1 (docs/ideas/mobile-thermal-scaling.md): a port of Qualcomm's
// sgsr1_shader_mobile_edge_direction.frag (github.com/SnapdragonStudios/snapdragon-gsr, sgsr/v1;
// Copyright (c) 2023-2025 Qualcomm Innovation Center, Inc., BSD-3-Clause, see COPYRIGHT.txt), RGBA mode:
// a 12-tap Lanczos-like filter and an adaptive sharpening in one fragment pass, the green channel standing in
// for luma. Changes for the engine: the input may be a part of its texture (dynamic resolution), so every tap is
// clamped to the part, which makes a part upscale exactly as a texture of that size; the output's upper clamp is
// the render target's largest value (HDR 2D); edge threshold and sharpness come from the push constant.

layout(location = 0) out vec2 uv_interp;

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
	uv_interp = clamp(vertex_base, vec2(0.0, 0.0), vec2(1.0, 1.0)) * 2.0; // saturate(x) * 2.0
}

#[fragment]

#version 450

#VERSION_DEFINES

precision mediump float;
precision highp int;

layout(location = 0) in vec2 uv_interp;

layout(set = 0, binding = 0) uniform mediump sampler2D source_color;

layout(location = 0) out vec4 frag_color;

layout(push_constant, std430) uniform Params {
	highp vec2 texel_size; // 1 / the source texture's size
	highp vec2 texture_size; // the source texture's size
	highp vec2 part_uv; // the part's share of the texture (1, 1: the whole texture)
	highp ivec2 part_size; // the part, in texels
	float edge_threshold;
	float edge_sharpness;
	float max_value;
	float pad;
}
params;

float fast_lanczos2(float x) {
	float wA = x - 4.0;
	float wB = x * wA - wA;
	wA *= wA;
	return wB * wA;
}

#ifdef USE_EDGE_DIRECTION
vec2 weight_y(float dx, float dy, float c, vec3 data) {
	float std = data.x;
	vec2 dir = data.yz;

	float edge_dis = ((dx * dir.y) + (dy * dir.x));
	float x = (((dx * dx) + (dy * dy)) + ((edge_dis * edge_dis) * ((clamp(((c * c) * std), 0.0, 1.0) * 0.7) + -1.0)));
	float w = fast_lanczos2(x);
	return vec2(w, w * c);
}

vec2 edge_direction(vec4 left, vec4 right) {
	vec2 dir;
	float RxLz = (right.x + (-left.z));
	float RwLy = (right.w + (-left.y));
	vec2 delta;
	delta.x = (RxLz + RwLy);
	delta.y = (RxLz + (-RwLy));
	float length_inv = inversesqrt((delta.x * delta.x + 3.075740e-05) + (delta.y * delta.y));
	dir.x = (delta.x * length_inv);
	dir.y = (delta.y * length_inv);
	return dir;
}
#else
vec2 weight_y(float dx, float dy, float c, float data) {
	float std = data;
	float x = ((dx * dx) + (dy * dy)) * 0.55 + clamp(abs(c) * std, 0.0, 1.0);
	float w = fast_lanczos2(x);
	return vec2(w, w * c);
}
#endif

// textureGather(source_color, p_coord, 1) as a texture of the part's size would answer it (clamp to edge): the
// gather itself inside the part, four clamped fetches where its 2x2 footprint crosses the part's edge.
vec4 gather_green(highp vec2 p_coord) {
	highp ivec2 base = ivec2(floor(p_coord * params.texture_size - 0.5));
	if (all(greaterThanEqual(base, ivec2(0))) && all(lessThan(base + 1, params.part_size))) {
		return textureGather(source_color, p_coord, 1);
	}
	highp ivec2 i0 = clamp(base, ivec2(0), params.part_size - 1);
	highp ivec2 i1 = clamp(base + 1, ivec2(0), params.part_size - 1);
	// Gather order: (x0, y1), (x1, y1), (x1, y0), (x0, y0).
	return vec4(texelFetch(source_color, ivec2(i0.x, i1.y), 0).g, texelFetch(source_color, i1, 0).g, texelFetch(source_color, ivec2(i1.x, i0.y), 0).g, texelFetch(source_color, i0, 0).g);
}

void main() {
	// The output covers the part: its UV in the texture, held inside the part's edge texels' centres (a bilinear
	// read past them would mix in texels outside the part; a texture of the part's size clamps there).
	highp vec2 uv = uv_interp * params.part_uv;
	uv = clamp(uv, 0.5 * params.texel_size, (vec2(params.part_size) - 0.5) * params.texel_size);

	vec4 color;
	color.xyz = textureLod(source_color, uv, 0.0).xyz;

	highp vec2 img_coord = ((uv * params.texture_size) + vec2(-0.5, 0.5));
	highp vec2 img_coord_pixel = floor(img_coord);
	highp vec2 coord = (img_coord_pixel * params.texel_size);
	vec2 pl = (img_coord + (-img_coord_pixel));
	vec4 left = gather_green(coord);

	float edge_vote = abs(left.z - left.y) + abs(color.y - left.y) + abs(color.y - left.z);
	if (edge_vote > params.edge_threshold) {
		coord.x += params.texel_size.x;

		vec4 right = gather_green(coord + vec2(params.texel_size.x, 0.0));
		vec4 up_down;
		up_down.xy = gather_green(coord + vec2(0.0, -params.texel_size.y)).wz;
		up_down.zw = gather_green(coord + vec2(0.0, params.texel_size.y)).yx;

		float mean = (left.y + left.z + right.x + right.w) * 0.25;
		left = left - vec4(mean);
		right = right - vec4(mean);
		up_down = up_down - vec4(mean);
		color.w = color.y - mean;

		float sum = (((((abs(left.x) + abs(left.y)) + abs(left.z)) + abs(left.w)) + (((abs(right.x) + abs(right.y)) + abs(right.z)) + abs(right.w))) + (((abs(up_down.x) + abs(up_down.y)) + abs(up_down.z)) + abs(up_down.w)));
		float sum_mean = 1.014185e+01 / sum;
		float std = (sum_mean * sum_mean);

#ifdef USE_EDGE_DIRECTION
		vec3 data = vec3(std, edge_direction(left, right));
#else
		float data = std;
#endif
		vec2 aWY = weight_y(pl.x, pl.y + 1.0, up_down.x, data);
		aWY += weight_y(pl.x - 1.0, pl.y + 1.0, up_down.y, data);
		aWY += weight_y(pl.x - 1.0, pl.y - 2.0, up_down.z, data);
		aWY += weight_y(pl.x, pl.y - 2.0, up_down.w, data);
		aWY += weight_y(pl.x + 1.0, pl.y - 1.0, left.x, data);
		aWY += weight_y(pl.x, pl.y - 1.0, left.y, data);
		aWY += weight_y(pl.x, pl.y, left.z, data);
		aWY += weight_y(pl.x + 1.0, pl.y, left.w, data);
		aWY += weight_y(pl.x - 1.0, pl.y - 1.0, right.x, data);
		aWY += weight_y(pl.x - 2.0, pl.y - 1.0, right.y, data);
		aWY += weight_y(pl.x - 2.0, pl.y, right.z, data);
		aWY += weight_y(pl.x - 1.0, pl.y, right.w, data);

		float final_y = aWY.y / aWY.x;
		float max_y = max(max(left.y, left.z), max(right.x, right.w));
		float min_y = min(min(left.y, left.z), min(right.x, right.w));
		float delta_y = clamp(params.edge_sharpness * final_y, min_y, max_y) - color.w;

		// Smooth high contrast input.
		delta_y = clamp(delta_y, -23.0 / 255.0, 23.0 / 255.0);

		color.xyz = clamp(color.xyz + delta_y, 0.0, params.max_value);
	}

	frag_color = vec4(color.xyz, 1.0); // As SGSR: the alpha channel is not used.
}
