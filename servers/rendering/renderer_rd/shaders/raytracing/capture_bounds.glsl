#[compute]

#version 450

#VERSION_DEFINES

#define GROUP_SIZE 256

layout(local_size_x = GROUP_SIZE, local_size_y = 1, local_size_z = 1) in;

// Bounds of the points the vertex capture wrote this frame (render_raytracing.cpp, measure_capture_bounds;
// docs/ideas/dynamic-blas-compaction.md, "Measured bounds"). The path tracer refits a compacted dynamic BLAS until the
// bounds of its geometry grow past rendering/pathtracing/dynamic_refit_area_ratio times their size at its last
// rebuild. An instance's AABB can't tell that when it is a fixed custom AABB (simulated hair) or when the build ran on
// points that were all in one place (positions not written yet): the refitted tree then overlaps everywhere and every
// ray tests nearly every triangle. The real bounds are measured here and read back a few frames later.
// One workgroup per chunk of up to CHUNK_POINTS points of one capture; each folds its chunk, then one invocation
// merges it into its capture's bounds with ordered-integer atomics.

layout(set = 0, binding = 0, std430) restrict readonly buffer Arena {
	float v[]; // Captured positions, float3 per point, packed.
}
arena;

struct Job {
	uint position_word; // First float of the capture's positions in the arena.
	uint point_count;
	uint pad0;
	uint pad1;
	uvec4 bounds_min; // xyz: ordered-integer minimum (see order_float), w unused.
	uvec4 bounds_max;
};

layout(set = 0, binding = 1, std430) restrict buffer Jobs {
	Job jobs[];
}
job_data;

struct Chunk {
	uint job;
	uint first_point;
	uint point_count;
	uint pad;
};

layout(set = 0, binding = 2, std430) restrict readonly buffer Chunks {
	Chunk chunks[];
}
chunk_data;

layout(push_constant, std430) uniform Params {
	uint chunk_count;
	uint pad0;
	uint pad1;
	uint pad2;
}
params;

// Maps a float to a uint whose unsigned order is the float's order, so atomicMin/atomicMax work on it.
uint order_float(float p_value) {
	uint bits = floatBitsToUint(p_value);
	return (bits & 0x80000000u) != 0u ? ~bits : bits | 0x80000000u;
}

shared vec3 group_min[GROUP_SIZE];
shared vec3 group_max[GROUP_SIZE];

void main() {
	const uint chunk_index = gl_WorkGroupID.x + gl_WorkGroupID.y * gl_NumWorkGroups.x;
	if (chunk_index >= params.chunk_count) {
		return; // Uniform across the workgroup.
	}
	const Chunk chunk = chunk_data.chunks[chunk_index];
	const uint word = job_data.jobs[chunk.job].position_word;

	vec3 lo = vec3(3.402823e38);
	vec3 hi = vec3(-3.402823e38);
	for (uint i = gl_LocalInvocationID.x; i < chunk.point_count; i += GROUP_SIZE) {
		const uint w = word + (chunk.first_point + i) * 3u;
		const vec3 p = vec3(arena.v[w], arena.v[w + 1u], arena.v[w + 2u]);
		lo = min(lo, p);
		hi = max(hi, p);
	}
	group_min[gl_LocalInvocationID.x] = lo;
	group_max[gl_LocalInvocationID.x] = hi;
	barrier();
	for (uint stride = GROUP_SIZE / 2u; stride > 0u; stride >>= 1u) {
		if (gl_LocalInvocationID.x < stride) {
			group_min[gl_LocalInvocationID.x] = min(group_min[gl_LocalInvocationID.x], group_min[gl_LocalInvocationID.x + stride]);
			group_max[gl_LocalInvocationID.x] = max(group_max[gl_LocalInvocationID.x], group_max[gl_LocalInvocationID.x + stride]);
		}
		barrier();
	}
	if (gl_LocalInvocationID.x == 0u) {
		const vec3 m = group_min[0];
		const vec3 n = group_max[0];
		atomicMin(job_data.jobs[chunk.job].bounds_min.x, order_float(m.x));
		atomicMin(job_data.jobs[chunk.job].bounds_min.y, order_float(m.y));
		atomicMin(job_data.jobs[chunk.job].bounds_min.z, order_float(m.z));
		atomicMax(job_data.jobs[chunk.job].bounds_max.x, order_float(n.x));
		atomicMax(job_data.jobs[chunk.job].bounds_max.y, order_float(n.y));
		atomicMax(job_data.jobs[chunk.job].bounds_max.z, order_float(n.z));
	}
}
