#[compute]

#version 450

#VERSION_DEFINES

// Quad efficiency of the camera's opaque geometry (docs/ideas/visibility-buffer.md, phase 1). The depth prepass wrote
// a triangle ID per pixel (scene_forward_clustered.glsl, sc_visibility_ids()); 0 is background. Per 2x2 quad: the
// forward colour pass shades every triangle that touches the quad with all four lanes, a visibility resolve shades
// each covered pixel once. Sums go to a small buffer the CPU reads back (BERLENGA_VIS_STATS=1).

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(set = 0, binding = 0, rg32ui) uniform restrict readonly uimage2D visibility_ids;

layout(set = 0, binding = 1, std430) restrict buffer Stats {
	uint covered_pixels; // pixels with geometry: the lanes a resolve shades
	uint covered_quads; // quads with at least one such pixel
	uint triangle_quads; // (triangle, quad) pairs: the forward pass shades 4 lanes for each
	uint single_pixel_triangle_quads; // pairs where the triangle covers one pixel of the quad (3 helper lanes)
	uint histogram[4]; // quads by distinct triangles: 1, 2, 3, 4
	uint class_pixels[3]; // covered pixels by the class of their triangle's element (static, discard, moving)
	uint class_triangle_quads[3]; // (triangle, quad) pairs by class
}
stats;

// Each opaque element's class, by instance data index (render_forward_clustered.cpp, _visibility_stats_dispatch).
layout(set = 0, binding = 2, std430) restrict readonly buffer Classes {
	uint data[];
}
classes;

layout(push_constant, std430) uniform Params {
	ivec2 size;
	uint element_count;
	uint pad;
}
params;

shared uint s_counts[14];

uint element_class(uint p_id_x) {
	uint index = (p_id_x & 0xFFFFFFu) - 1u;
	return index < params.element_count ? min(classes.data[index], 2u) : 0u;
}

void main() {
	if (gl_LocalInvocationIndex < 14u) {
		s_counts[gl_LocalInvocationIndex] = 0u;
	}
	barrier();

	ivec2 quad = ivec2(gl_GlobalInvocationID.xy);
	ivec2 base = quad * 2;
	if (all(lessThan(base, params.size))) {
		uvec2 ids[4];
		bool valid[4];
		for (int i = 0; i < 4; i++) {
			ivec2 p = base + ivec2(i & 1, i >> 1);
			valid[i] = all(lessThan(p, params.size));
			ids[i] = valid[i] ? imageLoad(visibility_ids, p).xy : uvec2(0u);
			valid[i] = valid[i] && ids[i].x != 0u;
		}
		uint pixels = 0u;
		uint triangles = 0u;
		uint singles = 0u;
		for (int i = 0; i < 4; i++) {
			if (!valid[i]) {
				continue;
			}
			pixels++;
			atomicAdd(s_counts[8u + element_class(ids[i].x)], 1u);
			bool first = true;
			for (int j = 0; j < i; j++) {
				if (valid[j] && ids[j] == ids[i]) {
					first = false;
				}
			}
			if (first) {
				triangles++;
				atomicAdd(s_counts[11u + element_class(ids[i].x)], 1u);
				uint same = 0u;
				for (int j = 0; j < 4; j++) {
					same += (valid[j] && ids[j] == ids[i]) ? 1u : 0u;
				}
				singles += same == 1u ? 1u : 0u;
			}
		}
		if (pixels > 0u) {
			atomicAdd(s_counts[0], pixels);
			atomicAdd(s_counts[1], 1u);
			atomicAdd(s_counts[2], triangles);
			atomicAdd(s_counts[3], singles);
			atomicAdd(s_counts[3u + triangles], 1u);
		}
	}
	barrier();
	if (gl_LocalInvocationIndex < 14u && s_counts[gl_LocalInvocationIndex] != 0u) {
		uint v = s_counts[gl_LocalInvocationIndex];
		switch (gl_LocalInvocationIndex) {
			case 0u:
				atomicAdd(stats.covered_pixels, v);
				break;
			case 1u:
				atomicAdd(stats.covered_quads, v);
				break;
			case 2u:
				atomicAdd(stats.triangle_quads, v);
				break;
			case 3u:
				atomicAdd(stats.single_pixel_triangle_quads, v);
				break;
			case 4u:
			case 5u:
			case 6u:
			case 7u:
				atomicAdd(stats.histogram[gl_LocalInvocationIndex - 4u], v);
				break;
			case 8u:
			case 9u:
			case 10u:
				atomicAdd(stats.class_pixels[gl_LocalInvocationIndex - 8u], v);
				break;
			default:
				atomicAdd(stats.class_triangle_quads[gl_LocalInvocationIndex - 11u], v);
				break;
		}
	}
}
