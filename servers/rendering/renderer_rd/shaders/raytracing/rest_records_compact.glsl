#[compute]

#version 450

#VERSION_DEFINES

layout(local_size_x = 256, local_size_y = 1, local_size_z = 1) in;

// The live list of a rested grass tile (render_mode rt_vertex_rest_variants; docs/ideas/grass-rest-variants.md), built
// once each time its record pass writes its rest records (render_raytracing.cpp, copy_rest_records): the copies whose
// RT_REST_VARIANT names one of the tile's variants and whose RT_REST_TRANSFORM can be an instance's, in copy order.
// multimesh_tlas_records.glsl then writes one TLAS record per live copy, so the blades a tile drops never take a row
// of the TLAS. One workgroup a tile; an ordered scan, so the list (and the TLAS) is the same on every run.

// The tile's buffer: 16 words a copy (RT_REST_TRANSFORM's rows, then RT_REST_VARIANT), then the live list.
layout(set = 0, binding = 0, std430) restrict buffer RestRecords {
	uint v[];
}
rest;

layout(set = 0, binding = 1, std430) restrict writeonly buffer LiveCounts {
	uint live_counts[];
};

layout(push_constant, std430) uniform Params {
	uint copies;
	uint variant_count;
	uint slot; // In LiveCounts.
	uint pad;
}
params;

shared uint sums[256];
shared uint base;

bool is_live(uint p_copy) {
	uint b = p_copy * 16u;
	if (rest.v[b + 12u] >= params.variant_count) {
		return false; // No variant (0xFFFFFFFF: the blade is gone) or not one of the tile's.
	}
	mat3 shape = mat3(uintBitsToFloat(uvec3(rest.v[b], rest.v[b + 4u], rest.v[b + 8u])),
			uintBitsToFloat(uvec3(rest.v[b + 1u], rest.v[b + 5u], rest.v[b + 9u])),
			uintBitsToFloat(uvec3(rest.v[b + 2u], rest.v[b + 6u], rest.v[b + 10u])));
	vec3 origin = uintBitsToFloat(uvec3(rest.v[b + 3u], rest.v[b + 7u], rest.v[b + 11u]));
	float det = determinant(shape);
	// A TLAS instance's transform must be finite and invertible.
	return !isnan(det) && !isinf(det) && abs(det) > 1e-18 && !any(isnan(origin)) && !any(isinf(origin));
}

void main() {
	uint t = gl_LocalInvocationIndex;
	if (t == 0u) {
		base = 0u;
	}
	barrier();
	for (uint first = 0u; first < params.copies; first += 256u) {
		uint copy = first + t;
		uint keep = copy < params.copies && is_live(copy) ? 1u : 0u;
		sums[t] = keep;
		barrier();
		for (uint offset = 1u; offset < 256u; offset <<= 1u) {
			uint add = t >= offset ? sums[t - offset] : 0u;
			barrier();
			sums[t] += add;
			barrier();
		}
		if (keep != 0u) {
			rest.v[params.copies * 16u + base + sums[t] - 1u] = copy;
		}
		barrier();
		if (t == 255u) {
			base += sums[255];
		}
		barrier();
	}
	if (t == 0u) {
		live_counts[params.slot] = base;
	}
}
