#[compute]

#version 450

#VERSION_DEFINES

// rendering/pathtracing/path_core 2 (docs/ideas/pt-core-occupancy.md, Form B): the sort between a band's extend pass and
// its shade kernels. A counting sort of the band's recorded hits by key (hit group slot * 2 + bounce hit group), as the
// wavefront path tracers sort their queues by material before shading (Laine, Karras and Aila, "Megakernels Considered
// Harmful", HPG 2013): count, an exclusive scan of the counts (each key's place, and its shade kernel's indirect
// dispatch), then each hit's local path written into its key's run. The order within a run is the GPU's; each path's
// result is its own, so the image is the same in any order. The layout is raytracing_common_inc.glsl's (RT_WF_*).

#define RT_WF_KEYS 8192u
#define RT_WF_HDR_COUNT 0u
#define RT_WF_HDR_OFFSET RT_WF_KEYS
#define RT_WF_HDR_CURSOR (2u * RT_WF_KEYS)
#define RT_WF_HDR_WORDS (3u * RT_WF_KEYS)
#define RT_WF_KEY 0u
#define RT_WF_SHADE_GROUP 64u // the shade kernels' local_size_x (scene_raytracing_raygen.glsl)

#define SORT_COUNT 0u
#define SORT_SCAN 1u
#define SORT_SCATTER 2u

layout(local_size_x = 256, local_size_y = 1, local_size_z = 1) in;

layout(set = 0, binding = 0, std430) restrict buffer PathQueueBuffer {
	uint data[];
}
rt_path_queue;

// The shade kernels' indirect dispatches (x, y, z a key), in a buffer of its own: the kernels bind the path queue.
layout(set = 0, binding = 1, std430) restrict writeonly buffer ShadeArgs {
	uint shade_args[];
};

layout(push_constant, std430) uniform Params {
	uint hdr; // the wavefront's region (rt_wf_base())
	uint capacity; // the band's plane size (rt_wf_capacity())
	uint width; // the frame's columns
	uint offset_y; // the band's first row
	uint paths; // the band's paths (its rows times width)
	uint pad;
	uint keys; // the keys in use: two a hit group slot
	uint mode; // SORT_*
}
params;

shared uint sums[256];

// The sort key of a band's local path, or 0xFFFFFFFF when it recorded no hit in this extend pass (raygen marks the
// paths that wait for a shade kernel in their status, bit 11).
uint path_key(uint p_local) {
	const uint path = (p_local / params.width + params.offset_y) * params.width + p_local % params.width;
	if ((rt_path_queue.data[path] & (1u << 11u)) == 0u) { // RT_PQ_STATUS is field 0
		return 0xFFFFFFFFu;
	}
	const uint key = rt_path_queue.data[params.hdr + RT_WF_HDR_WORDS + params.capacity * (1u + RT_WF_KEY) + p_local];
	return key < params.keys ? key : 0xFFFFFFFFu;
}

void main() {
	if (params.mode == SORT_SCAN) {
		// One workgroup: each thread sums a run of keys, the runs' sums are scanned in shared memory, then each thread
		// writes its run's places.
		const uint per = (params.keys + 255u) / 256u;
		const uint first = gl_LocalInvocationID.x * per;
		uint total = 0u;
		for (uint k = first; k < min(first + per, params.keys); k++) {
			total += rt_path_queue.data[params.hdr + RT_WF_HDR_COUNT + k];
		}
		sums[gl_LocalInvocationID.x] = total;
		barrier();
		for (uint stride = 1u; stride < 256u; stride <<= 1u) {
			const uint add = gl_LocalInvocationID.x >= stride ? sums[gl_LocalInvocationID.x - stride] : 0u;
			barrier();
			sums[gl_LocalInvocationID.x] += add;
			barrier();
		}
		uint offset = sums[gl_LocalInvocationID.x] - total;
		for (uint k = first; k < min(first + per, params.keys); k++) {
			const uint n = rt_path_queue.data[params.hdr + RT_WF_HDR_COUNT + k];
			rt_path_queue.data[params.hdr + RT_WF_HDR_OFFSET + k] = offset;
			rt_path_queue.data[params.hdr + RT_WF_HDR_CURSOR + k] = offset;
			shade_args[3u * k] = (n + RT_WF_SHADE_GROUP - 1u) / RT_WF_SHADE_GROUP;
			shade_args[3u * k + 1u] = 1u;
			shade_args[3u * k + 2u] = 1u;
			offset += n;
		}
		return;
	}

	const uint l = gl_GlobalInvocationID.x;
	if (l >= params.paths) {
		return;
	}
	const uint key = path_key(l);
	if (key == 0xFFFFFFFFu) {
		return;
	}
	if (params.mode == SORT_COUNT) {
		atomicAdd(rt_path_queue.data[params.hdr + RT_WF_HDR_COUNT + key], 1u);
	} else {
		const uint at = atomicAdd(rt_path_queue.data[params.hdr + RT_WF_HDR_CURSOR + key], 1u);
		rt_path_queue.data[params.hdr + RT_WF_HDR_WORDS + at] = l;
	}
}
