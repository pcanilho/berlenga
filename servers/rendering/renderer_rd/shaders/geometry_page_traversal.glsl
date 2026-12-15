#[compute]

#version 450

#VERSION_DEFINES

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require

// Raster traversal of streamed geometry (docs/ideas/geometry-streaming-pool.md, step 4; GeometryPageRaster). One job
// per (view, streamed surface instance): every row of the surface's cluster hierarchy is tested by the same resident
// cut as the path tracer's (rt_cluster_cut.h, after Nanite and nvpro vk_lod_clusters): a cluster draws from a
// resident group whose error is past the view's threshold, unless the finer group it was simplified from is wanted and
// resident (all of its page groups: they swap together, so the cut stays crack-free). Wanted groups that are missing
// are requested for the host's residency, and the page groups drawn are touched now and then (LRU ageing). Each job
// writes its record in the draw buffer: mesh task arguments, the fetch header's address and one entry per drawn
// cluster (page address, cluster in the page), which the mesh shading path's page variant draws
// (scene_forward_clustered_mesh_inc.glsl, MESH_PAGES). Per dispatch, in this order (push constant mode):
//   MODE_CLEAR     one thread per job: empty record, header address; the first also empties the request list.
//   MODE_TRAVERSE  one thread per (row, job).
//   MODE_FINISH    one thread per job: task workgroup count from the entries (32 a workgroup).
// The residency words and the pool are read through bindings (not device addresses), so the RenderingDevice graph
// orders the traversal after the frame's page and word uploads, and the draws after the traversal.

#define MODE_CLEAR 0
#define MODE_TRAVERSE 1
#define MODE_FINISH 2

#define PAGE_BYTES 131072u
#define ROW_WORDS 16u
#define HEADER_WORDS 16u
#define RECORD_ENTRIES 8u // Words before a record's first entry.
#define TOUCH_PERIOD 4u // Frames between two touches of one page group.

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

struct Job {
	vec4 transform[3]; // Rows of the 3 x 4 world-from-model matrix.
	vec4 camera_threshold; // World camera position, error threshold (<= 0: full detail).
	uint table; // The surface's table, in words of the table buffer.
	uint row_count;
	uint words_offset; // The surface's first residency word.
	uint record; // The job's record, in words of the draw buffer.
	uint surface; // GeometryStreaming id, for requests.
	uint flags; // 1: orthogonal view.
	float z_near;
	float scale; // The transform's largest axis scale.
	uint header_lo; // The fetch header's device address.
	uint header_hi;
	uint capacity; // Entries the record holds.
	uint pad[5];
};

layout(set = 0, binding = 0, std430) restrict readonly buffer Tables {
	uint data[];
}
tables;

layout(set = 0, binding = 1, std430) restrict readonly buffer Words {
	uvec2 data[];
}
words;

layout(set = 0, binding = 2, std430) restrict readonly buffer Jobs {
	Job data[];
}
jobs;

layout(set = 0, binding = 3, std430) restrict buffer Draws {
	uint data[];
}
draws;

// [0] count (may run past the capacity), [1-3] unused, then (surface, group, priority bits, kind) entries; kind 0 a
// request, 1 a touch.
layout(set = 0, binding = 4, std430) restrict buffer Requests {
	uint data[];
}
requests;

// Two per residency word: the frame its group was last requested, and last touched.
layout(set = 0, binding = 5, std430) restrict buffer Stamps {
	uint data[];
}
stamps;

layout(set = 0, binding = 6, std430) restrict readonly buffer Pool {
	uint data[];
}
pool;

layout(push_constant, std430) uniform Params {
	uint mode;
	uint first_job;
	uint job_count;
	uint frame; // Never 0.
	uint pool_lo; // The pool buffer's device address.
	uint pool_hi;
	uint reset_requests; // MODE_CLEAR: empty the request list (first dispatch of a frame).
	uint request_capacity;
}
params;

// clang-format off
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer PageWords {
	uint w[];
};
// clang-format on

bool word_missing(uvec2 p_word) {
	return (p_word.y & 0x80000000u) != 0u;
}

bool all_resident(Job p_job, uint p_first, uint p_count) {
	for (uint i = 0; i < p_count; i++) {
		const uint g = tables.data[p_job.table + p_first + i];
		if (word_missing(words.data[p_job.words_offset + g])) {
			return false;
		}
	}
	return p_count > 0u;
}

float seen_error(Job p_job, vec4 p_sphere, float p_error) {
	if (!(p_error < 1e30)) {
		return 3.0e38; // A terminal group: never coarser.
	}
	if ((p_job.flags & 1u) != 0u) {
		return p_error * p_job.scale;
	}
	const vec4 c = vec4(p_sphere.xyz, 1.0);
	const vec3 center = vec3(dot(p_job.transform[0], c), dot(p_job.transform[1], c), dot(p_job.transform[2], c));
	const float distance = max(length(center - p_job.camera_threshold.xyz) - p_sphere.w * p_job.scale, p_job.z_near);
	return p_error * p_job.scale / distance;
}

void append(uint p_surface, uint p_group, float p_priority, uint p_kind) {
	const uint entry = atomicAdd(requests.data[0], 1u);
	if (entry < params.request_capacity) {
		const uint base = 4u + entry * 4u;
		requests.data[base + 0] = p_surface;
		requests.data[base + 1] = p_group;
		requests.data[base + 2] = floatBitsToUint(p_priority);
		requests.data[base + 3] = p_kind;
	}
}

// A page's word (pool page: its address with the group's index in the page in the low bits; root page: the base in the
// low 48 bits, the index above) to the page's base address and the group's first cluster in the page.
uvec3 locate(uvec2 p_word, uint p_local_cluster) {
	uvec2 base;
	uint local;
	uint first_cluster;
	if ((p_word.y & 0x40000000u) != 0u) {
		base = uvec2(p_word.x, p_word.y & 0xFFFFu);
		local = (p_word.y >> 16u) & 0x3FFFu;
		PageWords page = PageWords(base);
		const uint groups_offset = page.w[6];
		first_cluster = page.w[(groups_offset >> 2u) + local * 4u + 1u];
	} else {
		base = uvec2(p_word.x & ~(PAGE_BYTES - 1u), p_word.y);
		local = p_word.x & (PAGE_BYTES - 1u);
		// The pool's binding, so the graph sees this read: the page's offset in the pool (< 4 GB).
		const uint page_word = (base.x - params.pool_lo) >> 2u;
		const uint groups_offset = pool.data[page_word + 6u];
		first_cluster = pool.data[page_word + (groups_offset >> 2u) + local * 4u + 1u];
	}
	return uvec3(base, first_cluster + p_local_cluster);
}

void main() {
	if (params.mode == MODE_CLEAR || params.mode == MODE_FINISH) {
		const uint j = gl_GlobalInvocationID.x;
		if (params.mode == MODE_CLEAR && j == 0u && params.reset_requests != 0u) {
			requests.data[0] = 0u;
		}
		if (j >= params.job_count) {
			return;
		}
		const Job job = jobs.data[params.first_job + j];
		if (params.mode == MODE_CLEAR) {
			draws.data[job.record + 0] = 0u;
			draws.data[job.record + 1] = 1u;
			draws.data[job.record + 2] = 1u;
			draws.data[job.record + 3] = 0u;
			draws.data[job.record + 4] = job.header_lo;
			draws.data[job.record + 5] = job.header_hi;
			draws.data[job.record + 6] = 0u;
			draws.data[job.record + 7] = 0u;
		} else {
			const uint count = min(draws.data[job.record + 3], job.capacity);
			draws.data[job.record + 3] = count;
			draws.data[job.record + 0] = (count + 31u) / 32u;
		}
		return;
	}

	const uint j = gl_GlobalInvocationID.y;
	const uint k = gl_GlobalInvocationID.x;
	if (j >= params.job_count) {
		return;
	}
	const Job job = jobs.data[params.first_job + j];
	if (k >= job.row_count) {
		return;
	}
	const uint r = job.table + HEADER_WORDS + k * ROW_WORDS;
	const vec4 self_sphere = vec4(uintBitsToFloat(tables.data[r + 0]), uintBitsToFloat(tables.data[r + 1]), uintBitsToFloat(tables.data[r + 2]), uintBitsToFloat(tables.data[r + 3]));
	const float self_error = uintBitsToFloat(tables.data[r + 4]);
	const vec4 refined_sphere = vec4(uintBitsToFloat(tables.data[r + 5]), uintBitsToFloat(tables.data[r + 6]), uintBitsToFloat(tables.data[r + 7]), uintBitsToFloat(tables.data[r + 8]));
	const float refined_error = uintBitsToFloat(tables.data[r + 9]);
	const uint self_first = tables.data[r + 10];
	const uint self_count = tables.data[r + 11];
	const uint refined_first = tables.data[r + 12];
	const uint refined_count = tables.data[r + 13];
	const uint page_group = tables.data[r + 14];
	const uint local_cluster = tables.data[r + 15];

	const float threshold = job.camera_threshold.w;
	const bool full_detail = threshold <= 0.0 || job.scale <= 0.0;
	if (!all_resident(job, self_first, self_count)) {
		return; // Not here.
	}
	if (!full_detail && !(seen_error(job, self_sphere, self_error) > threshold)) {
		return; // A coarser stand-in draws.
	}
	if (refined_count > 0u) {
		const float want = full_detail ? 1e6 : seen_error(job, refined_sphere, refined_error) / threshold;
		if (want > 1.0) {
			if (all_resident(job, refined_first, refined_count)) {
				return; // The finer group draws instead.
			}
			for (uint i = 0; i < refined_count; i++) {
				const uint g = tables.data[job.table + refined_first + i];
				const uint stamp = 2u * (job.words_offset + g);
				if (word_missing(words.data[job.words_offset + g]) && atomicExchange(stamps.data[stamp], params.frame) != params.frame) {
					append(job.surface, g, min(want, 1e6), 0u);
				}
			}
		}
	}
	// Touch the page group drawn, at most every TOUCH_PERIOD frames (the first row of the group to get there).
	{
		const uint stamp = 2u * (job.words_offset + page_group) + 1u;
		const uint old = stamps.data[stamp];
		if (params.frame - old >= TOUCH_PERIOD && atomicCompSwap(stamps.data[stamp], old, params.frame) == old) {
			append(job.surface, page_group, 1.0, 1u);
		}
	}
	const uvec3 located = locate(words.data[job.words_offset + page_group], local_cluster);
	const uint entry = atomicAdd(draws.data[job.record + 3], 1u);
	if (entry < job.capacity) {
		const uint e = job.record + RECORD_ENTRIES + entry * 4u;
		draws.data[e + 0] = located.x;
		draws.data[e + 1] = located.y;
		draws.data[e + 2] = located.z;
		draws.data[e + 3] = 0u;
	}
}
