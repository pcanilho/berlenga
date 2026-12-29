/**************************************************************************/
/*  ss_normal_from_depth.glsl                                             */
/**************************************************************************/
/*                         This file is part of:                          */
/*                                BERLENGA                                */
/*                          https://berlenga.dev                          */
/**************************************************************************/
/* Copyright (c) 2026-present Paulo Canilho and Berlenga contributors.    */
/*                                                                        */
/* This Source Code Form is subject to the terms of the Mozilla Public    */
/* License, v. 2.0. If a copy of the MPL was not distributed with this    */
/* file, You can obtain one at https://mozilla.org/MPL/2.0/.              */
/*                                                                        */
/* Portions Copyright (c) 2014-present Godot Engine contributors (see     */
/* AUTHORS.md) and (c) 2007-2014 Juan Linietsky, Ariel Manzur, under the  */
/* MIT license in LICENSE.txt.                                            */
/**************************************************************************/

// View-space normals rebuilt from the depth buffer, for screen-space ambient occlusion where no pass drew a normal buffer:
// Mobile, and Forward+ with rendering/forward_clustered/ssao_normals_from_depth. Each axis takes the neighbour whose depth is closer to the pixel's own, so silhouettes don't
// bend the normal towards the background (J. Turanszki, "Improved normal reconstruction from depth", Wicked Engine,
// 2019; Y. Wu, "Accurate normal reconstruction from depth buffer", 2021). The output matches Forward+'s normal buffer:
// rgb = normal * 0.5 + 0.5 in view space, read by ssao.glsl with normalize(rgb * 2 - 1).

#[compute]

#version 450

#VERSION_DEFINES

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(set = 0, binding = 0) uniform sampler2D source_depth;
layout(rgba8, set = 0, binding = 1) uniform restrict writeonly image2D dest_normal;

layout(push_constant, std430) uniform Params {
	mat4 inv_projection;
	ivec2 size;
	bool quarter; // Only the pixels half-size SSAO reads: two of every four, each way.
	uint pad;
}
params;

vec3 view_position(ivec2 p_pos) {
	p_pos = clamp(p_pos, ivec2(0), params.size - 1);
	float depth = texelFetch(source_depth, p_pos, 0).r;
	vec2 uv = (vec2(p_pos) + 0.5) / vec2(params.size);
	vec4 ndc = vec4(uv * 2.0 - 1.0, depth, 1.0);
	vec4 view = params.inv_projection * ndc;
	return view.xyz / view.w;
}

void main() {
	ivec2 pos = ivec2(gl_GlobalInvocationID.xy);
	if (params.quarter) {
		pos = (pos >> 1) * 4 + (pos & 1);
	}
	if (any(greaterThanEqual(pos, params.size))) {
		return;
	}

	vec3 c = view_position(pos);
	vec3 l = view_position(pos + ivec2(-1, 0));
	vec3 r = view_position(pos + ivec2(1, 0));
	vec3 t = view_position(pos + ivec2(0, -1));
	vec3 b = view_position(pos + ivec2(0, 1));

	// The neighbour on the same surface: the one whose depth is closer to this pixel's.
	vec3 dx = abs(l.z - c.z) < abs(r.z - c.z) ? c - l : r - c;
	vec3 dy = abs(t.z - c.z) < abs(b.z - c.z) ? c - t : b - c;

	vec3 n = cross(dy, dx);
	float len = length(n);
	n = len > 0.0 ? n / len : vec3(0.0, 0.0, 1.0);
	// Facing the camera (view space looks down -Z, so the camera is at the origin).
	if (dot(n, -c) < 0.0) {
		n = -n;
	}

	imageStore(dest_normal, pos, vec4(n * 0.5 + 0.5, 0.0));
}
